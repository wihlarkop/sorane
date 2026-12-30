//! Read-only full mtd2 backup over mask-ROM and verified restore from that backup.

use std::fs::{self, File};
use std::io::{BufWriter, Read, Write};
use std::path::Path;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use sha2::{Digest, Sha256};

use crate::image::hex;
use crate::maskrom::plan::{Pair, Plan, bad_blocks_sha};
use crate::maskrom::proto::*;
use crate::maskrom::session;
use crate::stock;
use crate::{BLOCK, Error, MTD2_BLOCKS, Reporter, Result};

pub const MANIFEST_FILE: &str = "manifest.json";
pub const IMAGE_FILE: &str = "mtd2.bin";
const READ_CHUNK_BLOCKS: u32 = 16;
const WRITE_CHUNK_BLOCKS: u32 = 512;
const STEP_TIMEOUT: Duration = Duration::from_secs(180);

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BackupManifest {
    pub format: u32,
    pub image: String,
    pub size: u64,
    pub blocks: u32,
    pub bad_blocks: u32,
    pub bad_block_positions: Vec<u32>,
    pub sha256: String,
    pub chip_id: String,
    pub chip_name: String,
    pub kernel_version: String,
    pub kernel_len: u32,
    pub kernel_sha256: String,
    pub date: String,
}

impl BackupManifest {
    pub fn chip_id_u32(&self) -> Result<u32> {
        u32::from_str_radix(&self.chip_id, 16)
            .ok()
            .filter(|id| self.chip_id.len() == 4 && nand_name(*id).is_some())
            .ok_or_else(|| Error::Image(format!("unsupported NAND chip id {:?} in backup manifest", self.chip_id)))
    }

    pub fn describe(&self) -> String {
        format!(
            "mtd2 backup ({} blocks, {} MiB, chip {} {}, kernel {}, {})",
            self.blocks,
            self.size / (1024 * 1024),
            self.chip_id,
            self.chip_name,
            self.kernel_version,
            self.date
        )
    }

    pub fn to_json_pretty(&self) -> Result<String> {
        let v = serde_json::json!({
            "format": self.format,
            "image": self.image,
            "size": self.size,
            "blocks": self.blocks,
            "bad_blocks": self.bad_blocks,
            "bad_block_positions": self.bad_block_positions,
            "sha256": self.sha256,
            "chip_id": self.chip_id,
            "chip_name": self.chip_name,
            "kernel_version": self.kernel_version,
            "kernel_len": self.kernel_len,
            "kernel_sha256": self.kernel_sha256,
            "date": self.date,
        });
        serde_json::to_string_pretty(&v)
            .map(|mut s| {
                s.push('\n');
                s
            })
            .map_err(|e| Error::Image(format!("serialize manifest: {e}")))
    }

    pub fn from_json_bytes(bytes: &[u8]) -> Result<Self> {
        let v: serde_json::Value = serde_json::from_slice(bytes)
            .map_err(|e| Error::Image(format!("invalid {MANIFEST_FILE}: {e}")))?;
        let obj = v.as_object().ok_or_else(|| Error::Image(format!("{MANIFEST_FILE} is not a JSON object")))?;
        let req_str = |k: &str| -> Result<String> {
            obj.get(k)
                .and_then(|x| x.as_str())
                .map(str::to_string)
                .ok_or_else(|| Error::Image(format!("{MANIFEST_FILE} missing string field {k}")))
        };
        let req_u64 = |k: &str| -> Result<u64> {
            obj.get(k)
                .and_then(|x| x.as_u64())
                .ok_or_else(|| Error::Image(format!("{MANIFEST_FILE} missing integer field {k}")))
        };
        let format = u32::try_from(req_u64("format")?).map_err(|_| Error::Image("bad manifest format".into()))?;
        if format != 1 {
            return Err(Error::Image(format!("unsupported backup manifest format {format}")));
        }
        let image = req_str("image")?;
        if image != IMAGE_FILE {
            return Err(Error::Image(format!("unexpected backup image name {image:?}")));
        }
        let size = req_u64("size")?;
        if size == 0 || !size.is_multiple_of(BLOCK as u64) {
            return Err(Error::Image(format!("invalid backup size {size}")));
        }
        let blocks = u32::try_from(req_u64("blocks")?).map_err(|_| Error::Image("bad blocks".into()))?;
        let bad_blocks = u32::try_from(req_u64("bad_blocks")?).map_err(|_| Error::Image("bad bad_blocks".into()))?;
        if blocks == 0 || blocks as u64 * BLOCK as u64 != size || bad_blocks > MAX_BAD || blocks + bad_blocks != MTD2_BLOCKS {
            return Err(Error::Image(format!("inconsistent backup geometry: size={size}, blocks={blocks}, bad_blocks={bad_blocks}")));
        }
        let bad_arr = obj
            .get("bad_block_positions")
            .and_then(|x| x.as_array())
            .ok_or_else(|| Error::Image(format!("{MANIFEST_FILE} missing array field bad_block_positions")))?;
        let mut bad_block_positions = Vec::with_capacity(bad_arr.len());
        for item in bad_arr {
            let b = item
                .as_u64()
                .and_then(|v| u32::try_from(v).ok())
                .ok_or_else(|| Error::Image("invalid entry in bad_block_positions".into()))?;
            if !(MTD2_FIRST..MTD2_FIRST + MTD2_BLOCKS).contains(&b) {
                return Err(Error::Image(format!("bad block {b} outside mtd2")));
            }
            if bad_block_positions.last().is_some_and(|&prev| b <= prev) {
                return Err(Error::Image("bad_block_positions must be strictly increasing".into()));
            }
            bad_block_positions.push(b);
        }
        if bad_block_positions.len() != bad_blocks as usize {
            return Err(Error::Image(format!(
                "bad_block_positions length ({}) disagrees with bad_blocks ({bad_blocks})",
                bad_block_positions.len()
            )));
        }
        let sha256 = req_str("sha256")?;
        if !is_lower_hex(&sha256, 64) {
            return Err(Error::Image("invalid sha256 in backup manifest".into()));
        }
        let chip_id = req_str("chip_id")?;
        if !is_lower_hex(&chip_id, 4) {
            return Err(Error::Image("invalid chip_id in backup manifest".into()));
        }
        let chip_name = req_str("chip_name")?;
        let kernel_version = req_str("kernel_version")?;
        let kernel_len = u32::try_from(req_u64("kernel_len")?).map_err(|_| Error::Image("bad kernel_len".into()))?;
        let kernel_sha256 = req_str("kernel_sha256")?;
        if kernel_len == 0 || !is_lower_hex(&kernel_sha256, 64) {
            return Err(Error::Image("invalid kernel metadata in backup manifest".into()));
        }
        let date = req_str("date")?;
        if date.is_empty() {
            return Err(Error::Image("empty date in backup manifest".into()));
        }
        let m = BackupManifest {
            format,
            image,
            size,
            blocks,
            bad_blocks,
            bad_block_positions,
            sha256,
            chip_id,
            chip_name,
            kernel_version,
            kernel_len,
            kernel_sha256,
            date,
        };
        let chip_id_val = m.chip_id_u32()?;
        let expected_chip = nand_name(chip_id_val)
            .ok_or_else(|| Error::Image(format!("unsupported NAND chip id {:?} in backup manifest", m.chip_id)))?;
        if m.chip_name != expected_chip {
            return Err(Error::Image(format!(
                "backup chip_name {:?} disagrees with chip_id {} ({expected_chip})",
                m.chip_name, m.chip_id
            )));
        }
        Ok(m)
    }
}

fn is_lower_hex(s: &str, len: usize) -> bool {
    s.len() == len && s.bytes().all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
}

fn utc_now_iso8601() -> String {
    let secs = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_secs() as i64;
    let days = secs.div_euclid(86_400);
    let rem = secs.rem_euclid(86_400);
    let (h, m, s) = (rem / 3600, (rem % 3600) / 60, rem % 60);
    let z = days + 719_468;
    let era = if z >= 0 { z } else { z - 146_096 } / 146_097;
    let doe = (z - era * 146_097) as u64;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146_096) / 365;
    let y = yoe as i64 + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let mo = if mp < 10 { mp + 3 } else { mp - 9 };
    let y = y + if mo <= 2 { 1 } else { 0 };
    format!("{y:04}-{mo:02}-{d:02}T{h:02}:{m:02}:{s:02}Z")
}

/// Dumps mtd2 over mask-ROM (strictly read-only), verifies device-side SHA-256, and writes mtd2.bin + manifest.json atomically.
pub fn backup(dir: &Path, rep: &Reporter) -> Result<BackupManifest> {
    let dest_img = dir.join(IMAGE_FILE);
    let dest_manifest = dir.join(MANIFEST_FILE);
    if dest_img.exists() || dest_manifest.exists() {
        return Err(Error::Image(format!("{} already contains a backup; choose an empty directory", dir.display())));
    }
    fs::create_dir_all(dir)?;
    let tmp_img = dir.join(format!("{IMAGE_FILE}.part"));
    let tmp_manifest = dir.join(format!("{MANIFEST_FILE}.part"));

    let run = (|| -> Result<BackupManifest> {
        let (_lock, _awake, mut rom) = session::open_and_boot(rep)?;
        let plan = Plan {
            command: CMD_READ,
            flags: 0,
            blocks_per_step: READ_CHUNK_BLOCKS,
            mib_per_step: 1,
            pairs: Vec::new(),
            start_block: 0,
            expected_nand_id: 0,
            expected_good_blocks: 0,
            expected_bad_sha: [0u8; 32],
        };
        rom.write(WR_STATUS, &vec![0u8; WR_CLEAR_LEN as usize], |_| {})?;
        rom.write_verified(WR_PLAN, &plan.bytes())?;
        rom.flush_caches()?;

        let file = File::create(&tmp_img)?;
        let mut out = BufWriter::with_capacity(1 << 20, file);
        let mut hasher = Sha256::new();
        let mut written_bytes = 0u64;
        let mut last_state = u32::MAX;

        let status = loop {
            rep.check()?;
            let s = session::words(&rom.read(WR_STATUS, 1024)?);
            let state = s[S_STATE];
            if state != ST_NEW {
                session::check_writer_version(&s)?;
            }
            if state != last_state {
                last_state = state;
                match state {
                    ST_GATE => rep.stage("Checking kernel and recovery"),
                    ST_SCAN => rep.stage("Scanning mtd2 bad blocks"),
                    ST_READ => rep.stage("Reading mtd2 (read-only)"),
                    _ => {}
                }
            }
            match state {
                ST_DONE | ST_FAILED => break s,
                ST_GATE => rep.progress(s[S_HASHED] as u64, session::gate_bytes()),
                ST_READ => {
                    let nb = s[S_READ_BLOCKS] as usize;
                    if nb > 0 {
                        if nb > WR_READ_MAX_BLOCKS as usize {
                            return Err(Error::Device { msg: format!("invalid read chunk {nb} blocks"), written: false });
                        }
                        let chunk = rom.read(WR_IMAGE, nb * BLOCK)?;
                        if chunk.len() != nb * BLOCK {
                            return Err(Error::Usb(format!("short USB read: {} of {} bytes", chunk.len(), nb * BLOCK)));
                        }
                        hasher.update(&chunk);
                        out.write_all(&chunk)?;
                        written_bytes += chunk.len() as u64;
                        rep.progress(s[S_DONE] as u64, (s[S_TOTAL] as u64 / BLOCK as u64).max(1));
                    }
                }
                _ => {}
            }
            rom.start1(WR_LOAD)?;
            rom.wait_ready(STEP_TIMEOUT).map_err(|e| Error::Device {
                msg: format!("{e}; the reader did not return. Unplug USB and hold Power about 6 s to reset the Disc"),
                written: false,
            })?;
        };

        if status[S_STATE] == ST_FAILED {
            return Err(Error::Device { msg: session::failure_text(&status, &[]), written: false });
        }
        let full = session::words(&rom.read(WR_STATUS, 1024)?);
        if full[S_ERASED] != 0 {
            return Err(Error::Device { msg: "unexpected write flag during read-only backup".into(), written: true });
        }
        if full[S_ECC_UNCOR] != 0 {
            rep.log(format!(
                "recovery reported {} page(s) with uncorrectable ECC (first: page {}); mtd1 and mtd2 read cleanly",
                full[S_ECC_UNCOR], full[S_ECC_UNCOR_PG]
            ));
        }
        let expected_size = full[S_TOTAL] as u64;
        if expected_size == 0 || !expected_size.is_multiple_of(BLOCK as u64) || written_bytes != expected_size {
            return Err(Error::Usb(format!("backup size mismatch: got {written_bytes} bytes, device reported {expected_size}")));
        }
        let host_sha = hex(&hasher.finalize());
        let dev_sha = session::sha_at(&full, S_FINAL_SHA);
        if host_sha != dev_sha {
            return Err(Error::Usb(format!("backup read-back sha256 mismatch over USB (host {host_sha}, device {dev_sha})")));
        }

        out.flush()?;
        out.get_ref().sync_all()?;
        drop(out);

        let kernel_len = full[S_BASE];
        let kernel_sha256 = session::sha_at(&full, S_BASE + 2);
        let kernel_version = stock::by_kernel(kernel_len, &kernel_sha256)
            .ok_or_else(|| Error::Device {
                msg: format!(
                    "unsupported main kernel ({kernel_sha256}, {kernel_len} bytes); expected FiiO {}",
                    stock::names()
                ),
                written: false,
            })?
            .name
            .to_string();
        let chip_id = format!("{:04x}", full[S_NAND_ID]);
        let chip_name = nand_name(full[S_NAND_ID])
            .ok_or_else(|| Error::Device {
                msg: format!("unsupported NAND chip ID {chip_id}"),
                written: false,
            })?
            .to_string();

        let nbad = full[S_NBAD];
        let good_blocks = (written_bytes / BLOCK as u64) as u32;
        if nbad > MAX_BAD || good_blocks + nbad != MTD2_BLOCKS {
            return Err(Error::Device {
                msg: format!("inconsistent mtd2 block count: {good_blocks} good + {nbad} bad != {MTD2_BLOCKS}"),
                written: false,
            });
        }
        let bad_block_positions = full[S_BAD..S_BAD + nbad as usize].to_vec();
        if bad_block_positions.windows(2).any(|w| w[0] >= w[1])
            || bad_block_positions.iter().any(|&b| !(MTD2_FIRST..MTD2_FIRST + MTD2_BLOCKS).contains(&b))
        {
            return Err(Error::Device { msg: "invalid bad-block list reported by reader".into(), written: false });
        }

        let manifest = BackupManifest {
            format: 1,
            image: IMAGE_FILE.into(),
            size: written_bytes,
            blocks: good_blocks,
            bad_blocks: nbad,
            bad_block_positions,
            sha256: host_sha,
            chip_id,
            chip_name,
            kernel_version,
            kernel_len,
            kernel_sha256,
            date: utc_now_iso8601(),
        };
        let mut mf = File::create(&tmp_manifest)?;
        mf.write_all(manifest.to_json_pretty()?.as_bytes())?;
        mf.sync_all()?;
        drop(mf);

        fs::rename(&tmp_img, &dest_img)?;
        fs::rename(&tmp_manifest, &dest_manifest)?;
        Ok(manifest)
    })();

    if run.is_err() {
        let _ = fs::remove_file(&tmp_img);
        let _ = fs::remove_file(&tmp_manifest);
    }
    run
}

fn open_verified_meta(dir: &Path) -> Result<(BackupManifest, &'static stock::Version, std::path::PathBuf, File)> {
    let manifest_path = dir.join(MANIFEST_FILE);
    let bytes = fs::read(&manifest_path)
        .map_err(|e| Error::Image(format!("{}: {e}", manifest_path.display())))?;
    let m = BackupManifest::from_json_bytes(&bytes)?;
    let Some(v) = stock::by_kernel(m.kernel_len, &m.kernel_sha256) else {
        return Err(Error::Image(format!(
            "backup kernel ({}, {} bytes) is not a supported FiiO stock version ({})",
            m.kernel_sha256,
            m.kernel_len,
            stock::names()
        )));
    };
    if m.kernel_version != v.name {
        return Err(Error::Image(format!(
            "backup kernel_version {:?} disagrees with kernel hash ({})",
            m.kernel_version, v.name
        )));
    }
    let img_path = dir.join(&m.image);
    let f = File::open(&img_path)
        .map_err(|e| Error::Image(format!("{}: {e}", img_path.display())))?;
    let actual_len = f.metadata()?.len();
    if actual_len != m.size {
        return Err(Error::Image(format!(
            "{} is {} bytes, manifest requires {}",
            img_path.display(),
            actual_len,
            m.size
        )));
    }
    Ok((m, v, img_path, f))
}

/// Validates manifest.json and verifies mtd2.bin length and SHA-256 (no device needed).
pub fn inspect(dir: &Path) -> Result<BackupManifest> {
    let (m, _, img_path, f) = open_verified_meta(dir)?;
    let mut r = f.take(m.size + 1);
    let mut h = Sha256::new();
    let mut buf = vec![0u8; 1 << 20];
    let mut total = 0u64;
    loop {
        let n = r.read(&mut buf)?;
        if n == 0 {
            break;
        }
        total += n as u64;
        if total > m.size {
            return Err(Error::Image(format!(
                "{} grew past {} bytes while reading",
                img_path.display(),
                m.size
            )));
        }
        h.update(&buf[..n]);
    }
    if total != m.size {
        return Err(Error::Image(format!(
            "{} is {total} bytes, manifest requires {}",
            img_path.display(),
            m.size
        )));
    }
    let got_sha = hex(&h.finalize());
    if got_sha != m.sha256 {
        return Err(Error::Image(format!(
            "{} sha256 is {got_sha}, manifest requires {}",
            img_path.display(),
            m.sha256
        )));
    }
    Ok(m)
}

/// Restores mtd2 from a verified backup directory using the existing verified write path and gates.
pub fn restore(dir: &Path, rep: &Reporter) -> Result<String> {
    let (m, v, img_path, f) = open_verified_meta(dir)?;
    let chip_id = m.chip_id_u32()?;
    let mut all_data = Vec::with_capacity(m.size as usize);
    f.take(m.size + 1).read_to_end(&mut all_data)?;
    if all_data.len() as u64 != m.size {
        return Err(Error::Image(format!(
            "{} is {} bytes, manifest requires {}",
            img_path.display(),
            all_data.len(),
            m.size
        )));
    }
    let got_sha = hex(&Sha256::digest(&all_data));
    if got_sha != m.sha256 {
        return Err(Error::Image(format!(
            "{} sha256 is {got_sha}, manifest requires {}",
            img_path.display(),
            m.sha256
        )));
    }

    let (_lock, _awake, mut rom) = session::open_and_boot(rep)?;

    let mut start_block = 0u32;
    let mut total_written = 0u32;
    let mut total_skipped = 0u32;
    let mut total_retried = 0u32;
    let mut nbad = 0u32;
    let mut any_written = false;
    let total_chunks = m.blocks.div_ceil(WRITE_CHUNK_BLOCKS);
    let mut chunk_idx = 0u32;
    let mark_written = |e: Error, written: bool| -> Error {
        if !written {
            return e;
        }
        match e {
            Error::Device { msg, .. } => Error::Device { msg, written: true },
            other => Error::Device { msg: other.to_string(), written: true },
        }
    };

    while start_block < m.blocks {
        chunk_idx += 1;
        let count = (m.blocks - start_block).min(WRITE_CHUNK_BLOCKS);
        let start_byte = start_block as usize * BLOCK;
        let byte_len = count as usize * BLOCK;
        let data = &all_data[start_byte..start_byte + byte_len];
        let sha: [u8; 32] = Sha256::digest(data).into();

        rep.log(format!("backup restore chunk {chunk_idx}/{total_chunks}: blocks {start_block}..{}", start_block + count));
        let plan = Plan {
            command: CMD_WRITE,
            flags: FLAG_SKIP_SAME | FLAG_CHECK_BAD,
            blocks_per_step: 4,
            mib_per_step: 1,
            pairs: vec![Pair { kernel: &v.kernel, nblocks: count, image_sha: sha }],
            start_block,
            expected_nand_id: chip_id,
            expected_good_blocks: m.blocks,
            expected_bad_sha: bad_blocks_sha(&m.bad_block_positions),
        };
        let full = session::run_plan(
            &mut rom,
            &plan,
            &[v],
            Some(data),
            None,
            None,
            |s| {
                if s[S_NAND_ID] != chip_id {
                    return Err(Error::Device {
                        msg: format!("NAND chip ID {:04x} does not match backup manifest ({:04x})", s[S_NAND_ID], chip_id),
                        written: any_written,
                    });
                }
                let got_klen = s[S_BASE];
                let got_ksha = session::sha_at(s, S_BASE + 2);
                if got_klen != m.kernel_len || got_ksha != m.kernel_sha256 {
                    return Err(Error::Device {
                        msg: format!("mtd1 kernel ({got_ksha}) does not match backup manifest ({})", m.kernel_sha256),
                        written: any_written,
                    });
                }
                Ok(())
            },
            |s| {
                if s[S_NAND_ID] != chip_id {
                    return Err(Error::Device {
                        msg: format!("NAND chip ID {:04x} does not match backup manifest ({:04x})", s[S_NAND_ID], chip_id),
                        written: any_written,
                    });
                }
                let nbad_got = s[S_NBAD];
                if nbad_got != m.bad_blocks {
                    return Err(Error::Device {
                        msg: format!("mtd2 has {nbad_got} bad blocks, backup manifest expects {}", m.bad_blocks),
                        written: any_written,
                    });
                }
                let got_bad = s.get(S_BAD..S_BAD + nbad_got as usize).unwrap_or(&[]);
                if got_bad != m.bad_block_positions.as_slice() {
                    return Err(Error::Device {
                        msg: "NAND bad-block positions do not match backup manifest".into(),
                        written: any_written,
                    });
                }
                Ok(())
            },
            rep,
        )
        .map_err(|e| mark_written(e, any_written))?;
        if full[S_ERASED] != 0 {
            any_written = true;
        }
        let got_nbad = full[S_NBAD];
        let got_bad = full.get(S_BAD..S_BAD + got_nbad as usize).unwrap_or(&[]);
        if got_nbad != m.bad_blocks || got_bad != m.bad_block_positions.as_slice() {
            return Err(Error::Device {
                msg: format!("mtd2 bad blocks ({got_nbad}) do not match backup manifest ({})", m.bad_blocks),
                written: any_written,
            });
        }
        let final_sha = session::sha_at(&full, S_FINAL_SHA);
        let want_sha = hex(&sha);
        if final_sha != want_sha {
            return Err(Error::Device {
                msg: format!("read-back sha256 {final_sha}, expected {want_sha}"),
                written: true,
            });
        }
        total_written += full[S_WRITTEN];
        total_skipped += full[S_SKIPPED];
        total_retried += full[S_RETRIED];
        nbad = got_nbad;
        start_block += count;
    }

    Ok(format!(
        "{}: {} blocks written, {} unchanged, {} retried, {} bad blocks skipped; read back and verified",
        m.describe(),
        total_written,
        total_skipped,
        total_retried,
        nbad
    ))
}

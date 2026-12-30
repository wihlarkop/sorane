//! A full write (or a read-only probe) over mask-ROM: SPL, our writer, stepwise until it reports done.

use std::time::{Duration, Instant};

use super::plan::{Pair, Plan, unhex};
use super::proto::*;
use super::usb::{self, MaskRom};
use crate::image::{self, Flavor, Image, hex};
use crate::platform::{lock, power};
use crate::stock::{self, RECOVERY, VERSIONS, Version};
use crate::{Error, Reporter, Result};

pub const SPL: &[u8] = include_bytes!("../../payload/spl.bin");
pub const WRITER: &[u8] = include_bytes!("../../payload/writer.bin");
const SPL_LOAD: u32 = 0xb240_1000;
const SPL_EXEC: u32 = 0xb240_1800;
const SPL_DIAG: u32 = 0xb240_17c0;
const SPL_DIAG_MAGIC: u32 = 0xd1a6_c0de;
const STEP_TIMEOUT: Duration = Duration::from_secs(180);
const BLOCKS_PER_STEP: u32 = 4;
const MIB_PER_STEP: u32 = 1;

pub enum Job<'a> {
    /// discfw on any stock kernel of `stock::VERSIONS`; a stock rootfs only on its own kernel.
    Write { image: &'a Image, skip_same: bool },
    /// The stock rootfs of the kernel the gate finds: from the cache, else downloaded then (the Disc waits in mask-ROM).
    RestoreStock,
    Probe,
}

pub struct Outcome {
    pub summary: String,
    pub status: Vec<u32>,
}

pub(crate) fn words(b: &[u8]) -> Vec<u32> {
    b.as_chunks::<4>().0.iter().map(|c| u32::from_le_bytes(*c)).collect()
}

pub(crate) fn sha_at(s: &[u32], at: usize) -> String {
    hex(&s[at..at + 8].iter().flat_map(|w| w.to_le_bytes()).collect::<Vec<_>>())
}

/// Waits until exactly one Disc is in mask-ROM mode.
pub fn wait_for_device(rep: &Reporter, timeout: Duration) -> Result<nusb::DeviceInfo> {
    let end = Instant::now() + timeout;
    let mut said = false;
    loop {
        let mut devs = usb::devices();
        match devs.len() {
            1 => return Ok(devs.remove(0)),
            0 => {}
            n => return Err(Error::Usb(format!("{n} devices in mask-ROM mode; connect only one Disc"))),
        }
        if !said {
            rep.stage("Waiting for the Disc in mask-ROM mode");
            rep.log(crate::MASKROM_HOWTO);
            said = true;
        }
        if Instant::now() > end {
            return Err(Error::Usb("no Disc in mask-ROM mode".into()));
        }
        rep.check()?;
        std::thread::sleep(Duration::from_millis(300));
    }
}

pub(crate) fn boot_spl(rom: &mut MaskRom, rep: &Reporter) -> Result<()> {
    rep.stage("Starting the Disc's RAM");
    rom.write(SPL_LOAD, SPL, |_| {})?;
    match rom.read(SPL_LOAD, SPL.len()) {
        Ok(b) if b != SPL => return Err(Error::Usb("the DRAM loader reads back different; try another cable or port".into())),
        Ok(_) => {}
        Err(e) => rep.log(format!("cannot read back the DRAM loader from TCSM ({e}); starting it anyway")),
    }
    rom.start1(SPL_EXEC)?;
    let start = Instant::now();
    rom.cpu_info(Duration::from_secs(15)).map_err(|e| Error::Usb(format!("the Disc did not come back after DRAM init: {e}")))?;
    let d = match rom.read(SPL_DIAG, 20) {
        Ok(b) => words(&b),
        Err(e) => {
            rep.log(format!("DRAM init: diagnostics unreadable ({e})"));
            return Ok(());
        }
    };
    if d[0] == SPL_DIAG_MAGIC {
        rep.log(format!("DRAM init: stage {}, failures {} (first {} status {:#x}), {} ms", d[1], d[4], d[2], d[3], start.elapsed().as_millis()));
        if d[4] != 0 {
            return Err(Error::Device { msg: format!("DRAM init failed (step {}, status {:#x})", d[2], d[3]), written: false });
        }
    } else {
        rep.log(format!("DRAM init: no diagnostics record ({:#010x})", d[0]));
    }
    Ok(())
}

fn upload(rom: &mut MaskRom, addr: u32, data: &[u8], what: &str, rep: &Reporter) -> Result<()> {
    let start = Instant::now();
    let total = data.len() as u64;
    rom.write(addr, data, |n| rep.progress(n as u64, total))?;
    let s = start.elapsed().as_secs_f64().max(0.001);
    rep.log(format!("{what}: {} bytes in {s:.1} s ({:.2} MB/s)", data.len(), data.len() as f64 / s / 1e6));
    Ok(())
}

fn stage_name(state: u32) -> &'static str {
    match state {
        ST_GATE => "Checking FiiO's kernel and recovery",
        ST_IMAGE => "Checking the uploaded image",
        ST_SCAN => "Scanning for bad blocks",
        ST_WRITE => "Writing the rootfs",
        ST_FINAL => "Verifying the rootfs",
        ST_READ => "Reading the rootfs",
        _ => "Working",
    }
}

pub(crate) fn check_writer_version(s: &[u32]) -> Result<()> {
    if s.len() <= S_VERSION || s[S_MAGIC] != STATUS_MAGIC || s[S_VERSION] != PROTO_VERSION {
        return Err(Error::Device {
            msg: format!(
                "running writer protocol version {} (magic {:#010x}) does not match flasher protocol version {PROTO_VERSION}",
                s.get(S_VERSION).copied().unwrap_or(0),
                s.get(S_MAGIC).copied().unwrap_or(0),
            ),
            written: false,
        });
    }
    Ok(())
}

fn verify_running_writer(rom: &mut MaskRom) -> Result<()> {
    rom.write(WR_STATUS, &vec![0u8; WR_CLEAR_LEN as usize], |_| {})?;
    rom.write(WR_PLAN, &[0u8; PLAN_SIZE as usize], |_| {})?;
    rom.flush_caches()?;
    rom.start1(WR_LOAD)?;
    rom.wait_ready(Duration::from_secs(15)).map_err(|e| Error::Device {
        msg: format!("writer version probe did not return: {e}"),
        written: false,
    })?;
    let s = words(&rom.read(WR_STATUS, 64)?);
    check_writer_version(&s)
}

pub(crate) fn open_and_boot(rep: &Reporter) -> Result<(lock::Lock, power::Awake, MaskRom)> {
    let lock = lock::acquire()?;
    let info = wait_for_device(rep, Duration::from_secs(24 * 3600))?;
    rep.log(usb::describe(&info));
    let awake = power::keep_awake();
    let mut rom = MaskRom::open(&info)?;
    let cpu = rom.cpu_info(Duration::from_secs(2))?;
    if !cpu.starts_with("X2000") {
        return Err(Error::Usb(format!("the device reports CPU {cpu:?}, not X2000; power the Disc off and start mask-ROM mode again")));
    }
    boot_spl(&mut rom, rep)?;
    rep.stage("Loading the writer");
    rom.write_verified(WR_LOAD, WRITER)?;
    verify_running_writer(&mut rom)?;
    Ok((lock, awake, rom))
}

pub(crate) fn run_plan(
    rom: &mut MaskRom,
    plan: &Plan,
    kernels: &[&'static Version],
    mut image_data: Option<&[u8]>,
    mut owned_data: Option<Vec<u8>>,
    described_out: Option<&mut Option<String>>,
    mut on_check_image: impl FnMut(&[u32]) -> Result<()>,
    mut on_scan: impl FnMut(&[u32]) -> Result<()>,
    rep: &Reporter,
) -> Result<Vec<u32>> {
    rom.write(WR_STATUS, &vec![0u8; WR_CLEAR_LEN as usize], |_| {})?;
    rom.write_verified(WR_PLAN, &plan.bytes())?;
    rom.flush_caches()?;

    let t0 = Instant::now();
    let mut uploaded = false;
    let mut scan_checked = false;
    let mut last_state = u32::MAX;
    let mut phase_start = Instant::now();
    let mut desc = None;
    let status = loop {
        rep.check()?;
        let s = words(&rom.read(WR_STATUS, 1024)?);
        let state = s[S_STATE];
        if state != ST_NEW {
            check_writer_version(&s)?;
        }
        if state != last_state {
            if last_state != u32::MAX && last_state != ST_NEW {
                rep.log(format!("{}: {:.1} s", stage_name(last_state), phase_start.elapsed().as_secs_f64()));
            }
            phase_start = Instant::now();
            last_state = state;
            if state != ST_DONE && state != ST_FAILED && state != ST_NEW {
                rep.stage(stage_name(state));
            }
        }
        match state {
            ST_DONE | ST_FAILED => break s,
            ST_IMAGE if !uploaded => {
                on_check_image(&s)?;
                let v = *kernels.get(s[S_PAIR] as usize).ok_or_else(|| Error::Device { msg: format!("the writer chose pair {}", s[S_PAIR]), written: false })?;
                rep.log(format!("main kernel: FiiO {}", v.name));
                if image_data.is_none() && owned_data.is_none() {
                    let img = image::open(&stock::image(v, rep)?)?;
                    let pair = &plan.pairs[s[S_PAIR] as usize];
                    let data = img.load_blocks()?;
                    if img.flavor != Flavor::Stock(v) || img.blocks() != pair.nblocks || hex(&<sha2::Sha256 as sha2::Digest>::digest(&data)) != hex(&pair.image_sha) {
                        return Err(Error::Image(format!("{} is not FiiO's {} rootfs", img.path.display(), v.name)));
                    }
                    desc = Some(img.describe());
                    owned_data = Some(data);
                }
                let data = image_data.take().or(owned_data.as_deref()).expect("write job");
                rep.stage("Uploading the image");
                upload(rom, WR_IMAGE, data, "image upload", rep)?;
                uploaded = true;
                rep.stage(stage_name(ST_IMAGE));
            }
            ST_GATE => rep.progress(s[S_HASHED] as u64, gate_bytes()),
            ST_IMAGE | ST_FINAL => rep.progress(s[S_HASHED] as u64, s[S_TOTAL].max(1) as u64),
            ST_WRITE => {
                if !scan_checked {
                    on_scan(&s)?;
                    scan_checked = true;
                }
                rep.commit();
                rep.progress(s[S_DONE] as u64, (s[S_TOTAL] as u64 / crate::BLOCK as u64).max(1));
            }
            _ => {}
        }
        rom.start1(WR_LOAD)?;
        let took = rom.wait_ready(STEP_TIMEOUT).map_err(|e| Error::Device {
            msg: format!("{e}; the writer did not return. Unplug USB and hold Power about 6 s to reset the Disc"),
            written: rep_written(state),
        })?;
        if plan.command == CMD_PROBE || took > Duration::from_secs(3) {
            rep.log(format!("step {}: {}, {} ms", s[S_STEPS] + 1, stage_name(state), took.as_millis()));
        }
    };
    rep.log(format!("writer: {} steps in {:.1} s", status[S_STEPS], t0.elapsed().as_secs_f64()));
    if let (Some(out), Some(d)) = (described_out, desc) {
        *out = Some(d);
    }
    if status[S_STATE] == ST_FAILED {
        return Err(Error::Device { msg: failure_text(&status, kernels), written: status[S_ERASED] != 0 });
    }
    Ok(words(&rom.read(WR_STATUS, if plan.command == CMD_PROBE { WR_STATUS_LEN as usize } else { 1024 })?))
}

pub fn run(job: Job, rep: &Reporter) -> Result<Outcome> {
    let write = |flags, pairs| Plan { command: CMD_WRITE, flags, blocks_per_step: BLOCKS_PER_STEP, mib_per_step: MIB_PER_STEP, pairs, start_block: 0, expected_nand_id: 0, expected_good_blocks: 0, expected_bad_sha: [0u8; 32] };
    let (plan, kernels, image_data, mut described) = match &job {
        Job::Write { image, skip_same } => {
            let data = image.load_blocks()?;
            let sha: [u8; 32] = <sha2::Sha256 as sha2::Digest>::digest(&data).into();
            let kernels: Vec<&'static Version> = match image.flavor {
                Flavor::Stock(v) => vec![v],
                Flavor::Discfw { .. } => VERSIONS.iter().collect(),
            };
            let pairs = kernels.iter().map(|v| Pair { kernel: &v.kernel, nblocks: image.blocks(), image_sha: sha }).collect();
            (write(if *skip_same { FLAG_SKIP_SAME } else { 0 }, pairs), kernels, Some(data), Some(image.describe()))
        }
        Job::RestoreStock => {
            let kernels: Vec<&'static Version> = VERSIONS.iter().collect();
            let pairs = kernels.iter().map(|v| Pair { kernel: &v.kernel, nblocks: v.rootfs_blocks(), image_sha: unhex(v.rootfs_blocks_sha256) }).collect();
            (write(FLAG_SKIP_SAME, pairs), kernels, None, None)
        }
        Job::Probe => (Plan { command: CMD_PROBE, flags: 0, blocks_per_step: 1, mib_per_step: MIB_PER_STEP, pairs: Vec::new(), start_block: 0, expected_nand_id: 0, expected_good_blocks: 0, expected_bad_sha: [0u8; 32] }, Vec::new(), None, None),
    };
    let (_lock, _awake, mut rom) = open_and_boot(rep)?;
    let full = run_plan(&mut rom, &plan, &kernels, image_data.as_deref(), None, Some(&mut described), |_| Ok(()), |_| Ok(()), rep)?;
    let summary = match &job {
        Job::Write { .. } | Job::RestoreStock => {
            let final_sha = sha_at(&full, S_FINAL_SHA);
            let want = plan.pairs.get(full[S_PAIR] as usize).map(|p| hex(&p.image_sha)).unwrap_or_default();
            if final_sha != want {
                return Err(Error::Device { msg: format!("read-back sha256 {final_sha}, expected {want}"), written: true });
            }
            if full[S_ECC_UNCOR] != 0 {
                rep.log(format!("stock kernel and recovery hashed as FiiO's although {} page(s) reported uncorrectable ECC (first: page {})", full[S_ECC_UNCOR], full[S_ECC_UNCOR_PG]));
            }
            format!(
                "{}: {} blocks written, {} unchanged, {} retried, {} bad blocks skipped; read back and verified",
                described.as_deref().unwrap_or("image"),
                full[S_WRITTEN],
                full[S_SKIPPED],
                full[S_RETRIED],
                full[S_NBAD]
            )
        }
        Job::Probe => probe_report(&full),
    };
    Ok(Outcome { summary, status: full })
}

/// Reads the status block a writer left in the Disc's RAM, without loading or running anything.
pub fn attach(rep: &Reporter) -> Result<Vec<u32>> {
    let _lock = lock::acquire()?;
    let info = wait_for_device(rep, Duration::from_secs(5))?;
    rep.log(usb::describe(&info));
    let mut rom = MaskRom::open(&info)?;
    let cpu = rom.cpu_info(Duration::from_secs(2)).map_err(|e| Error::Usb(format!("{e}: the writer may still be running")))?;
    rep.log(format!("CPU info {cpu:?}"));
    Ok(words(&rom.read(WR_STATUS, WR_STATUS_LEN as usize)?))
}

pub fn status_lines(s: &[u32]) -> String {
    let w = |i: usize| s[i];
    format!(
        "magic {:#010x} state {} error {} detail {:#x} steps {} erased {} hashed {} total {}\n{}",
        w(S_MAGIC),
        w(S_STATE),
        w(S_ERROR),
        w(S_DETAIL),
        w(S_STEPS),
        w(S_ERASED),
        w(S_HASHED),
        w(S_TOTAL),
        probe_report(s)
    )
}

fn uncor_note(s: &[u32]) -> String {
    match s[S_ECC_UNCOR] {
        0 => String::new(),
        n => format!(", {n} reported uncorrectable (first: page {})", s[S_ECC_UNCOR_PG]),
    }
}

pub(crate) fn gate_bytes() -> u64 {
    VERSIONS.iter().map(|v| v.kernel.len as u64).max().unwrap_or(0) + RECOVERY.iter().map(|b| b.len as u64).sum::<u64>()
}

pub(crate) fn rep_written(state: u32) -> bool {
    state >= ST_WRITE
}

/// A main kernel FiiO ships but this image does not go with gets a pointer to the right stock update.
pub(crate) fn failure_text(s: &[u32], kernels: &[&'static Version]) -> String {
    if s[S_ERROR] == E_BASE_MISMATCH && s[S_DETAIL] == 0 {
        let found = stock::by_kernel(s[S_BASE], &sha_at(s, S_BASE + 2));
        if let (Some(v), [want]) = (found, kernels) {
            return format!(
                "the Disc has FiiO's {} kernel, and FiiO's {} rootfs does not go with it; restore with FiiO's {} update ({})",
                v.name, want.name, v.name, v.zip_name
            );
        }
    }
    error_text(s[S_ERROR], s[S_DETAIL])
}

pub fn probe_report(s: &[u32]) -> String {
    let mut r = String::new();
    let nand = nand_name(s[S_NAND_ID]).unwrap_or("unknown");
    r += &format!("NAND {:04x} ({nand}), A0 {:#04x}, B0 {:#04x}\n", s[S_NAND_ID], s[S_A0], s[S_B0]);
    r += &format!(
        "CP0 Config0 {:#010x} (kseg0 cache mode {}), ROM's CP0 Status {:#010x} (IE {}), CPCCR {:#010x}, CPAPCR {:#010x}, CPMPCR {:#010x}\n",
        s[S_CONFIG0],
        s[S_CONFIG0] & 7,
        s[S_CP0_STATUS],
        s[S_CP0_STATUS] & 1,
        s[S_CPCCR],
        s[S_CPAPCR],
        s[S_CPMPCR]
    );
    for (i, name) in ["main kernel", "recovery kernel", "recovery rootfs"].iter().enumerate() {
        let w = S_BASE + i * 10;
        let sha = sha_at(s, w + 2);
        let verdict = match i {
            0 => stock::by_kernel(s[w], &sha).map_or_else(|| format!("= no FiiO version known ({})", stock::names()), |v| format!("= FiiO {}", v.name)),
            _ if s[w] == RECOVERY[i - 1].len && sha == RECOVERY[i - 1].sha256 => "= FiiO recovery 18".into(),
            _ => "!= FiiO recovery 18".into(),
        };
        r += &format!("{name}: {} bytes, {} bad blocks, sha256 {sha} {verdict}\n", s[w], s[w + 1]);
    }
    r += &format!("stock kernel and recovery ECC: {} page(s) corrected{}\n", s[S_ECC_FIXED], uncor_note(s));
    let nbad = s[S_NBAD] as usize;
    let bad: Vec<String> = s[S_BAD..S_BAD + nbad.min(MAX_BAD as usize)].iter().map(|b| format!("{b} (mtd2 {})", b - MTD2_FIRST)).collect();
    r += &format!("mtd2 bad blocks (OOB byte 0 of page 0 != ff, ECC on, as the stock kernel reads it): {nbad}: {}\n", bad.join(", "));
    let odd = |base: usize, label: &str| -> String {
        let list: Vec<String> = (0..MTD2_BLOCKS as usize)
            .filter(|&i| s[base + i] & 0xffff != 0xffff)
            .map(|i| format!("{} ({:08x})", i, s[base + i]))
            .collect();
        format!("{label}: {} block(s) with OOB bytes 0-1 != ffff: {}\n", list.len(), list.join(", "))
    };
    r += &odd(S_OOB_P0, "page 0, ECC off");
    r += &odd(S_OOB_P1, "page 1, ECC off");
    r += &odd(S_OOB_P0_ECC, "page 0, ECC on");
    let names = ["init", "gate", "image", "scan", "write", "final", "done", "failed"];
    let cyc: Vec<String> = names
        .iter()
        .enumerate()
        .filter_map(|(i, n)| {
            let v = s[S_CYCLES + i * 2] as u64 | (s[S_CYCLES + i * 2 + 1] as u64) << 32;
            (v != 0).then(|| format!("{n} {v}"))
        })
        .collect();
    if !cyc.is_empty() {
        r += &format!("CP0 Count per phase: {}\n", cyc.join(", "));
    }
    r
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::maskrom::plan::unhex;

    fn status(kernel: &str, recovery_ok: bool) -> Vec<u32> {
        let mut s = vec![0u32; WR_STATUS_LEN as usize / 4];
        let mut put = |w: usize, len: u32, sha: &str| {
            s[w] = len;
            for (i, c) in unhex(sha).chunks(4).enumerate() {
                s[w + 2 + i] = u32::from_le_bytes(c.try_into().unwrap());
            }
        };
        put(S_BASE, 4_423_744, kernel);
        for (i, p) in RECOVERY.iter().enumerate() {
            put(S_BASE + (i + 1) * 10, p.len, if recovery_ok { p.sha256 } else { kernel });
        }
        s
    }

    #[test]
    fn mismatch_names_the_stock_update_that_fits() {
        let mut s = status(VERSIONS[1].kernel.sha256, true);
        s[S_ERROR] = E_BASE_MISMATCH;
        let t = failure_text(&s, &[&VERSIONS[0]]);
        assert!(t.contains("FiiO's V2.73 kernel") && t.contains("V2.57 rootfs") && t.contains(VERSIONS[1].zip_name), "{t}");
        let all: Vec<&'static Version> = VERSIONS.iter().collect();
        let unknown = status(&"ab".repeat(32), true);
        let mut u = unknown.clone();
        u[S_ERROR] = E_BASE_MISMATCH;
        for t in [failure_text(&u, &all), failure_text(&u, &[&VERSIONS[0]])] {
            assert!(t.contains("the main kernel is not FiiO's") && t.contains("V2.57 or V2.73") && t.contains("to V2.73 first"), "{t}");
        }
        s[S_DETAIL] = 1;
        assert!(failure_text(&s, &[&VERSIONS[0]]).starts_with("the recovery kernel is not FiiO's"));
    }

    #[test]
    fn probe_names_the_stock_version() {
        let r = probe_report(&status(VERSIONS[1].kernel.sha256, true));
        assert!(r.contains(&format!("main kernel: 4423744 bytes, 0 bad blocks, sha256 {} = FiiO V2.73", VERSIONS[1].kernel.sha256)), "{r}");
        assert_eq!(r.matches("= FiiO recovery 18").count(), 2, "{r}");
        let r = probe_report(&status(&"ab".repeat(32), false));
        assert!(r.contains("= no FiiO version known (V2.57 or V2.73)") && r.matches("!= FiiO recovery 18").count() == 2, "{r}");
    }

    #[test]
    fn writer_bin_matches_sources() {
        use std::collections::BTreeMap;
        let core_dir = std::path::Path::new(env!("CARGO_MANIFEST_DIR"));
        let writer_dir = core_dir.join("../../writer");
        let stamp_path = core_dir.join("payload/writer.sha256");
        let stamp = std::fs::read_to_string(&stamp_path)
            .unwrap_or_else(|e| panic!("missing {}: {e} (run make -C flasher-app/writer install)", stamp_path.display()));
        let mut recorded = BTreeMap::new();
        for line in stamp.lines() {
            let Some((hash, name)) = line.split_once("  ") else {
                panic!("malformed line in {}: {line:?}", stamp_path.display());
            };
            recorded.insert(name, hash);
        }
        let bin_hash = recorded.remove("writer.bin").expect("writer.bin entry in writer.sha256");
        assert_eq!(crate::sha256_hex(WRITER), bin_hash, "embedded payload/writer.bin is stale; run make -C flasher-app/writer install");
        let mut on_disk = Vec::new();
        for entry in std::fs::read_dir(&writer_dir).unwrap() {
            let entry = entry.unwrap();
            let path = entry.path();
            if !path.is_file() {
                continue;
            }
            let name = entry.file_name().into_string().unwrap();
            let ext = path.extension().and_then(|e| e.to_str());
            if name == "Makefile" || matches!(ext, Some("c" | "h" | "S" | "ld")) {
                on_disk.push(name);
            }
        }
        on_disk.sort();
        for name in &on_disk {
            let want = recorded.remove(name.as_str())
                .unwrap_or_else(|| panic!("writer/{name} missing from writer.sha256; run make -C flasher-app/writer install"));
            let bytes = std::fs::read(writer_dir.join(name)).unwrap();
            assert_eq!(crate::sha256_hex(&bytes), want, "writer/{name} changed without rebuilding payload/writer.bin");
        }
        assert!(recorded.is_empty(), "extra entries in writer.sha256: {recorded:?}");
    }
}

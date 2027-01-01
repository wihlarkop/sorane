//! Read and apply a Sorane Sky preset without restarting services.

use std::time::Duration;

use sha2::{Digest, Sha256};

use super::client::{PasswordSource, SshSession};
use super::{RemoteShell, host_label, parse_host, posix_shell_quote};
use crate::image::hex;
use crate::{Error, Reporter, Result};

const ROOT: &str = "/usr/data/discfw";
const TIMEOUT: Duration = Duration::from_secs(20);

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SkyPreset {
    pub id: &'static str,
    pub name: &'static str,
    pub description: &'static str,
    pub swatch_top: [u8; 3],
    pub swatch_bottom: [u8; 3],
}

pub const PRESETS: [SkyPreset; 4] = [
    SkyPreset {
        id: "default",
        name: "Open Sky Default",
        description: "Live time-of-day gradient",
        swatch_top: [34, 76, 132],
        swatch_bottom: [128, 192, 225],
    },
    SkyPreset {
        id: "tokyo-dusk",
        name: "Tokyo Dusk",
        description: "Warm violet and amber dusk",
        swatch_top: [98, 53, 133],
        swatch_bottom: [248, 165, 81],
    },
    SkyPreset {
        id: "alpine-dawn",
        name: "Alpine Dawn",
        description: "Crisp rose and cerulean morning",
        swatch_top: [53, 115, 180],
        swatch_bottom: [247, 163, 182],
    },
    SkyPreset {
        id: "nordic-snow",
        name: "Nordic Snow",
        description: "Cool slate and ice blue",
        swatch_top: [72, 93, 119],
        swatch_bottom: [179, 221, 236],
    },
];

fn preset(id: &str) -> Result<SkyPreset> {
    PRESETS
        .iter()
        .copied()
        .find(|p| p.id == id)
        .ok_or_else(|| Error::Image("unrecognized Sky preset ID".into()))
}

/// Stage and verify exact contents in the destination directory before the atomic rename.
pub fn apply_sky_preset_with_shell(shell: &mut dyn RemoteShell, id: &str) -> Result<SkyPreset> {
    let selected = preset(id)?;
    let id = posix_shell_quote(selected.id)?;
    let dir = posix_shell_quote(ROOT)?;
    let payload = format!("{}\n", selected.id);
    let len = payload.len();
    let hash = hex(&Sha256::digest(payload.as_bytes()));
    let cmd = format!(
        "D={dir}; F=\"$D/sky.preset\"; \
         [ ! -L \"$D\" ] && mkdir -p \"$D\" && [ ! -L \"$F\" ] && \
         {{ [ ! -e \"$F\" ] || [ -f \"$F\" ]; }} || exit 1; \
         T=$(mktemp \"$D/.sky.preset.XXXXXX\") || exit 1; \
         trap 'rm -f \"$T\"' EXIT; \
         printf '%s\\n' {id} > \"$T\" && chmod 0644 \"$T\" && \
         [ \"$(wc -c < \"$T\")\" -eq {len} ] && \
         H=$(sha256sum \"$T\") && [ \"${{H%% *}}\" = '{hash}' ] && \
         mv -fT \"$T\" \"$F\""
    );
    shell.ok(&cmd, TIMEOUT)?;
    Ok(selected)
}

/// Missing files use Open Sky Default. Reject malformed or unrecognized on-disk contents.
pub fn read_sky_preset_with_shell(shell: &mut dyn RemoteShell) -> Result<SkyPreset> {
    let dir = posix_shell_quote(ROOT)?;
    // SSH text output strips newlines. Verify the byte count and exact hash instead.
    let cmd = format!(
        "D={dir}; F=\"$D/sky.preset\"; [ ! -L \"$D\" ] && [ ! -L \"$F\" ] || exit 1; \
         if [ ! -e \"$F\" ]; then exit 3; fi; \
         [ -f \"$F\" ] && N=$(wc -c < \"$F\") && [ \"$N\" -le 32 ] && \
         H=$(sha256sum \"$F\") && printf '%s %s\\n' \"$N\" \"${{H%% *}}\""
    );
    let (output, code) = shell.run(&cmd, TIMEOUT)?;
    if code == 3 {
        return preset("default");
    }
    if code == 0 {
        let mut fields = output.split_whitespace();
        if let (Some(len), Some(hash), None) = (fields.next(), fields.next(), fields.next())
            && let Ok(len) = len.parse::<usize>()
            && let Some(found) = PRESETS.iter().copied().find(|p| {
                let payload = format!("{}\n", p.id);
                len == payload.len() && hash == hex(&Sha256::digest(payload.as_bytes()))
            })
        {
            return Ok(found);
        }
    }
    Err(Error::Net(
        "could not read a valid sky.preset on the Disc".into(),
    ))
}

pub fn apply_sky_preset_over_ssh(
    host: &str,
    password: PasswordSource<'_>,
    id: &str,
    rep: &Reporter,
) -> Result<SkyPreset> {
    preset(id)?;
    let mut shell = connect(host, password, rep)?;
    rep.check()?;
    rep.stage("Applying Sky preset");
    rep.commit();
    apply_sky_preset_with_shell(&mut shell, id)
}

pub fn read_sky_preset_over_ssh(
    host: &str,
    password: PasswordSource<'_>,
    rep: &Reporter,
) -> Result<SkyPreset> {
    let mut shell = connect(host, password, rep)?;
    rep.check()?;
    rep.stage("Reading active Sky preset");
    read_sky_preset_with_shell(&mut shell)
}

fn connect(host: &str, password: PasswordSource<'_>, rep: &Reporter) -> Result<SshSession> {
    let (host, port) = parse_host(host)?;
    rep.check()?;
    rep.stage("Connecting to the Disc over Wi-Fi");
    rep.log(format!("ssh root@{}", host_label(&host, port)));
    SshSession::connect(&host, port, password, rep)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Read;

    #[derive(Default)]
    struct MockShell {
        file: Option<String>,
        calls: usize,
        fail_verification: bool,
    }

    impl RemoteShell for MockShell {
        fn run(&mut self, cmd: &str, _: Duration) -> Result<(String, i32)> {
            self.calls += 1;
            assert!(cmd.starts_with("D='/usr/data/discfw'; F=\"$D/sky.preset\";"));
            assert!(
                cmd.contains("[ ! -L \"$D\" ] && [ ! -L \"$F\" ]")
                    || cmd.contains("[ ! -L \"$D\" ] && mkdir -p \"$D\" && [ ! -L \"$F\" ]")
            );
            if cmd.contains("mktemp") {
                let selected = PRESETS
                    .iter()
                    .find(|p| cmd.contains(&format!("printf '%s\\n' '{}' > \"$T\"", p.id)))
                    .expect("writes a quoted allowlisted ID");
                let contents = format!("{}\n", selected.id);
                let hash = hex(&Sha256::digest(contents.as_bytes()));
                let size_check = format!("[ \"$(wc -c < \"$T\")\" -eq {} ]", contents.len());
                let expected_finish = format!(
                    "{size_check} && H=$(sha256sum \"$T\") && [ \"${{H%% *}}\" = '{hash}' ] && mv -fT \"$T\" \"$F\""
                );
                assert!(cmd.contains("T=$(mktemp \"$D/.sky.preset.XXXXXX\")"));
                assert!(cmd.contains("trap 'rm -f \"$T\"' EXIT;"));
                assert!(cmd.contains("chmod 0644 \"$T\" &&"));
                assert!(cmd.ends_with(&expected_finish));
                if self.fail_verification {
                    return Ok(("verification failed".into(), 1));
                }
                self.file = Some(contents);
                return Ok((String::new(), 0));
            }
            assert!(cmd.contains("N=$(wc -c < \"$F\")"));
            assert!(cmd.contains("H=$(sha256sum \"$F\")"));
            let Some(contents) = self.file.as_ref() else {
                return Ok((String::new(), 3));
            };
            Ok((
                format!(
                    "{} {}",
                    contents.len(),
                    hex(&Sha256::digest(contents.as_bytes()))
                ),
                0,
            ))
        }

        fn stream_upload(
            &mut self,
            _: &mut dyn Read,
            _: &str,
            _: u64,
            _: &mut dyn FnMut(u64) -> Result<()>,
        ) -> Result<()> {
            panic!("unexpected stream upload")
        }

        fn download_bytes(&mut self, _: &str, _: Duration) -> Result<Vec<u8>> {
            panic!("unexpected download")
        }
    }

    #[test]
    fn allowlisted_presets_roundtrip_with_atomic_verified_write() {
        let mut shell = MockShell::default();
        assert_eq!(read_sky_preset_with_shell(&mut shell).unwrap(), PRESETS[0]);
        assert_eq!(
            PRESETS.map(|p| p.id),
            ["default", "tokyo-dusk", "alpine-dawn", "nordic-snow"]
        );
        for selected in PRESETS {
            assert_eq!(
                apply_sky_preset_with_shell(&mut shell, selected.id).unwrap(),
                selected
            );
            assert_eq!(read_sky_preset_with_shell(&mut shell).unwrap(), selected);
        }
    }

    #[test]
    fn arbitrary_and_injected_ids_never_reach_remote_shell() {
        let mut shell = MockShell::default();
        for id in [
            "",
            "Default",
            "oslo",
            "../default",
            "default\n",
            "default'; reboot #",
        ] {
            assert!(apply_sky_preset_with_shell(&mut shell, id).is_err());
        }
        assert_eq!(shell.calls, 0);
    }

    #[test]
    fn failed_verification_preserves_active_file() {
        let mut shell = MockShell {
            file: Some("default\n".into()),
            fail_verification: true,
            ..Default::default()
        };
        assert!(apply_sky_preset_with_shell(&mut shell, "alpine-dawn").is_err());
        assert_eq!(read_sky_preset_with_shell(&mut shell).unwrap(), PRESETS[0]);
    }

    #[test]
    fn malformed_existing_preset_is_an_error() {
        let mut shell = MockShell::default();
        for contents in ["default", "default\n\n", "unknown\n"] {
            shell.file = Some(contents.into());
            assert!(read_sky_preset_with_shell(&mut shell).is_err());
        }
    }
}

# Sorane Studio rebrand

The desktop companion is **Sorane Studio**. Its window title, navigation header, command-line help, and desktop
metadata use that name. The home screen credits upstream with “Sorane Studio — built on discfw”.

| Surface | Name and compatibility |
| --- | --- |
| CLI | `sorane-studio` is the primary executable and the default for `cargo run`. `discfw-flasher` is built from the same entry point and accepts the same subcommands, arguments, and flags. |
| Linux packages | The menu launches `sorane-studio`. The package keeps the `discfw-flasher` package, desktop, and icon IDs and installs `discfw-flasher` as a symlink to `sorane-studio`. |
| macOS and Windows | macOS bundle display metadata and Windows product metadata use Sorane Studio. The existing workflows package the legacy executable and artifact filenames. macOS also retains its existing bundle ID. |
| Source and data | The `flasher-app/` directory, Cargo package IDs `discfw-flasher` and `discfw-flasher-core`, Rust module paths, and `discfw-flasher` local data and cache directories keep their existing names. |

For example, use `sorane-studio probe` or `discfw-flasher probe` for the same read-only check. Both command
names also accept `restore-stock --zip FILE` and retain the existing recovery and confirmation behavior.
The package selectors `cargo test -p discfw-flasher` and `cargo test -p discfw-flasher-core` still select
the app and core, respectively. Cargo runs the app tests through the primary binary by default.

Use `studio-vX.Y.Z` for Sorane Studio desktop release tags. Existing firmware channels, signature checks,
and OTA settings retain their current configuration. [Sorane releases](https://github.com/wihlarkop/sorane/releases)

Sorane Studio is licensed under GPL-3.0-or-later and builds on Oleg Antonyan’s discfw. Credit diskOS for the
RAM loader, adapted NAND register sequences, and hardware research. The repository license, upstream notices,
and payload-specific licensing and source notes apply. [LICENSE](../../LICENSE), [discfw source](https://github.com/olegantonyan/discfw),
[diskOS source](https://github.com/b0hemia/diskOS), [payload provenance](../../flasher-app/crates/core/payload/README.md)

## Pending verification

The rebrand received source review and a staged Git whitespace check. Run the build, tests, and headless
Slint check separately when authorized. From the repository root in PowerShell, run:

```powershell
Set-Location flasher-app
cargo test --workspace --locked
cargo build --release --locked
./target/release/sorane-studio.exe --help
./target/release/discfw-flasher.exe --help
./target/release/sorane-studio.exe probe --help
./target/release/discfw-flasher.exe restore-stock --help
$env:DISCFW_SCREENSHOT_DIR = Join-Path $env:TEMP 'sorane-studio-v137-shots'
cargo test --locked -p discfw-flasher --bin sorane-studio gui::tests::render_ui_screenshots -- --ignored --exact
```

Inspect `home.ppm` and `home_wide.ppm` for the attribution and expanded navigation branding. Open
`target/release/sorane-studio.exe` without arguments to verify the native window title, which the headless
Slint renderer does not capture. Consult the owner gates before any device write.
[Migration and restore guide](MIGRATION-AND-RESTORE.md)

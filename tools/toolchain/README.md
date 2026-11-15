# Local compiler inspection

`inspect_compiler.py` is an optional, read-only helper for an operator-selected compiler already installed on the host. It runs only `--version`, `-dumpmachine`, and `-print-sysroot`, each with a four-second timeout. It does not use a shell, download/install software, change host configuration, write a manifest, or inspect firmware. Displayed probe output is capped at 1,024 characters.

```powershell
python tools/toolchain/inspect_compiler.py --compiler C:\path\to\selected-gcc.exe
```

Probe `PASS` means only that the local command returned success. `UNSUPPORTED`, `TIMEOUT` and `NOT_RUN` are reported separately. The JSON always reports `target_compatibility.status` as `UNKNOWN`: no compiler self-report proves the DISC firmware ABI or grants rights to a sysroot or library. Do not attach output containing local paths to a public issue or PR without reviewing it.

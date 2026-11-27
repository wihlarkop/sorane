# Sorane contributor notes

Sorane uses [b0hemia/diskOS](https://github.com/b0hemia/diskOS) as its source foundation. Keep upstream functionality, commit history, license notices, third-party source, installer, and recovery paths intact. Follow upstream guidance in [`agents/AGENTS.md`](agents/AGENTS.md) and the applicable build documentation.

- Keep changes within an approved Sorane issue. Do not start UI redesign, mock playback, emulation, reverse engineering, or device integration without its own approved scope.
- Do not flash, install to, or write to a physical device unless the owner separately approves that operation.
- Do not add stock firmware, root filesystems, generated firmware images, device credentials, or private Sorane content to commits.
- Preserve existing upstream checks and build instructions; report the exact commands and outcomes used.
- Keep upstream attribution and all applicable GPL and third-party notices with the files they cover.

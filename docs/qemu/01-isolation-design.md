# QEMU-01 Stage 4 — Isolation design and owner gates

**Disposition: DESIGN ONLY.** No VM has been provisioned or started, no hypervisor setting has been changed, and no MIPS guest ELF has been executed. Stage 4 remains NOT RUN pending independent exact-HEAD review and a separate owner GO after host capability and isolation evidence are reviewed.

## Owner-reported inputs (not independently reproduced)

- Stage 0 preflight and pinned source snapshot: PASS.
- Stage 1 pinned GCC 11.2.0 cross-toolchain: PASS.
- Stage 2 real ELF ABI verifier: PASS.
- Separate no-executable-stack ELF: PASS, GNU_STACK RW, SHA-256 8caa8ba468e9e5dda842af1653a5770366e8d66252a243cd6039e1c43b28e26a.
- Original ELF remains a separate comparison artifact: SHA-256 6070c751eedab76fe4e8dc34fd6cde2f5bc8b8e278298796cb9b926d7bf36612.
- Stage 3 WSL QEMU identity: qemu-mipsel 10.2.1, package qemu-user 1:10.2.1+ds-1ubuntu3.3, /usr/bin/qemu-mipsel, SHA-256 7d30ccb62bb20c49fc405636df39362c41f748c0fc053675a8866ffabab13432.

These facts are owner-reported. The WSL binary is not automatically the binary in a future VM. Record and review the guest's own package provenance, version and hash. If its hash differs, pin the observed guest binary; do not assume the WSL identity transfers.

## Read-only host capability discovery

Do not enable Windows features, change UEFI settings, install a hypervisor, or create a VM as part of this task. First collect this read-only PowerShell output:

    Get-ComputerInfo -Property WindowsProductName, WindowsVersion, OsBuildNumber
    Get-CimInstance Win32_Processor |
      Select-Object Name, VirtualizationFirmwareEnabled, SecondLevelAddressTranslationExtensions
    systeminfo.exe | Select-String -Pattern 'Hyper-V Requirements|Virtualization Enabled|Second Level Address Translation|VM Monitor Mode|Data Execution Prevention'
    Get-WindowsOptionalFeature -Online -FeatureName Microsoft-Hyper-V-All |
      Select-Object FeatureName, State
    Get-Command Get-VM, Get-VMHost, Get-VMSwitch -ErrorAction SilentlyContinue |
      Select-Object Name, Source

Microsoft documents edition and hardware prerequisites, including SLAT, VM Monitor Mode extensions, firmware virtualization, and DEP. Edition support varies by Windows version and Microsoft page, so decide from the owner's actual edition/build and feature query rather than assuming support: [Hyper-V installation requirements](https://learn.microsoft.com/en-us/windows-server/virtualization/hyper-v/get-started/install-hyper-v) and [Hyper-V hardware requirements](https://learn.microsoft.com/en-us/windows-server/virtualization/hyper-v/host-hardware-requirements).

Use Hyper-V only if already available/enabled and all requirements pass. The owner did not authorize enabling it or rebooting. If unavailable, inspect whether an already-installed VirtualBox or VMware hypervisor can prove the same isolation gates. Do not install one or alter Windows configuration. If neither option is already available, stop and ask the owner to choose a separately reviewed hosted runner or authorize a hypervisor change. WSL2 is not the alternative; it shares the Windows host boundary.

## Proposed disposable Linux VM

Create a fresh, single-purpose VM for one run, then destroy it. Use an official Ubuntu Server LTS ISO and verify its checksum and signing key against Ubuntu release metadata. Install a minimal console-only guest with no owner accounts, SSH keys, tokens, private library data, firmware, or secrets.

| Resource or channel | Proposed value |
| --- | --- |
| vCPU | 1 |
| Guest RAM | Fixed 2 GiB, with an enforced hypervisor maximum |
| System disk | New 8 GiB dynamically allocated VHDX with maximum enforced |
| Network during provisioning | Temporary package-download access; never execute the target ELF |
| Network during execution | No virtual NIC attached, not merely a firewall rule |
| Shared folders, clipboard, enhanced session | None; basic VM console only |
| Host devices, USB, SD, PCI passthrough | None |
| Input transfer | Read-only ISO containing only hardened ELF and SHA-256 manifest |
| Output transfer | Dedicated virtual data disk for bounded logs/receipts, detached before host inspection |

These values are proposed resource bounds, not proof of isolation.

## Provisioning procedure — only after a separate owner GO

1. Verify the official installer ISO checksum/signature. Record source URL, release, checksum file, signing key fingerprint, and local ISO hash.
2. Create a fresh Generation 2 Hyper-V VM (or equivalent using an already-installed hypervisor). Apply the resource profile above. During provisioning only, attach a temporary network adapter to install OS updates and the distribution's signed qemu-user package. Do not copy the host QEMU binary into the guest.
3. Record guest release, package repositories, package name/version, package origin, package ownership, qemu-mipsel --version, executable path, and SHA-256. Use the distro package manager's signature verification. No repository credentials or secrets may enter the VM.
4. Shut down the guest. Remove its virtual NIC entirely. Disable enhanced session, clipboard/drive redirection, guest file-copy integration, and device passthrough. Keep only virtual display/keyboard, VM system disk, read-only input ISO, and dedicated output disk. No NAT, default switch, bridged, host-only, or internal network adapter may remain.
5. Prepare an input ISO containing only elf_probe.noexecstack.mipsel and a text manifest with its SHA-256, PR source HEAD, and owner hardened ELF receipt hash. Record ISO SHA-256 on host. Mount read-only in guest and recheck the ELF hash before any run.
6. Create a fresh empty output VHDX. Do not use shared folders, clipboard, SMB, SSH, WSL paths, or host-mounted directories.

If setup requires installing/enabling a hypervisor, rebooting, or changing firmware/host configuration, stop; that is outside this source-only authorization.

## Isolation evidence before any JSON receipt

A JSON true is only an assertion. Do not create isolation-receipt.json, pass an all-true object to the runner, or create a Stage 4 execution receipt until raw host and guest evidence is captured, independently reviewed, and accepted, followed by a separate explicit owner GO.

### Host evidence

Record VM name, hypervisor/version, and a configuration export/hash. For Hyper-V collect:

    $vm = 'Sorane-QEMU01-Disposable'
    Get-VM -Name $vm | Format-List Name, State, Generation, ProcessorCount, MemoryStartup, MemoryMinimum, MemoryMaximum, Path
    Get-VMNetworkAdapter -VMName $vm | Format-List *
    Get-VMIntegrationService -VMName $vm | Format-Table Name, Enabled, PrimaryStatusDescription -Auto
    Get-VMAssignableDevice -VMName $vm | Format-List *
    Get-VMDvdDrive -VMName $vm | Format-List Path, ComputerName
    Get-VMHardDiskDrive -VMName $vm | Format-List Path, ControllerType, ControllerNumber, ControllerLocation
    Get-VMSwitch | Format-Table Name, SwitchType -Auto

Review the export/settings for no VM network adapter; no shared folder, clipboard, or guest file-copy channel; no assigned host device; and only the VM system disk, read-only input ISO, and dedicated output disk. Confirm CPU/RAM/disk bounds. Command output alone does not prove every host policy or hypervisor integrity; include settings export/screenshots. VirtualBox/VMware needs equivalent exports proving the same facts.

### Guest evidence

Before creating any isolation JSON, record timestamped raw output on the dedicated output disk:

    date -Is
    id
    uname -a
    cat /etc/os-release
    ip -brief link
    ip -4 route show table all
    ip -6 route show table all
    cat /proc/net/route
    cat /etc/resolv.conf
    findmnt -R
    lsblk -o NAME,TYPE,SIZE,RO,RM,FSTYPE,LABEL,MOUNTPOINTS

Expected: nonzero uid; loopback only; no IPv4/IPv6 default or usable route; no DNS resolver; and only expected guest storage, read-only input ISO, and dedicated output disk mounted. Any unexpected interface, route, mount, device, or host integration channel is STOP. Guest checks supplement host evidence; they cannot prove absence of host access by themselves. Record QEMU package provenance and recheck QEMU and hardened ELF hashes. Do not execute the ELF during evidence collection.

### Independent review then receipt

1. Owner sends host capability outputs, VM configuration and host evidence, guest evidence, installer/package provenance, and ISO/ELF/QEMU hashes to ChatGPT.
2. ChatGPT reviews exact outputs against these gates and reports PASS/FAIL/NOT VERIFIED for each. Missing or ambiguous evidence means STOP. No JSON receipt is created during review.
3. Only after written review GO and a separate explicit owner authorization may the owner create an isolation evidence-index JSON. It must link/hash the raw evidence, VM configuration export, artifact manifest, and review result; identify reviewer and timestamp; and include the runner's required gate fields and exact limits.
4. The JSON is an index to externally reviewable evidence, not proof or authentication. The runner is not an isolation detector and cannot turn a failed/unreviewed host configuration into PASS.

## Runner and resource review

tools/qemu/abi-probe/run_isolated_qemu.py is a bounded process launcher, not a VM manager or isolation verifier. The original version accepted caller booleans, hashed QEMU/ELF only after execution, overwrote existing output, and killed only the direct child on timeout.

This PR's source-only repair now requires caller-pinned QEMU/ELF SHA-256 before even qemu --version; records expected and before/after hashes for QEMU, ELF, and the evidence-index bytes and fails on identity changes; requires successful qemu --version before guest launch; refuses receipt overwrite, avoids following an output symlink, and writes with exclusive/no-follow flags plus fsync; prints a receipt digest for external recording; and starts QEMU in its own process group to kill it on timeout. Existing non-root and exact resource limits remain.

The evidence-index booleans remain assertions. A receipt hash only detects later modification if the digest is retained separately in a trusted review record. It does not authenticate its creator or prove VM settings.

Current runner limits: CPU 3 seconds, RLIMIT_AS 134217728 bytes, output file size 1 MiB, no core dump, and wall timeout 5 seconds. RLIMIT_AS limits virtual address space and causes mmap/brk failures at the cap ([Linux getrlimit(2)](https://man7.org/linux/man-pages/man2/getrlimit.2.html)). QEMU user mode manages guest address space and documents guest virtual-address reservation options ([QEMU user-mode options](https://www.qemu.org/docs/master/user/main.html)). Therefore 128 MiB may prevent QEMU from mapping the guest even if resident memory is small. Feasibility is NOT VERIFIED for this QEMU and ELF. Do not raise or remove the cap silently. A limit failure is a failed smoke, not authority to retry relaxed. Review the exact cap before execution.

The VM hard memory maximum is an additional outer bound, not a replacement for process limits. The runner's qemu --version identity subprocess has a 3-second timeout but does not receive the guest RLIMITs; it is host-side identity inspection rather than MIPS execution and remains inside the proposed VM hard memory cap.

## STOP / GO

**Current STOP:** host edition/capability results have not been supplied; no hypervisor chosen/reviewed; no VM exists; no isolation JSON exists; no MIPS guest execution occurred.

GO requires, in order:

- [ ] Owner provides read-only host edition, feature, and virtualization capability output.
- [ ] An already available hypervisor meets the VM profile. Any install, feature enable, reboot, or firmware change needs separate owner authorization.
- [ ] Independent review accepts host evidence: no network, shared folders/clipboard/file copy, host-device passthrough, secrets, firmware, or private data.
- [ ] Independent review accepts guest evidence: identity, no usable route/DNS, expected mounts/devices, package provenance, and artifact hashes.
- [ ] Independent review and owner agree the unresolved RLIMIT_AS=128 MiB feasibility; no implicit limit change.
- [ ] ChatGPT provides written exact-evidence GO, then owner separately authorizes Stage 4.
- [ ] Only then create the evidence-index JSON and run the reviewed command once. Save stdout/stderr, status, elapsed time, receipt, and a separately recorded receipt SHA-256 to the output disk.
- [ ] After guest shutdown, confirm output VHDX is detached before mounting it read-only on host and hashing evidence.

If a gate fails or cannot be independently shown, Stage 4 remains BLOCKED / NOT RUN. Do not run QEMU from WSL or an ordinary host shell.

## Execution and cleanup — template only, NOT AUTHORIZED NOW

After every GO gate above, substitute reviewed exact paths and pins and a new output file:

    python3 tools/qemu/abi-probe/run_isolated_qemu.py       /mnt/sorane-input/elf_probe.noexecstack.mipsel       --qemu /usr/bin/qemu-mipsel       --expected-qemu-sha256 '<reviewed guest QEMU SHA-256>'       --expected-elf-sha256 '8caa8ba468e9e5dda842af1653a5770366e8d66252a243cd6039e1c43b28e26a'       --isolation-receipt /mnt/sorane-output/isolation-evidence-index.json       --output /mnt/sorane-output/qemu01-execution-receipt.json

The runner proves only that the supplied process ran with its own configured limits and input hashes matched. It cannot verify host networking, disposability, host mounts, or device passthrough.

After collecting evidence, shut down VM; detach input ISO and output VHDX; mount output VHDX read-only on host; copy/hash receipts and logs; then delete VM, disks, ISO, and any checkpoints using the hypervisor's normal management UI/tools. Retain only reviewed evidence and required hashes. Confirm the VM and disks are gone. Cleanup is NOT complete until that confirmation is recorded.

## Evidence status

| Gate | Status | Basis |
| --- | --- | --- |
| Stage 0 preflight/source snapshot | PASS (owner-reported) | WSL preflight and pinned source snapshot completed. |
| Stage 1 cross-toolchain | PASS (owner-reported) | Pinned GCC 11.2.0 build completed. |
| Stage 2 original ELF ABI verifier | PASS (owner-reported) | Real ELF and repaired verifier result recorded in 01-abi-probe.md. |
| Stage 2 hardened ELF | PASS (owner-reported) | Separate ELF has GNU_STACK RW; hash above; original preserved. |
| Stage 3 QEMU identity | PASS (owner-reported) | WSL QEMU 10.2.1 package and binary hash above. |
| Host capability and hypervisor selection | NOT RUN | Read-only owner results requested. |
| Disposable VM configuration | NOT RUN | No VM provisioned or launched. |
| Host/guest isolation evidence | NOT RUN | No evidence collected or independently reviewed. |
| QEMU target ELF execution | BLOCKED / NOT RUN | Requires exact-evidence review and separate owner GO. |
| Resource-limit feasibility | NOT VERIFIED | RLIMIT_AS 128 MiB untested with this emulator and target. |
| VM cleanup | NOT RUN | No VM exists to clean up. |

No firmware, stock mq_player, device, USB, SD, or private music was used. If later approved, QEMU user mode demonstrates only a Linux syscall smoke, not DISC firmware or Sorane device compatibility.

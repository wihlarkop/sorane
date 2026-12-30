# Playbook Uji Hardware: diskOS (V2.73) → Sorane Next

Panduan langkah demi langkah untuk sesi uji hardware **FiiO SNOWSKY DISC** milik pemilik saat berpindah dari **stock V2.73 + diskOS terbaru (`1.3.0`)** ke **Sorane Next** (basis `discfw`, kernel stock FiiO Linux 4.4.94, `MAINLINE=0`, UI `discui` LVGL 9.6, backend MPD).

Dokumen pendamping:
- [`sorane/docs/V273-NOTES.md`](V273-NOTES.md) — hash resmi V2.73 / V2.57 / Recovery 18 / blob `/fiio` dan risiko khusus V2.73.
- [`sorane/docs/MIGRATION-AND-RESTORE.md`](MIGRATION-AND-RESTORE.md) — gerbang Go/No-Go Wave 0 §8 dan prosedur restore stock.

> [!CAUTION]
> **Jangan flash atau menulis ke NAND** sebelum semua gerbang First Device Install di [`MIGRATION-AND-RESTORE.md`](MIGRATION-AND-RESTORE.md#5-go-no-go-checklists-wave-0-8) berstatus siap dan pemilik memberi izin eksplisit.

---

## Kondisi Awal

- Perangkat: **FiiO SNOWSKY DISC** dengan firmware stock **V2.73** + **diskOS terbaru (`1.3.0`)**.
- Status partisi: baik diskOS maupun Sorane Next (`discfw`) **hanya menulis `mtd2`** (rootfs). `mtd0` (U-Boot), `mtd1` (kernel V2.73), `mtd3`/`mtd4` (Recovery 18), `mtd5` (flag OTA), dan `mtd6` (MAC/data unik unit) tidak disentuh.
- **Catatan penting:** transisi langsung dari `diskOS 1.3.0` di atas V2.73 ke `discfw`/Sorane Next **belum pernah diuji di perangkat keras**, dan mayoritas dokumentasi upstream `discfw` ditulis pada V2.57. Perlakukan semua perilaku runtime V2.73 sebagai **belum terverifikasi sampai diuji langsung**.
- **Jangan update firmware stock melewati V2.73** — hash kernel baru akan ditolak oleh `discfw-flasher`.

---

## Fase 0 — Persiapan & Backup (Wajib Sebelum Sentuh NAND)

Sorane Next (`discfw`) **tidak membaca** database, playlist, maupun favorites dari stock atau diskOS, dan akan me-mount microSD **read-only** di mode Player.

1. **Ekspor playlist & favorites dari diskOS**
   - Ekspor semua playlist / favorites (misalnya ke format `.m3u` di folder `Playlists/` pada microSD), lalu **salin ke PC**.
2. **Buat backup penuh `mtd2` lewat `discfw-flasher backup` & simpan backup diskOS**
   - Masuk mask-ROM mode lalu jalankan backup read-only `mtd2` sebelum flash pertama (lihat Fase 1.2b).
   - Pastikan backup stock yang dibuat saat instalasi diskOS juga masih aman tersimpan offline di PC. **Jangan dihapus atau ditimpa.**
   - Catat pengaturan diskOS yang dipakai untuk pembanding baterai `#63`: brightness, Wi-Fi on/off, BT on/off & codec, volume, perkiraan jumlah lagu, serta tipe filesystem microSD (exFAT / FAT32).
   - **Catatan `mtd7` (`/usr/data`):** `discfw` menulis hanya di dalam `/usr/data/discfw/` (plus menyinkronkan RTC lewat `hwclock -w -u`) dan tidak menyentuh file diskOS/stock di `/usr/data`, namun berbagi ruang 83 MiB UBIFS.
3. **Unduh & verifikasi SHA-256 ZIP resmi FiiO V2.73 (wajib) dan V2.57 (cadangan opsional)**

| Versi | Nama file | URL resmi | SHA-256 wajib cocok |
|---|---|---|---|
| **V2.73** (wajib) | `SNOWSKY_DISC_update_20261216_v273.zip` | `https://fiio-firmware.fiio.net/DISC/SNOWSKY_DISC_update_20261216_v273.zip` | `ea48a14a4867495ed0867ce7c123819b64db42a98fbe29f5a36c097cf5cd8b63` |
| V2.57 (cadangan) | `SNOWSKY_DISC_update_20260909_v257.zip` | `https://fiio-firmware.fiio.net/DISC/SNOWSKY_DISC_update_20260909_v257.zip` | `2bfad000609440bcbf492468e9e5f8f3d5e0bade797323431a15b5755688bfcf` |

   Verifikasi di **Windows (PowerShell)**:
   ```powershell
   Get-FileHash -Algorithm SHA256 .\SNOWSKY_DISC_update_20261216_v273.zip
   ```
   Verifikasi di **Linux / WSL**:
   ```sh
   sha256sum SNOWSKY_DISC_update_20261216_v273.zip
   ```
   Digest harus sama **persis karakter demi karakter**. Jangan lanjut jika berbeda.

4. **Siapkan daya & kabel**
   - Pastikan baterai **> 40%** **DAN** gunakan port USB PC yang stabil / hub bertenaga selama penulisan NAND.
   - Siapkan **kabel data USB-C** yang sudah teruji stabil (bukan kabel charge-only).
   - **Peringatan power-cut:** meski tidak menjadi brick permanen (Mask-ROM SoC tetap hidup), terputusnya daya saat `mtd2` sedang ditulis membuat perangkat tidak bisa boot sampai di-reflash ulang lewat Mask-ROM dari PC.
5. **Siapkan PC & `discfw-flasher`**
   - **Windows** (disarankan) atau **Linux** (disarankan). Hindari **macOS** untuk flashing karena issue upstream `#3`.
   - Windows: siapkan hak administrator untuk memasang driver WinUSB saat diminta oleh `discfw-flasher`.
   - Linux: pasang udev rule sekali dengan `discfw-flasher udev --install`.
6. **Siapkan image CI Sorane Next & verifikasi hash-nya**
   - Pastikan image `discfw-*.squashfs` berasal dari build CI branch `next` yang lolos host tests, dan cek terhadap `sha256sums.txt` serta `discfw-flasher check <image.squashfs>`.
   - Catatan: image pre-release Sorane Next saat ini **unsigned** (menunggu penandatanganan terpisah `#75`).
7. **Siapkan file uji audio di microSD**
   - Sample rate beragam: 44.1 / 48 / 96 / 192 / 384 kHz (FLAC/WAV).
   - Dua track berurutan untuk uji gapless.
   - Satu file **DTS-CD / DTS-in-WAV** (untuk uji keamanan di Fase 2 — **wajib tanpa earphone**).

---

## Fase 1 — Instalasi & Boot Pertama

### 1.1 Masuk Mode Mask-ROM
1. Matikan player sepenuhnya (power off).
2. Tekan dan tahan tombol **Volume Down**.
3. Colokkan kabel data **USB-C** ke PC.
4. Tahan **Volume Down** selama ±3 detik, lalu lepas. **Layar tetap hitam** — itu normal.

### 1.2 Probe Read-Only (WAJIB Sebelum Install)
```sh
discfw-flasher probe
```
Pastikan output cocok dengan baseline V2.73 berikut:
- Chip **X2000** terdeteksi.
- `mtd1` (kernel): **V2.73** (`4,423,744` bytes, SHA-256 `74c021b70d2f13c15fb0b66f98fef0e26de49b179466fb448b0a21387a6c8153`).
- `mtd3` (recovery kernel): **Recovery 18** (`4,051,008` bytes, SHA-256 `9561ccb7ad1bd752eb421509847760a5a88d4ccb49c8a75eb6710b1e9aaf9113`).
- `mtd4` (recovery rootfs): **Recovery 18** (`16,527,360` bytes, SHA-256 `73b0f8e834d36c0fae9b23f8832df59195bd0f4252a42a1afe4dd15ce0898780`).

> [!WARNING]
> **Perhatian khusus V2.73 (`mtd4`):** firmware stock V2.73 bisa menjalankan aplikasi pihak ketiga dari microSD. Jika aplikasi tersebut pernah memodifikasi `mtd4`, `discfw-flasher probe` akan **menolak** perangkat. Jika itu terjadi, **STOP segera** dan jangan memaksa flash.

Simpan output lengkap `discfw-flasher probe` sebagai bukti.

### 1.2b Backup Read-Only `mtd2` Sebelum Flash Pertama (WAJIB)
Dengan player di mode mask-ROM (atau masuk ulang mask-ROM setelah `probe`):
```sh
discfw-flasher backup ./backups/diskos-v273
```
(Atau gunakan GUI `discfw-flasher` → **Back up current firmware** → pilih folder kosong.)
- Read-only: tidak ada erase/program/unlock pada NAND.
- Menyimpan `mtd2.bin` (seluruh blok bagus `mtd2`) dan `manifest.json` (ukuran, SHA-256, chip ID, versi kernel `mtd1`, tanggal) secara atomik setelah mencocokkan SHA-256 sisi perangkat.
- Setelah `probe` dan `backup` selesai, cabut USB lalu tahan **Power ±6 detik**, lalu masuk ulang ke mode mask-ROM sebelum `install`.

### 1.3 Instalasi Image CI Sorane Next
Dengan player masuk ulang di mode mask-ROM:
```sh
discfw-flasher install --allow-unverified /path/to/discfw-XXXX.squashfs
```
(Atau gunakan GUI `discfw-flasher` → **Install** → pilih file `.squashfs` → centang konfirmasi unverified.)
- Catatan: `--latest`/`--nightly` saat ini ditolak karena belum ada release key (`#75`), dan file lokal wajib memakai `--allow-unverified` serta ketik `flash` pada prompt konfirmasi.
- Proses berlangsung sekitar **1–2 menit** (termasuk read-back & verifikasi SHA-256 penuh).
- **Jangan cabut kabel USB** selama proses penulisan.

### 1.4 Keluar dari Mask-ROM & Boot Pertama
1. Setelah flasher selesai tanpa error, **cabut kabel USB**.
2. Tahan tombol **Power** selama **±6 detik** untuk menyalakan player.
3. Catat waktu boot hingga UI tampil pertama kali, lalu colok USB kembali untuk membuka shell (`scripts/disc-sh` di Linux/WSL atau terminal serial ACM di Windows).

### 1.5 Pemeriksaan Boot & Hardening (via USB shell)
Jalankan dan simpan hasilnya:
```sh
cat /etc/discfw-release
cat /run/boot.log
dmesg | grep -iE 'fiio|sha256|squashfs|error|fail|ubi'
mount | grep /media/sd
ls -la /usr/libexec/discfw/ota 2>&1 || true
discfw cfg net.mpd
discfw cfg net.ssh
ls -la /usr/data/discfw/ssh/ 2>&1 || true
```
Yang harus terlihat:
- Semua 7 blob `/fiio` lolos pemeriksaan SHA-256 oleh `S11modules`, tanpa error squashfs.
- `/media/sd` ter-mount **read-only** (`ro`).
- **OTA mati:** `/usr/libexec/discfw/ota` tidak ada (atau `discfw ota` tidak aktif).
- **`net.mpd` default `0`:** MPD hanya mendengarkan Unix socket `/run/mpd.sock` sampai diaktifkan manual.
- **`ssh-import` opt-in:** belum ada file `/usr/data/discfw/ssh/allow-sd-import` sehingga key di `<SD>/SSH/` **tidak** otomatis diimpor.

---

## Fase 2 — Uji Audio & Keselamatan

> [!CAUTION]
> **ATURAN KESELAMATAN — TANPA EARPHONE DULU!**
> Cabut semua earphone / IEM dari port **3.5 mm** dan **4.4 mm** sebelum menjalankan:
> - Pemutaran **DTS-CD / DTS-in-WAV** (tidak didukung `discfw`, berisiko mengeluarkan derau putih keras),
> - `/usr/libexec/discfw-test/filtertest.sh`,
> - `/usr/libexec/discfw-test/dretest.sh`,
> - `/usr/libexec/discfw-test/spdiftest.sh`.
> Jika perlu mendengar suara saat uji DTS-in-WAV, gunakan **speaker dengan volume sangat pelan** saja.

### 2.1 DTS-CD / DTS-in-WAV (Tanpa Earphone)
- Putar file DTS-in-WAV **tanpa earphone** (atau lewat speaker sangat pelan).
- Pastikan tidak membuat daemon audio/UI hang atau crash, dan perhatikan apakah keluar noise keras atau langsung dilewati. Catat hasilnya.

### 2.2 Semua 6 Filter DAC (Verifikasi Fix `1efa0e9`)
Dengan **earphone dilepas**:
```sh
/usr/libexec/discfw-test/filtertest.sh
```
Pastikan semua 6 filter pada kernel stock (`fast_ll`, `slow_ll`, `slow_pc`, `fast_pc`, `nos`, `wideband`) berstatus `PASS` baik saat ganti live maupun setelah DAC power-down.
- Catatan: pada kernel stock FiiO, `wideband` dipetakan ke filter FiiO `0x02` (fast low-latency dengan DC offset removal); di mainline 7.4 dipetakan ke mode wideband 192 kHz.

### 2.3 DRE & Balance
Dengan **earphone dilepas**:
```sh
/usr/libexec/discfw-test/dretest.sh
```
Lalu pasang earphone pada volume rendah dan uji manual `audio.balance` (kiri / tengah / kanan) serta `audio.dre` on/off untuk memastikan tidak ada pop/distorsi.

### 2.4 Jack 3.5 mm & 4.4 mm
- Pasang dan cabut **3.5 mm**, lalu **4.4 mm**.
- Cek `discctl status` — pastikan `jack`, `jack35`, `jack44`, dan `jack44mv` berubah akurat.
- Pastikan saat plug terakhir dicabut, pemutaran otomatis pause (`audio.pause_jack_out=1`).
- Uji EQ terpisah (`eq.jack35` vs `eq.jack44`).

### 2.5 S/PDIF (3.5 mm)
Dengan **earphone dilepas** (sambungkan ke DAC eksternal lewat kabel 3.5 mm → RCA coax jika tersedia):
```sh
/usr/libexec/discfw-test/spdiftest.sh
```
- Pastikan DAC internal tetap mati (`power down`), port 4.4 mm senyap.
- Pastikan `vol.spdif` terpisah dari `vol.dac` — saat `audio.spdif` dimatikan kembali, volume 100% S/PDIF **tidak** bocor ke earphone!

### 2.6 External USB DAC (Mode Player)
Hubungkan dongle/DAC USB-C ke port USB player (uji lewat **SSH** karena USB serial shell nonaktif saat DAC eksternal terpasang):
```sh
/usr/libexec/discfw-test/usbdactest.sh
```
- Pastikan audio berpindah otomatis dalam 1–2 detik, volume hardware/software & tombol media bekerja, EQ `eq.usb` aktif, dan pause saat DAC dicabut (`audio.pause_usb_loss`).
- Opsional: uji lewat hub USB-C dengan PD charger (memastikan charging tetap jalan saat DAC terpasang).

### 2.7 Mode USB Storage & USB DAC (PC → Disc)
- **USB Storage:** `Settings → System → USB storage… → Once` → pastikan microSD terbaca/tertulis di PC → eject di PC → kembali ke Player mode → library otomatis scan ulang (`lib.scan_after_usb`).
- **USB DAC Mode:** `Settings → System → USB DAC… → Once` → cek sound card `"discfw USB DAC"` di PC pada 44.1 / 48 / 96 / 192 / 384 kHz (uji volume tombol Disc + slider PC, lalu keluar ke Player mode). *Catatan: tidak ada USB serial shell di mode ini; gunakan SSH jika perlu.*

### 2.8 Gapless, Sample Rate, Crossfade & EQ
```sh
/usr/libexec/discfw-test/ratetest.sh /media/sd/<folder_uji_rate>
/usr/libexec/discfw-test/transport.sh /media/sd/<folder_album_gapless>
/usr/libexec/discfw-test/skiplat.sh
/usr/libexec/discfw-test/skipstress.sh
```
- Uji manual **crossfade** (mis. 3 s + `play.crossfade_skip_album`) dan **MixRamp**.
- Uji **EQ per-output** (minimal aktifkan 1 preset pada 3.5 mm / 4.4 mm dan pastikan suara berubah tanpa clipping atau glitch).

---

## Fase 3 — Uji Konektivitas & Mode

### 3.1 Wi-Fi, mDNS & Waktu
- Hubungkan ke Wi-Fi melalui `Settings → Wi-Fi → Networks`.
- Cek `discfw wifi status` dan IP address, serta hostname `snowsky-disk-XXXX.local` (mDNS).
- Reboot dan pastikan koneksi tersambung ulang & jam NTP sinkron (tidak ada tanda `?` di jam).

### 3.2 SSH / SFTP & Verifikasi Opt-In `ssh-import`
1. **Uji negatif (default aman):** letakkan file `.pub` di `<SD>/SSH/` tanpa membuat file opt-in, remount / reboot, lalu pastikan:
   - `logread | grep ssh` menampilkan pesan `ignoring /media/sd/SSH (create /usr/data/discfw/ssh/allow-sd-import to allow SD key import)`.
   - Key **tidak** masuk ke `/usr/data/discfw/ssh/root/authorized_keys`.
2. **Uji positif (opt-in atau password):**
   - Salah satu cara:
     - `touch /usr/data/discfw/ssh/allow-sd-import` lalu `/usr/libexec/discfw/ssh-import` (uji opt-in SD), **atau**
     - `scripts/disc-ssh-key` lewat USB, **atau**
     - set `net.ssh_password` dari `Settings → Wi-Fi → SSH password`.
   - Uji `ssh -4 root@snowsky-disk-XXXX.local` (pakai `-4` karena tidak ada IPv6) dan uji **SFTP** (cek symlink `sd` dan `discfw`).
3. **Verifikasi `net.mpd`:**
   - Dengan `net.mpd=0` (default): port TCP `6600` **tidak** mendengarkan (`ss -tln` / `netstat -tln`).
   - Opsional: ubah `discfw set net.mpd 1`, tes MPD client dari jaringan, lalu kembalikan `discfw set net.mpd 0` bila tidak dipakai.

### 3.3 Bluetooth TX (Headphone / IEM / Car Unit)
- Pair, disconnect, reconnect otomatis, dan matikan/nyalakan ulang BT.
- Uji **setiap codec yang didukung perangkat BT Anda** (tahan baris perangkat → Codec): **SBC (High/XQ/XQ+)**, **AAC**, **aptX**, **aptX HD**, **LDAC (Adaptive/High/Std/Mobile)**, **Opus**.
- Cek **baterai headset** di status bar / lock screen / daftar perangkat (`bt.battery=1`).
- Cek **tombol AVRCP** (play/pause/next/prev) dan **metadata/position AVRCP** (terutama jika punya head unit mobil).
- **Absolute volume (`bt.abs_volume`):** **turunkan volume dulu** sebelum mengaktifkan, lalu cek tombol volume headset sinkron dengan player.

### 3.4 Bluetooth RX (`btrx`)
- `Settings → System → Bluetooth receiver… → Once`.
- Pair dari HP, putar musik (uji SBC/AAC/aptX/aptX HD yang didukung HP).
- Uji kontrol play/next/prev, sinkronisasi volume, dan pause saat jack dicabut.

### 3.5 AirPlay 2 & RTP Receiver
- **AirPlay 2 (`airplay`):** `Settings → System → AirPlay receiver… → Once`. Stream dari Mac/iPhone/iPad (atau PipeWire RAOP) dan jalankan `/usr/libexec/discfw-test/airplaytest.sh` lewat SSH.
- **RTP Receiver (`rtp`, opsional jika memakai Linux + PipeWire):** `Settings → System → RTP receiver… → Once` dan jalankan `/usr/libexec/discfw-test/rtptest.sh 5` lewat SSH.

### 3.6 Screen Sleep / Lock / Wake & Power Control
> [!WARNING]
> Pada catatan upstream (`docs/DEEP_SCREEN_SLEEP.md`, uji V2.73 tanggal 2026-12-22), deep screen power-off pernah memicu **shutdown mendadak** dan **distorsi BT** di V2.73 (kemudian di-revert). Pantau bagian ini dengan teliti!

- Lakukan **10× siklus** tekan Power (screen off → tunggu 10–30 s → screen on → unlock), baik saat idle, saat memutar lewat DAC 3.5/4.4 mm, maupun saat memutar lewat **Bluetooth**.
- Pastikan tidak ada black screen permanen, reboot/shutdown sendiri, atau distorsi audio BT.
- Uji **reboot normal** (`discfw reboot` / `discreset`) dan **power off** bersih (pastikan posisi lagu terakhir tersimpan).

---

## Fase 4 — Baseline Memori & Baterai (`#63`) vs diskOS

Gunakan kondisi yang **sama persis** dengan pengukuran diskOS (brightness, volume, file musik/album, status Wi-Fi, status BT & codec).

### 4.1 Snapshot Memori (`MemAvailable`, `HighAtomic`, `smaps` Private Dirty, `majflt`)
Jalankan helper satu kali ini di **3 kondisi**: (A) idle setelah boot, (B) saat daftar Songs/Library dibuka, dan (C) saat playback aktif (BT off & BT on):

```sh
echo "=== MEMINFO ==="
grep -E 'MemTotal|MemFree|MemAvailable|Buffers|Cached|HighAtomic|Slab|AnonPages' /proc/meminfo
echo "=== PROCESSES (RSS / majflt / Private_Dirty kB) ==="
for p in mpd discd discsys discui bluetoothd bluealsa; do
  for pid in $(pidof "$p" 2>/dev/null); do
    maj=$(awk '{print $12}' "/proc/$pid/stat" 2>/dev/null)
    rss=$(awk '/^VmRSS:/{print $2}' "/proc/$pid/status" 2>/dev/null)
    pdirty=$(awk '/^Private_Dirty:/{s+=$2} END{print s+0}' "/proc/$pid/smaps" 2>/dev/null)
    echo "$p pid=$pid rss_kb=${rss:-?} majflt=${maj:-?} private_dirty_kb=${pdirty:-?}"
  done
done
```
Simpan output lengkap dari ketiga kondisi untuk dibandingkan langsung dengan diskOS.

### 4.2 Log Baterai (3× Run BT Off & 3× Run BT On)
- Lakukan **3× run** untuk **BT off** (Wi-Fi off, layar off, volume & track sama, durasi konsisten mis. 30–60 menit per run) dan **3× run** untuk **BT on** (codec & headset yang sama).
- Rekam periodik setiap 60 detik (bisa dijalankan lewat SSH/USB shell):
```sh
while true; do
  echo "$(date -u +%FT%TZ) $(discctl battery)"
  sleep 60
done > /tmp/bat-run.log &
```
  (Atau catat manual ke file di PC lewat `scripts/disc-sh 'discctl battery'` agar tidak hilang saat reboot; hentikan job background saat run selesai.)
- Kolom `discctl battery`: `cap mv ma temp limit skip state vbus stage cycles health typec ichg`.

### 4.3 Suhu Charging & Penetapan `battery.temp_max`
Saat ini `battery.temp_max` default bernilai `0` (pembatas suhu nonaktif). Lakukan pengamatan saat charging:
1. Mulai charging dari level rendah/menengah (~30–50%) dengan `battery.current=normal` (1.3 A), lalu catat `discctl battery` tiap 2 menit (perhatikan `temp`, `ma`, `vbus`, `stage`, `state`).
2. Ulangi singkat dengan `battery.current=reduced` (0.6 A) untuk perbandingan suhu puncak.
3. Verifikasi perilaku **`charge limit`** (`battery.limit=80`, `state=held`) vs **`charge full`** (`discfw charge full` / tombol ⚡ di shade).
4. Dari suhu puncak stabil yang terbaca (dan suhu ruang saat pengujian), usulkan batas aman `battery.temp_max` (dengan histeresis 3 °C yang sudah ada di `discd`).

---

## Fase 5 — Rollback ke Stock V2.73 / diskOS

Gunakan prosedur ini kapan saja jika ditemukan regresi serius atau setelah sesi uji selesai dan ingin kembali ke stock/diskOS.

### 5.1 Kembali ke Stock FiiO V2.73
1. Pastikan baterai **> 40%** dan kabel USB-C terhubung ke PC.
2. Masuk **mode mask-ROM** (matikan player → tahan **Volume Down** → colok USB → tahan ±3 detik → lepas; layar hitam).
3. Jalankan:
   ```sh
   discfw-flasher restore-stock --zip /path/to/SNOWSKY_DISC_update_20261216_v273.zip
   ```
   (Atau GUI `discfw-flasher` → **Restore stock firmware** → pilih ZIP V2.73 offline.)
   - Flasher akan mendekripsi & memverifikasi SHA-256 rootfs terhadap `stock.rs`, memastikan cocok dengan `mtd1` (V2.73), menulis **hanya `mtd2`**, lalu membaca balik seluruh image untuk memverifikasi SHA-256.
   - Perkiraan waktu: **±3 menit**.
4. Cabut kabel USB, tahan **Power** ±6 detik untuk boot ke stock V2.73.

### 5.2 Kembali ke diskOS `1.3.0`
- Dengan backup `mtd2` yang dibuat pada Fase 1.2b, masuk mode mask-ROM dan jalankan:
  ```sh
  discfw-flasher restore-backup ./backups/diskos-v273
  ```
  (Atau GUI `discfw-flasher` → **Restore from backup** → pilih folder backup → ketik `flash`.)
  Flasher memeriksa manifest & SHA-256 `mtd2.bin`, memastikan chip NAND, kernel `mtd1`, dan Recovery 18 cocok, lalu menulis **hanya `mtd2`** lewat jalur terverifikasi.
- Karena baik diskOS maupun Sorane Next hanya menulis `mtd2` (dan membiarkan data diskOS seperti `/usr/data/diskos.conf` tetap utuh di `mtd7`), Anda juga dapat menginstal ulang image **diskOS** menggunakan installer diskOS / backup stock diskOS dari Fase 0.
- Pulihkan playlist/favorites dari salinan offline Fase 0 bila diperlukan.

---

## Checklist Hasil Ringkas

Isi kolom **Status** dengan `PASS`, `FAIL`, `SKIP`, atau `PENDING`, dan tuliskan angka/observasi penting di **NOTES**.

| Fase | Item Uji | Status | NOTES |
|---|---|---|---|
| 0 | Ekspor playlist/favorites dari diskOS & simpan ke PC | PENDING | |
| 0 | Backup stock diskOS tersimpan offline | PENDING | |
| 0 | ZIP resmi V2.73 diunduh & SHA-256 cocok (`ea48a14a...`) | PENDING | |
| 0 | Baterai >40% + kabel USB-C stabil + PC Windows/Linux siap | PENDING | |
| 1 | `discfw-flasher probe` cocok V2.73 (`mtd1`) & Recovery 18 (`mtd3`/`mtd4`), lalu `backup` `mtd2` berhasil | PENDING | |
| 1 | Install image CI Sorane Next selesai & read-back OK | PENDING | hash image: |
| 1 | Boot pertama berhasil + waktu `/run/boot.log` tercatat | PENDING | waktu: |
| 1 | `S11modules` 7 blob `/fiio` OK, tanpa error squashfs, `/media/sd` RO | PENDING | |
| 1 | OTA mati, `net.mpd=0`, `ssh-import` opt-in tidak aktif | PENDING | |
| 2 | Uji DTS-CD/WAV **tanpa earphone** (tidak hang/crash) | PENDING | |
| 2 | 6 filter DAC (`filtertest.sh`, fix `1efa0e9`) | PENDING | |
| 2 | DRE (`dretest.sh`) & balance (`audio.balance`) | PENDING | |
| 2 | Jack 3.5 mm & 4.4 mm + deteksi cabut/colok (`discctl status`) | PENDING | |
| 2 | S/PDIF 3.5 mm (`spdiftest.sh`) & volume terpisah dari DAC | PENDING | |
| 2 | External USB DAC (`usbdactest.sh`) + hub PD (opsional) | PENDING | |
| 2 | USB storage mode (read/write, eject, auto-scan) | PENDING | |
| 2 | USB DAC mode (PC → Disc, 44.1–384 kHz) | PENDING | |
| 2 | Gapless, skip latency, sample-rate 44.1–384 kHz (`ratetest.sh`) | PENDING | |
| 2 | Crossfade / MixRamp & EQ per-output | PENDING | |
| 3 | Wi-Fi connect/reconnect, mDNS, NTP sync | PENDING | |
| 3 | SSH opt-in SD import (uji tolak default + uji terima opt-in) & SFTP | PENDING | |
| 3 | BT TX codec: SBC / AAC / aptX / aptX HD / LDAC / Opus | PENDING | codec teruji: |
| 3 | BT TX AVRCP kontrol, metadata, baterai headset, abs_volume | PENDING | |
| 3 | BT RX (`btrx`) dari HP | PENDING | |
| 3 | AirPlay 2 (`airplaytest.sh`) | PENDING | |
| 3 | RTP receiver (`rtptest.sh`, opsional) | PENDING | |
| 3 | Screen off/on/lock 10× siklus (idle, DAC, & BT aktif) | PENDING | |
| 3 | Reboot bersih (`discreset`) & shutdown menyimpan posisi | PENDING | |
| 4 | Snapshot `MemAvailable`, `HighAtomic`, `smaps` private dirty, `majflt` | PENDING | |
| 4 | Baterai BT OFF (3× run) vs diskOS | PENDING | avg mA/drop: |
| 4 | Baterai BT ON (3× run) vs diskOS | PENDING | avg mA/drop: |
| 4 | Suhu charging (1.3 A vs 0.6 A) & usulan `battery.temp_max` | PENDING | peak °C: |
| 4 | `charge limit` (`held`) vs `charge full` | PENDING | |
| 5 | Kesiapan / verifikasi rollback ke stock V2.73 atau diskOS | PENDING | |

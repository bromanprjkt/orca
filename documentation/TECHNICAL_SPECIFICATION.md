# Spesifikasi teknis

## Arah platform

Target platform terdiri dari [enam lapisan ORCA](ARCHITECTURE.md#enam-lapisan). Sistem dasar produksi dibangun dari sumber dengan resep ORCA, OpenRC menjadi pengelola layanan awal, dan API native tidak bergantung pada Qt atau basis data apk. Wayland/XWayland serta Android Runtime + Framework menjadi kompatibilitas opsional. [Manifes platform](../build/platform/orca.json) dan [tahapan migrasi](PLATFORM_MIGRATION.md) membedakan target tersebut dari kontrak build transisi di bawah.

## Antarmuka implementasi transisi

| Lapisan | Kontrak |
|---|---|
| CPU dan ABI | ARM64 little-endian. Program userspace dinamis memakai `aarch64-linux-musl` dan loader `/lib/ld-musl-aarch64.so.1`. |
| Kernel | Linux `7.3.11-orca`. Profil `virt` menghasilkan Image ARM64. Profil `topaz` dan `tapas` menguji driver dan DTB. Profil [topaz-userdebug](USERDEBUG.md) memuat driver UFS, GPT dan ext4 langsung di kernel. |
| Sistem dasar | Alpine ARM64. Pada Topaz, `/sbin/orca-init` memeriksa root UFS lalu menjalankan BusyBox init sebagai PID 1. OpenRC mengatur runlevel dan apk mengelola paket. |
| Tampilan | Profil Topaz grafis menjalankan server Qt Wayland Compositor di proses shell. Aplikasi XDG Shell memakai koneksi Wayland terpisah. Backend layar server mencoba EGLFS melalui Mesa Freedreno, DMA-BUF dan simpledrm, lalu linuxfb melalui DRM atau fbdev jika prasyarat gagal. QEMU juga menyediakan pengujian Wayland dengan Weston. [Uji fisik](INTEGRATION.md#uji-fisik-build-53116858329) menampilkan frame FD610 melalui DMA-BUF dan simpledrm. Interval median 99–108 ms masih gagal memenuhi sasaran 60 Hz. |
| Layanan perangkat | [Profil grafis](USERDEBUG.md#layanan-profil-grafis) memakai D-Bus untuk NetworkManager, BlueZ dan fprintd. ModemManager menyediakan data SIM melalui `mmcli`. Telemetri daya berasal dari `power_supply`. |
| Aplikasi | Shell membaca basis data apk, direktori yang dipilih dan antarmuka Linux. Fitur eksperimental memerlukan opsi peluncuran khusus. |

## Struktur sumber

| Lokasi | Tanggung jawab |
|---|---|
| `build/` | Versi, hash, konfigurasi, patch dan asal dependensi. |
| `device/xiaomi/redmi-note-12-4g/` | Sumber driver, deskripsi perangkat dan referensi kernel Android. |
| `system/` | Konfigurasi init serta inventaris perangkat keras. |
| `core/` | Implementasi layanan dan akses perangkat native. Modul daya C dapat dibangun tanpa Qt. |
| `framework/include/orca/` | Header API native ORCA yang masih eksperimental. |
| `build/platform/` | Arah arsitektur, lapisan, batas kompatibilitas dan status migrasi. |
| `ui/shell/` | Klien C++, komponen QML dan aset visual. |
| `scripts/build/` | Perakitan sysroot, rootfs, kernel, klien dan paket QEMU. |
| `scripts/validation/` | Pemeriksaan konfigurasi, sumber, artefak dan bukti boot. |
| `tests/` | Uji unit, integrasi, boot, paket dan antarmuka. |
| `.github/workflows/` | Validasi perubahan dan kompilasi silang dengan runner x86_64. |

## Kontrak artefak

Perakit menulis hasil ke direktori baru. Setiap tahap memeriksa daftar berkas, sumber yang relevan dan checksum sebelum menggunakan keluaran tahap sebelumnya. Manifes memisahkan identitas build dari hash konten. Percobaan ulang CI harus menghasilkan pasangan artefak dengan nomor percobaan yang sama.

| Artefak | Isi wajib dan pemeriksaan |
|---|---|
| Program musl | ELF AArch64 PIE, loader musl, hanya dependensi libc, tanpa RPATH atau RUNPATH. Dua kompilasi bersih harus identik. |
| Rootfs | `orca-aarch64.tar`, `alpine.json`, `manifest.json`, `build.log` dan `SHA256SUMS`. Periksa arsitektur, hak akses, akun, tautan, paket dan layanan. |
| Kernel | `kernel.config`, manifes, log dan checksum. Mode Image memerlukan header ARM64 dan konfigurasi tertanam yang cocok. |
| Topaz userdebug | `userdata.ext4` 512 MiB untuk konsol atau 2 GiB untuk grafis, fragmen Kconfig, manifes dan checksum. Periksa label `ORCA_DEBUG`, blok 4 KiB, konsistensi ext4, kepemilikan, hak akses dan program init. Cocokkan `userdata_sha256` dengan manifes kernel dan boot. |
| Kontainer Topaz | `boot.img`, manifes dan checksum. Validasi header v4, batas ukuran kontainer dan memori kernel, isi Image, padding dan penutup CPIO. Kontainer tidak ditandatangani dan memerlukan DTB eksternal. |
| Probe boot Topaz | ELF ARM64 mandiri, Image maksimal 256 KiB dan dua kontainer v4. Periksa segmen ELF, BSS, relokasi, header, sumber libfdt, lisensi dan checksum. Probe tidak memuat kernel atau rootfs. Hasilnya tidak membuktikan boot Linux. |
| Uji layanan | `console.log`, manifes dan checksum. Hash Image dan rootfs, versi kernel, urutan tindakan dan sampel swap harus cocok. |
| Pratinjau grafis | `Image`, `preview.cpio`, `qt.sfs`, alat QEMU, manifes, log dan checksum. Modul tambahan hanya berlaku untuk kernel pembanding yang cocok. |

## Integrasi perangkat

Profil fisik memerlukan identifikasi SoC, SKU, panel, DTB dan overlay, termasuk peta RAM serta area yang dicadangkan. Periksa urutan clock, regulator, interconnect, PHY dan IOMMU sebelum mengaktifkan pengendali. Semua dependensi yang diperlukan untuk membuka rootfs harus tersedia sejak initramfs. Nilai ABI, simbol, konfigurasi, urutan muat dan lisensi sebelum mempertimbangkan modul eksternal.

Prioritaskan DRM/KMS, evdev, libinput, ALSA, `power_supply`, IIO dan antarmuka jaringan Linux. Tambahkan layanan khusus hanya jika antarmuka yang tersedia tidak memenuhi kebutuhan konkret. Integrasi container Android bergantung pada [isolasi proses dan Binder](ANDROID.md).

## Validasi dan rilis

[Pengujian](TESTING.md) memisahkan kompilasi, integrasi, emulasi dan pengujian fisik. Sebelum distribusi, dokumentasikan hasil pemulihan, verifikasi tanda tangan, hak redistribusi dan kebijakan versi. [Rencana rilis](RELEASE.md) menetapkan syarat aktivasi dan pemulihan.

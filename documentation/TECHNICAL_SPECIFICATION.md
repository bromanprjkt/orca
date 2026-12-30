# Spesifikasi teknis

## Target dan antarmuka

| Lapisan | Kontrak |
|---|---|
| CPU dan ABI | ARM64 little-endian. Program userspace dinamis memakai `aarch64-linux-musl` dan loader `/lib/ld-musl-aarch64.so.1`. |
| Kernel | Linux dengan akhiran `-orca`. Profil `virt` menghasilkan Image ARM64. Profil `topaz` menguji driver dan DTB. Profil [topaz-userland](USERLAND.md) memakai initramfs internal dan menonaktifkan lapisan blok. |
| Sistem dasar | Alpine ARM64. BusyBox menjalankan PID 1, OpenRC mengatur runlevel, apk mengelola paket. |
| Tampilan | Qt 6/QML memakai linuxfb di QEMU dan Wayland untuk pengujian dengan Weston. Sesi RAM Topaz memilih linuxfb dengan DRM dumb buffer pada simpledrm, fallback fbdev, evdev dan rendering CPU. Run 52742104726 mengonfirmasi backend DRM serta sentuhan dasar. Respons masih lambat dan frame pacing fisik belum diukur. |
| Aplikasi | Shell membaca basis data apk, direktori yang dipilih dan antarmuka Linux. Fitur eksperimental memerlukan opsi peluncuran khusus. |

## Struktur sumber

| Lokasi | Tanggung jawab |
|---|---|
| `build/` | Versi, hash, konfigurasi, patch dan asal dependensi. |
| `device/xiaomi/redmi-note-12-4g/` | Sumber driver, deskripsi perangkat dan referensi kernel Android. |
| `system/` | Konfigurasi init serta inventaris perangkat keras. |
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
| Userland Topaz | `orca-topaz.cpio.xz`, fragmen Kconfig, manifes dan checksum. Catat encoder serta hash CPIO setelah dekompresi ARM64 BCJ dan LZMA2 CRC32. Decoder dari sumber kernel harus menghasilkan byte yang sama. Image harus memuat tepat satu salinan arsip terpilih dan konfigurasi yang membatasi sesi ke RAM. |
| Kontainer Topaz | `boot.img`, manifes dan checksum. Validasi header v4, batas ukuran kontainer dan memori kernel, isi Image, padding dan penutup CPIO. Kontainer tidak ditandatangani dan memerlukan DTB eksternal. |
| Probe boot Topaz | ELF ARM64 mandiri, Image maksimal 256 KiB dan dua kontainer v4. Periksa segmen ELF, BSS, relokasi, header, sumber libfdt, lisensi dan checksum. Probe tidak memuat kernel atau rootfs. Hasilnya tidak membuktikan boot Linux. |
| Uji layanan | `console.log`, manifes dan checksum. Hash Image dan rootfs, versi kernel, urutan tindakan dan sampel swap harus cocok. |
| Pratinjau grafis | `Image`, `preview.cpio`, `qt.sfs`, alat QEMU, manifes, log dan checksum. Modul tambahan hanya berlaku untuk kernel pembanding yang cocok. |

## Integrasi perangkat

Profil fisik memerlukan identifikasi SoC, SKU, panel, DTB dan overlay, termasuk peta RAM serta area yang dicadangkan. Periksa urutan clock, regulator, interconnect, PHY dan IOMMU sebelum mengaktifkan pengendali. Semua dependensi yang diperlukan untuk membuka rootfs harus tersedia sejak initramfs. Nilai ABI, simbol, konfigurasi, urutan muat dan lisensi sebelum mempertimbangkan modul eksternal.

Prioritaskan DRM/KMS, evdev, libinput, ALSA, `power_supply`, IIO dan antarmuka jaringan Linux. Tambahkan layanan khusus hanya jika antarmuka yang tersedia tidak memenuhi kebutuhan konkret. Integrasi container Android bergantung pada [isolasi proses dan Binder](ANDROID.md).

## Validasi dan rilis

[Pengujian](TESTING.md) memisahkan kompilasi, integrasi, emulasi dan pengujian fisik. Sebelum distribusi, dokumentasikan hasil pemulihan, verifikasi tanda tangan, hak redistribusi dan kebijakan versi. [Rencana rilis](RELEASE.md) menetapkan syarat aktivasi dan pemulihan.

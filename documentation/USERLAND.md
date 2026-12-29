# Userland native Topaz

Cabang `userland` menyiapkan sesi Linux mandiri di Redmi Note 12 4G NFC. Sasaran boot satu sesi adalah pemuatan Image ORCA dari bootloader Xiaomi. Kernel membawa rootfs Alpine dalam RAM. Android tidak menjalankan proses atau driver untuk sesi ini. Perubahan berkas, PIN dan setelan hilang saat sesi berakhir.

**Status per 29 Desember 2026.** Perakitan `IN_PROGRESS` dengan verifikasi `INTEGRATION_TESTED`. Boot fisik `BLOCKED` dengan verifikasi `NOT_TESTED`. Arsip CPIO adalah masukan Kbuild. Belum ada image yang disetujui untuk uji perangkat. [Klien X11](USERLAND_X11.md) hanya untuk uji aplikasi di Android.

## Rantai boot

1. Bootloader perlu menerima boot sementara dan meneruskan device tree yang cocok. [Format Topaz](BOOT.md#format-boot-topaz) memakai header v4 dengan halaman 4096 byte.
2. Linux `7.3.11-orca` menggunakan halaman ARM64 4 KiB. [Konfigurasi sesi](../build/kernel/topaz-userland.config) menetapkan `rdinit=/init` dan `console=tty0`. `CONFIG_CMDLINE_FORCE` menetapkan argumen kernel. `CONFIG_INITRAMFS_FORCE` membatasi pembongkaran rootfs ke arsip internal. Lapisan blok, MMC, MTD, modul, pstore dan akses `/dev/mem` dinonaktifkan.
3. BusyBox menjalankan PID 1. [OpenRC](../system/init/inittab) menyiapkan `sysinit`, `boot` dan `default`. [Skrip sesi](../system/userland/topaz-session.sh) memeriksa rilis kernel, layanan, ID SoC, ID board dan konfigurasi penyimpanan. Hasil awal masuk ke konsol dan `/run/orca/boot.log`. Ketidakcocokan menghentikan skrip sesi. Kernel dan PID 1 sudah berjalan sebelum pemeriksaan ini.
4. Profil konsol berhenti setelah diagnostik tanpa menyediakan shell interaktif. Profil Qt memakai `/dev/fb0`, `/dev/tty1` dan satu perangkat input pada pengendali I²C SE2 di alamat `0x38` jika tersedia. Proses Qt berjalan sebagai `nobody` dengan `no-new-privs` dan rendering perangkat lunak. Data sesi berada di `/run/orca/session`.

[Referensi komunitas](https://api.github.com/repositories/1432508741/contents/README.md?ref=8a54c9a06534babd1dd412140feada41af6400f5) pada revisi `8a54c9a06534` melaporkan bahwa ABL mengabaikan ramdisk generik v4 saat boot sementara. [Pemuat referensi](https://api.github.com/repositories/1432508741/contents/shim/loader.c?ref=8a54c9a06534babd1dd412140feada41af6400f5) mencari muatan di dalam Image. Prosedur instalasi referensi memakai HFS+ pada `userdata` dan menghapus data Android. Kondisi ABL unit uji ORCA masih perlu diperiksa. ORCA memakai mekanisme [initramfs bawaan Linux](https://github.com/gregkh/linux/blob/5e357b17c0c27529e0b1b9f1cf9abac3050b4d6f/usr/Kconfig) dan [pembongkaran saat boot](https://github.com/gregkh/linux/blob/5e357b17c0c27529e0b1b9f1cf9abac3050b4d6f/init/initramfs.c#L724-L729). Profil ini tidak memerlukan penulisan `userdata` atau pergantian slot.

## Perakitan lokal

Siapkan [rootfs Alpine](BUILD.md#rootfs-alpine) tervalidasi. Jalankan [perakit](../scripts/build/topaz_userland.py) sebagai pengguna biasa dengan direktori keluaran baru. Python memerlukan dukungan `lzma`. Gunakan `--verify` untuk memeriksa keluaran yang sudah ada.

```sh
python3 -B scripts/build/topaz_userland.py out/rootfs out/topaz-userland
python3 -B scripts/build/topaz_userland.py out/rootfs out/topaz-userland --verify
```

Untuk Qt, gunakan [profil aplikasi ARM64](SHELL.md#profil-aplikasi-arm64) yang sudah diuji dengan rootfs yang sama. Sesuaikan lokasi `--shell` dengan direktori hasil build. Perakit hanya memilih dependensi shell, plugin linuxfb, evdev, SVG, font dan impor QML. Sesi ini belum menyediakan peramban, kamera, runtime Android atau layanan radio.

```sh
TMPDIR=/var/tmp python3 -B scripts/build/topaz_userland.py out/rootfs out/topaz-userland-qt --shell out/phone-next
python3 -B scripts/build/topaz_userland.py out/rootfs out/topaz-userland-qt --shell out/phone-next --verify
```

Setiap direktori berisi `orca-topaz.cpio.xz`, `topaz-userland.config`, `manifest.json` dan `SHA256SUMS`. Kbuild membaca arsip dari akar direktori keluaran `O=`. Gunakan `--kernel-config PATH` untuk memeriksa konfigurasi efektif setelah `alldefconfig`. Konfigurasi pengujian driver Topaz mengaktifkan UFS dan MMC sehingga ditolak.

## Build di GitHub Actions

Setelah sumber tersedia di GitHub, pilih [ORCA ARM64 Linux kernel](../.github/workflows/build-kernel.yml) pada cabang `userland` dengan `target=topaz` dan `image=true`. Opsi `image=false` tetap menjalankan uji kompilasi driver. Profil grafis lokal memerlukan runtime Qt yang belum dirakit pada runner.

Job `topaz-userland` menghasilkan rootfs serta initramfs konsol. Job `topaz-kernel` mengambil hasil dari run dan percobaan yang sama, memeriksa ulang masukan dan mengompilasi Image. [Pemeriksa kernel](../scripts/build/topaz_kernel.py) mencari tepat satu salinan initramfs dan mencocokkan konfigurasi tertanam. Tahap ini juga memeriksa tata letak [header v4 AOSP](https://android.googlesource.com/platform/system/tools/mkbootimg/+/808ecd09666ffe0ff5800f02af693abce56eb395/include/bootimg/bootimg.h) dengan ramdisk generik kosong. Batas 128 MiB berasal dari konfigurasi referensi. Kontainer tanpa tanda tangan hanya dipakai sementara di runner.

Artefak `topaz-console-<run>-<attempt>` dan `topaz-kernel-<run>-<attempt>` disimpan satu hari. Periksa keberhasilan kedua job. Setelah mengekstrak artefak pertama ke `out/ci` dan artefak kedua ke `out/ci/kernel` pada revisi yang sama, jalankan pemeriksaan berikut.

```sh
python3 -B scripts/build/topaz_kernel.py out/ci/rootfs out/ci/userland out/ci/kernel --verify
```

## Hasil pengujian lokal

| Profil | Ukuran XZ | SHA-256 initramfs |
|---|---:|---|
| Konsol, 22 paket Alpine | 3.662.832 byte | `1718c90f25430bea80b77a2ebaa56260b887bebd06848135482a48f389619e31` |
| Qt 6.12.1, `qt-arm64-4cedde106598` | 85.725.176 byte | `c5a0b1171763e53eece4bc0e29259e54cfef502fda6aa510c86b9c51fea440f5` |

- Kbuild dan LLVM 23.1.7 menghasilkan `usr/initramfs_data.o` ARM64 untuk setiap arsip. Section `.init.ramfs` cocok byte demi byte dengan masukan. Objek init kernel, pembongkar initramfs, GCC Khaje, pinctrl, GENI I²C, simpledrm dan EDT FT5x06 juga terkompilasi.
- Pada QEMU `virt` dengan kernel pembanding ORCA, arsip konsol eksternal mencapai OpenRC `default`. Pengujian pertama terhenti saat pembaca log memotong pesan. Uji ulang membaca pesan utuh dan mengonfirmasi penolakan device tree virtual sebelum pemberian akses grafis.
- QEMU user menjalankan loader musl untuk memeriksa dependensi klien Qt, plugin linuxfb dan evdev. Pembaca `unpack_bootimg.py` AOSP dari revisi `808ecd09666f` berhasil membaca header v4 dan memulihkan data uji yang identik.

Pengujian lokal belum mencakup link Image penuh atau boot melalui ABL. [Inventaris 28 Desember 2026](BOOT.md#batas-pengujian-fisik) mencatat status terkunci dari properti Android. Verifikasi langsung bootloader, DT aktif, peta memori, framebuffer, sentuhan, daya, suhu dan [pemulihan](RELEASE.md#prasyarat-uji-fisik) masih diperlukan. DTB probe tidak memuat peta memori fisik yang tervalidasi. Keberhasilan integrasi CPIO tidak membuktikan keamanan boot di ponsel.

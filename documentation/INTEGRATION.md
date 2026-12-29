# Hasil integrasi ARM64

Pengujian 28 Desember 2026 mencakup kompilasi silang, perakitan Alpine, boot kernel ORCA pada QEMU dan pemuatan shell. Hasil berlaku untuk input yang direkam dalam manifes setiap run. Gunakan [panduan pengujian](TESTING.md) untuk menilai revisi lain.

## Pengujian lokal 29 Desember 2026

Pada pemeriksaan awal, Kbuild menghasilkan 62 objek ARM64 untuk Topaz (`local-objects-topaz-c9ff80fa2c49-4212afa14223`) dan 59 untuk Tapas (`local-objects-tapas-c9ff80fa2c49-f70984b14bfe`). Kedua DTB uji lulus tanpa diagnostik dtc. [Topaz](TOPAZ.md#sidik-jari) menambahkan probe interupsi sidik jari yang tetap nonaktif. Yama, Binder dan binderfs terkompilasi pada kedua varian. Pemeriksaan `SHA256SUMS` lulus. Link Image, boot fisik, kamera, modem, sensor sidik jari dan GPU pada ponsel berstatus `NOT_TESTED`.

Setelah penambahan FTS, [pemeriksa objek](../scripts/validation/kernel_objects.py) menerima 63 objek Topaz (`local-objects-topaz-bdc143e323de-0329ee19e669`). DTB Topaz dan Tapas lulus pemeriksaan hash. Konfigurasi RAM menghasilkan objek AArch64 `topaz-fts`, `i2c-qcom-geni` dan `simpledrm`. Pengujian dekoder memakai data sintetis. Fungsi fisik sentuhan dan tampilan berstatus `NOT_TESTED`.

Pada revisi sebelumnya, 48 uji unit lulus. Klien `qt-arm64-4cedde106598` lulus 13 skenario Qt melalui QEMU user dan Weston 16.0.93 pada host, termasuk penguncian PIN, operasi berkas dan gestur. Qt Test mencatat 15 hasil lulus termasuk inisialisasi dan pembersihan. Status klien `EMULATOR_TESTED`. Dengan renderer Pixman, seluruh 50 interval bingkai yang diukur melebihi 16,67 ms. Kinerja 60 Hz pada perangkat fisik belum diukur.

Setelah integrasi profil grafis Topaz, 76 uji unit lulus. Klien `qt-arm64-9ffa4471df18` mencatat 6 hasil lulus pada platform offscreen dan 15 pada Wayland, termasuk inisialisasi dan pembersihan setiap sesi. Sampel Wayland melalui QEMU user menghasilkan median 64,625 ms dan persentil ke-95 308,794 ms untuk 50 interval. Semua interval melebihi 16,67 ms. Sampel ini memakai Pixman pada host.

### Userland native Topaz

[Hasil perakitan](USERLAND.md#hasil-pengujian-lokal) mencakup dua initramfs, pemeriksaan objek ARM64 dan pembacaan header boot v4. Konfigurasi efektif mematikan lapisan blok. Kernel pembanding pada `virt` mencapai OpenRC `default` lalu skrip sesi menolak device tree virtual. Status boot Topaz tetap `NOT_TESTED`.

Workflow kernel memisahkan rootfs, userland, kernel dan pengemasan. Jalur Qt lulus pengujian lokal melalui QEMU user. Pengujian lintas job di Actions masih menunggu eksekusi pada revisi baru. Tujuh perubahan rootfs yang tidak sah ditolak. Uji apk dalam salinan sementara mengembalikan inventaris 22 paket.

## GitHub Actions

### Kernel konsol Topaz, 29 Desember 2026

[Run 52423877930](https://github.com/bromanprjkt/orca/actions/runs/52423877930) pada cabang `userland`, commit `d597d5729d6884d873ee1bd59a12c32c99e8db80`, lulus pada percobaan pertama (08:17:24–08:24:15 WIB). Job `topaz-userland` merakit Alpine dan OpenRC. Job `topaz-kernel` memakai Clang dan LLD 18.1.3 untuk menghasilkan Image ARM64 `7.3.11-orca` dan memeriksa tata letak boot v4 di runner. Profil konsol tidak menyertakan Qt atau `boot.img`. Status kernel `COMPILED`. Boot fisik `NOT_TESTED`.

| Berkas | Byte | SHA-256 |
|---|---:|---|
| `topaz-console-52423877930-1.zip` | 8.313.386 | `403663cf9df34743ef2b56be815e363c2e74fa713cb1723ef1902b8ed85f654d` |
| `topaz-kernel-52423877930-1.zip` | 8.346.710 | `a96121ccd1b79430bfd7aec3823d6ca403684536d12e305c62294552eab06b4c` |
| `Image` | 17.958.920 | `74b3d1a844eafce98feabe63274ac7a7f2709b80fd3b9cec3f09357c23574fa6` |

Ukuran dan SHA-256 kedua ZIP cocok dengan [metadata GitHub](https://api.github.com/repos/bromanprjkt/orca/actions/runs/52423877930/artifacts). Setelah ekstraksi, seluruh `SHA256SUMS` dan [pemeriksaan kernel](../scripts/build/topaz_kernel.py) lulus untuk revisi, run dan percobaan yang sama. Image memuat tepat satu salinan [initramfs konsol](USERLAND.md#hasil-pengujian-lokal) pada revisi tersebut, SHA-256 `1718c90f25430bea80b77a2ebaa56260b887bebd06848135482a48f389619e31`. Konfigurasi tertanam menonaktifkan lapisan blok, MMC dan MTD.

Pengemasan luring dari Image konsol menghasilkan `boot.img` v4 sepanjang 17.969.152 byte, SHA-256 `85a375f708b65315953109e5c3eb52efb2a75f9ab811e99954cc36e40b17798c`. [Pembaca AOSP](https://android.googlesource.com/platform/system/tools/mkbootimg/+/808ecd09666ffe0ff5800f02af693abce56eb395/unpack_bootimg.py) mengekstrak kembali Image yang identik. Kontainer tersebut belum ditandatangani dan tidak memuat Qt atau driver FTS baru.

### Pengujian 28 Desember 2026

Kelima eksekusi [workflow](https://github.com/bromanprjkt/orca/actions) lulus pada percobaan pertama. Waktu menggunakan WIB.

| Run | Mulai | Selesai | Hasil |
|---|---|---|---|
| `52291793127` | 19:08:55 | 19:09:04 | Validasi workflow, tautan dan uji unit lulus. |
| `52291902715` | 19:09:36 | 19:09:53 | Rootfs identik pada dua rakitan. Tujuh mutasi ditolak dan siklus apk lulus. |
| `52291927978` | 19:09:46 | 19:11:06 | Profil `topaz` mengompilasi 50 objek dan satu DTB uji. Job boot dilewati sesuai konfigurasi. |
| `52291941712` | 19:09:51 | 19:10:07 | Clang dan LLD 18.1.3 menghasilkan dua ELF identik. Verifikasi setelah unduhan lulus. |
| `52295300961` | 19:30:13 | 19:42:56 | Profil `virt` mengompilasi 12 objek uji dan Image `7.3.11-orca`. Dua boot, reboot dan shutdown lulus. |

### Hasil build

| Berkas | Byte | SHA-256 |
|---|---:|---|
| `orca-arm64-musl` | 6.944 | `df5be9145bcd1ae7067e5517f56b46bd2060f398e834bd15a6a3867db9a7bd16` |
| `orca-aarch64.tar` | 13.957.120 | `6c7d7dd79b71d159ba15773378221fb9dcb57616af1d77a01b24f41de44881b1` |
| `Image` | 10.445.312 | `101da5b3db9257085859df6656330f91095338600161506766414024d9605415` |

QEMU user 11.1.4 menjalankan ELF hasil unduhan dengan loader musl dari rootfs. Program mencetak `ORCA ARM64 musl probe` dan keluar dengan kode 0. Manifes CI mencatat `runtime=NOT_TESTED` karena eksekusi berlangsung terpisah setelah build.

### Arsip GitHub

Ukuran dan SHA-256 ZIP cocok dengan [metadata artefak](https://api.github.com/repos/bromanprjkt/orca/actions/artifacts). Verifikasi berkas internal menggunakan manifes dan `SHA256SUMS`. Workflow rootfs menyimpan hasil pemeriksaan di log job.

| ZIP | Byte | SHA-256 |
|---|---:|---|
| `orca-arm64-musl-52291941712-1.zip` | 5.707 | `0db36c940be8144ddd87a6da7e4a6c4cb82456c964679c5fb8293c1b635b51c8` |
| `orca-kernel-topaz-52291927978-1.zip` | 46.571 | `8220b5ffb96cb60990079e3c83336bc597e309bb248b4aedc72f5059d24f2b40` |
| `orca-kernel-virt-52295300961-1.zip` | 4.945.340 | `0f5ab8dcbbc797e71ebbc223843fb9eeda7f4db28733bffe3761fadd458d6c49` |
| `orca-virt-services-52295300961-1.zip` | 5.542 | `82739aa713381d0fc213b221612af3c12197c7b562536c7616c210a34081d709` |

## Layanan di QEMU

QEMU system 11.1.4 menjalankan satu Cortex-A53 virtual dengan RAM 256 MiB. Kedua siklus memulihkan hostname dan loopback melalui OpenRC, mendeteksi framebuffer serta tablet virtio, mengirim UDP dua arah melalui hub terisolasi dan menyelesaikan transaksi Binder pada binderfs privat.

Uji cgroup membatasi memori pada 8 MiB dengan swap zRAM 16 MiB. Pemeriksaan membaca kembali 12 MiB data. Sampel swap mencapai 4.333.568 byte pada boot pertama dan 4.337.664 byte pada boot kedua. Nilai ini hanya menggambarkan beban sintetis tersebut.

## Pemeriksaan komponen

| Lingkup | Hasil |
|---|---|
| Validasi dasar | 40 uji unit lulus. actionlint memeriksa empat workflow dan ShellCheck memeriksa skrip boot serta inventaris. |
| Integritas | [Uji negatif](../tests/integration/reject_mixed_outputs.py) menolak lima kombinasi artefak yang tidak cocok. |
| Qt native | [Pengujian shell](../tests/ui/shell_test.cpp) lulus 15 kasus pada setiap mode, offscreen dan Weston headless. |
| Qt ARM64 | [Uji klien](../tests/ui/arm64_wayland.py) melalui QEMU user dan Weston lulus 12 kasus. |

Setelah pemisahan profil Redmi dan penambahan Ethernet, 43 uji unit dan 13 kasus Qt ARM64 lulus. actionlint, ShellCheck dan qmllint juga lulus pada perubahan tersebut.

## Pratinjau grafis

Pengujian grafis dilakukan terpisah dari job boot. Kedua paket memakai klien ARM64 dan rendering perangkat lunak.

| Paket | Kernel | Bukti |
|---|---|---|
| `preview-2eabcba6d4e5-101da5b3db92` | `7.3.11-orca` | Log serial memuat `ORCA Qt shell loaded`. Dua tangkapan layar memperlihatkan animasi boot dan Beranda. |
| `preview-2eabcba6d4e5-1397ab0c93d2` | `7.3.11-0-virt` | Delapan tampilan melalui GTK mencakup boot, Beranda, Pusat Kontrol, dua keadaan Notifikasi, Setelan, Tentang ponsel dan gestur kembali ke Beranda. |
| `preview-400e0d4a3e2d-101da5b3db92` | `7.3.11-orca` | Sebelas tangkapan layar dan log serial lulus. Uji memakai input tablet virtio tanpa jendela GTK. |

Uji Ethernet memakai Image ORCA dari run `52295300961` dan rakitan shell baru. Tombol **Sambungkan** mendapat alamat `10.0.2.15` dari DHCP QEMU. Tombol **Putuskan** menonaktifkan antarmuka dan melepas alamat. Pemeriksa memverifikasi log serta tiga tampilan di halaman Jaringan. Status jalur ini `EMULATOR_TESTED`.

Uji negatif pada paket ORCA menggunakan media Qt kosong. Layar konsol dan log serial menunjukkan kegagalan pemasangan SquashFS dengan kode 255. Pemeriksa boot normal menolak log itu.

## Profil Redmi Note 12 4G

Pada 28 Desember 2026, konfigurasi Kbuild dari direktori bersih lulus untuk kedua varian. Pemeriksaan lokal mencatat 58 objek ARM64 untuk Topaz dan 56 untuk Tapas. Kedua [DTB uji](TOPAZ.md#device-tree) lulus kompilasi tanpa peringatan dtc dan cocok dengan checksum yang dikunci. Status port kernel `IN_PROGRESS` dengan verifikasi `COMPILED`. Build Image lengkap pada 29 Desember hanya mencakup profil `topaz-userland`. [Inventaris Topaz](HARDWARE.md) berasal dari Android. Boot ORCA, radio, konsumsi daya dan akselerasi GPU pada ponsel berstatus `NOT_TESTED`.

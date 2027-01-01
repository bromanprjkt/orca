# Arsitektur ORCA

ORCA dikembangkan sebagai sistem operasi seluler independen berbasis Linux. Arsitektur target ditetapkan pada 1 Januari 2027 dan terdiri dari enam lapisan. ORCA memelihara integrasi kernel, sistem dasar, kontrak aplikasi, antarmuka dan rilisnya sendiri. [Rencana migrasi](PLATFORM_MIGRATION.md) memisahkan target tersebut dari komponen yang sudah berjalan.

## Enam lapisan

| Lapisan | Tanggung jawab | Batas dependensi |
|---|---|---|
| 01 ORCA Kernel | Kernel Linux yang dipelihara ORCA, driver, device tree, penjadwalan, memori dan isolasi. | API kernel Linux serta sumber upstream dan patch yang dikunci. |
| 02 ORCA Core | Layanan sistem, proses, kebijakan keamanan, daya dan akses perangkat keras. OpenRC mengatur layanan pada tahap awal. | Antarmuka Linux dan pustaka sistem. Tidak memerlukan shell grafis. |
| 03 ORCA Framework | API aplikasi, identitas, izin, siklus hidup dan akses layanan Core. | Kontrak milik ORCA dengan versi eksplisit. API awal tersedia untuk telemetri daya. |
| 04 ORCA UI System | ORCA UI Toolkit, ORCA Graphics, compositor, input, teks, tata letak dan animasi. ORCA System UI menyediakan layar kunci, Beranda, status dan navigasi. | Framework serta backend grafis dan input Linux. Implementasi C++20 tersedia dan masih memerlukan integrasi produksi. |
| 05 ORCA Runtime | Eksekusi aplikasi native dan lingkungan kompatibilitas Android Runtime + Framework. | Siklus hidup serta izin ORCA. Lingkungan Android terisolasi dari Core dan System UI. |
| 06 ORCA Applications | Aplikasi bawaan dan aplikasi pihak ketiga dengan paket serta metadata ORCA. | API publik Framework dan UI Toolkit. Aplikasi terpisah dari proses System UI. |

```text
ORCA Applications
    ORCA UI Toolkit + ORCA Framework
    ORCA Runtime
    ORCA Core
    ORCA Kernel

ORCA System UI → ORCA Graphics + compositor → DRM/KMS → panel
Linux applications → optional Wayland/XWayland compatibility
Android applications → isolated Android Runtime + Framework environment
```

Wayland dan XWayland menjadi jalur kompatibilitas opsional pada arsitektur target. Core, kontrak aplikasi native dan logika UI Toolkit dapat dibangun serta diuji host tanpa keduanya. Transport permukaan AF_UNIX dan memfd tersedia dengan API eksperimental. Format paket produksi dan ABI aplikasi stabil belum ditetapkan. Definisi enam lapisan tidak menyatakan kontrak produksi tersebut telah tersedia.

## Implementasi yang tersedia

| Bagian | Implementasi saat ini |
|---|---|
| Kernel | Linux `7.3.11-orca`, patch dan konfigurasi ORCA, referensi driver Android terkunci. |
| Sistem dasar | Profil native merakit toolchain, musl, BusyBox dan OpenRC dari sumber melalui external tree ORCA. Resolver serta rakitan APK telah dikeluarkan dari main. |
| Core dan Framework awal | [Modul daya Rust](../core/power/power_supply.rs) dan [header API](../framework/include/orca/power.h) berdiri terpisah dari Qt. System UI membaca data Core melalui worker. Layanan Core lainnya belum lengkap. |
| UI dan compositor | Toolkit C++20, System UI awal serta compositor eksperimental memakai permukaan native dan proses terpisah. Bukti fisik sebelumnya berasal dari jalur transisi yang disimpan dalam riwayat Git. |
| Graphics awal | Raster CPU menyediakan RGBA8, clipping, fill dan blit. Compositor menulis berkas RGBA atau fbdev 32-bit. GPU, DRM/vsync dan compositor produksi belum tersedia pada jalur native. |
| Runtime | Supervisor Rust memeriksa metadata dan mengelola proses melalui pidfd. Shim C menangani layout libc/Linux serta jalur sesudah fork menuju exec. UID/GID serta akses sistem berkas dan jaringan tetap milik pemanggil. Sandbox, pemasangan paket dan lingkungan Android belum tersedia. |
| Aplikasi | Kalkulator dan Terminal native memakai proses terpisah, toolkit serta transport ORCA. Terminal memakai PTY dan menolak root. Berkas, browser serta fitur Setelan lengkap belum tersedia pada jalur native. |

Daftar target tersimpan dalam [manifes platform](../build/platform/orca.json). [Roadmap](ROADMAP.md) dan [hasil integrasi](INTEGRATION.md) mencatat verifikasi yang sudah dilakukan. Paket dan lisensi upstream tetap dicatat selama maupun sesudah migrasi. Identitas sistem, nama pustaka atau tampilan saja belum memenuhi kriteria migrasi.

## Core dan API native pertama

`orca_power_read()` membaca Linux `power_supply` secara sinkron dan hanya membaca data. API C versi eksperimental 1 mengembalikan validitas setiap bidang, kondisi baterai tunggal atau ambigu, persentase, tegangan, siklus dan status pengisian. Data yang gagal dibaca tetap tidak tersedia. Fungsi ini tidak mengestimasi persentase, tidak mengubah register dan tidak mengendalikan pengisian.

Implementasi Rust mempertahankan C ABI dan memakai standard library serta antarmuka Linux/POSIX. Header tetap dapat dipakai dari C atau C++. System UI C++20 membaca telemetri melalui worker. API ini belum menjadi layanan IPC dengan kontrol izin dan belum menjadi ABI aplikasi produksi.

```sh
make -C core BUILD_DIR=/var/tmp/orca-core-build
/var/tmp/orca-core-build/orca-power
python3 -B -m unittest discover -s tests/unit -p test_orca_power.py
```

Perintah tersebut membangun pustaka statis dan alat baca telemetri pada host. Hasil host tidak membuktikan fungsi perangkat Topaz.

## Boot dan sistem dasar transisi

[Inittab](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/system/init/inittab) menjalankan BusyBox init sebagai PID 1 dan memanggil OpenRC untuk `sysinit`, `boot`, `default` serta `shutdown`. Pada Topaz, kernel memasang ext4 di UFS lalu menjalankan `/sbin/orca-init`. Pemeriksa init memverifikasi asal root sebelum meminta akses tulis. Kontrak itu dipertahankan selama bootstrap sistem dasar baru.

Profil sistem dasar berbasis sumber akan dibangun paralel untuk konsol QEMU terlebih dahulu. Profil ini perlu menyediakan musl, BusyBox, OpenRC beserta dependensinya, tata letak sistem, akun, layanan awal dan inventaris sumber ORCA. Kontrak ELF serta jalur loader harus diperiksa secara terpisah dari konvensi paket Alpine. Resep source-base dan pemeriksaan konfigurasi tersedia. Userspace C awal telah dikompilasi pada run 53154212619. Migrasi Rust/C++20 memerlukan kompilasi ARM64 dan uji boot tersendiri.

## Tampilan dan input

ORCA Graphics memiliki tanggung jawab buffer, sinkronisasi, presentasi dan integrasi compositor. Backend memanfaatkan DRM/KMS, DMA-BUF dan driver Mesa yang cocok dengan perangkat. ORCA UI Toolkit akan memiliki API widget, teks, tata letak dan input sendiri. Pemakaian pustaka grafis upstream tetap memerlukan asal, versi serta lisensi yang jelas.

Jalur Topaz transisi terdahulu memakai Mesa Freedreno untuk merender dan simpledrm untuk presentasi ke framebuffer ABL pada panel IPS pengganti. Run `53116858329` menampilkan frame FD610 melalui DMA-BUF. Interval median 99–108 ms masih gagal memenuhi sasaran 60 Hz. Pemisahan arsitektur tidak menggantikan pekerjaan bandwidth, proteksi termal, input, daya dan suspend/resume.

Adapter kompatibilitas Linux perlu memetakan jendela, fokus, clipboard, papan ketik, izin dan siklus aplikasi ke model ORCA. Integrasi XWayland memerlukan XWM pada compositor. Lingkungan Android memerlukan Binder, isolasi, pasangan image yang sah serta pemetaan layanan dan permukaan ke ORCA. Ketersediaan protokol atau paket belum membuktikan kompatibilitas aplikasi.

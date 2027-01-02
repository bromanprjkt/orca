<p align="center">
  <img src="documentation/assets/orca.svg" alt="Logo ORCA" width="144" height="112">
</p>
<h1 align="center">ORCA</h1>
<p align="center"><strong>Independent Mobile Operating System</strong></p>
<p align="center">
  <a href="documentation/ARCHITECTURE.md">Arsitektur</a> ·
  <a href="documentation/ROADMAP.md">Status</a> ·
  <a href="documentation/BUILD.md">Build</a> ·
  <a href="documentation/INTEGRATION.md">Hasil pengujian</a>
</p>

ORCA adalah proyek sistem operasi seluler independen berbasis Linux ARM64. Target perangkat utamanya Redmi Note 12 4G NFC (topaz, SM6225). Profil virt menyediakan lingkungan QEMU untuk pengujian sebelum perubahan mencapai ponsel. Profil tapas ditujukan untuk varian tanpa NFC dan masih memerlukan pengujian perangkat tersendiri.

> **Dalam pengembangan aktif.** Fondasi native mencakup sistem dasar dari sumber, API C, compositor, toolkit dan aplikasi terpisah. Build ARM64 serta boot UI di QEMU sudah lulus. Uji fisik native Topaz tertahan pada boot dan perbaikannya sedang diverifikasi. Keamanan aplikasi, kelengkapan driver serta penerimaan perangkat belum memenuhi kebutuhan penggunaan harian.

## Enam lapisan ORCA

| Lapisan | Tanggung jawab | Implementasi awal |
|---|---|---|
| **01 · Kernel** | Linux dengan konfigurasi, driver dan patch yang dipelihara ORCA. | Profil ARM64 virt, topaz dan tapas. |
| **02 · Core** | Layanan sistem, daya dan akses perangkat. | Telemetri power_supply melalui pustaka Rust, C ABI dan alat diagnostik. |
| **03 · Framework** | API aplikasi dengan kontrak serta versi yang dikelola ORCA. | Header daya, grafis, aplikasi, permukaan dan UI. ABI masih eksperimental. |
| **04 · UI System** | ORCA Graphics, compositor, UI Toolkit dan System UI. | Implementasi C++20, raster CPU, input evdev, Beranda dan Setelan awal. |
| **05 · Runtime** | Peluncuran, pemantauan dan penghentian aplikasi. | Supervisor Rust dan shim C Linux dengan batas sumber daya. Sandbox produksi belum tersedia. |
| **06 · Applications** | Aplikasi bawaan yang memakai API ORCA. | Kalkulator dan Terminal berjalan sebagai proses terpisah dengan layar penuh. |

OpenRC menjadi pengelola layanan awal. Sistem dasar memakai musl dan BusyBox upstream yang dibangun dari sumber melalui resep ORCA dan Buildroot terkunci. Wayland/XWayland direncanakan sebagai kompatibilitas aplikasi Linux. Lingkungan Android Runtime + Framework akan diisolasi dari sistem native. Kedua lingkungan kompatibilitas belum tersedia pada profil native.

## Mulai mengembangkan

Siapkan compiler Rust terkunci sesuai [lingkungan pengembangan](documentation/DEVELOPMENT_ENVIRONMENT.md#compiler-rust-privat), GCC dan G++ C++20 pada host Linux. Jalankan pengujian tanpa menghubungkan ponsel.

```sh
make -C core BUILD_DIR=/var/tmp/orca-core
make -C graphics BUILD_DIR=/var/tmp/orca-graphics
python3 -B -m unittest discover -s tests/unit
```

Periksa konfigurasi sistem sumber dari checkout bersih.

```sh
python3 -B scripts/build/native_base.py out/native-config --configure-only
```

[Workflow native](.github/workflows/native-platform.yml) memisahkan uji host, kompilasi sistem dasar ARM64, kernel dan boot QEMU. Build penuh dipicu manual atau melalui penanda commit [build-native]. Setiap tahap memeriksa manifes dan checksum inputnya. Artefak CI bersifat sementara.

Antarmuka native saat ini menyediakan layar pembuka tanpa autentikasi, Beranda, Setelan daya baca saja, Kalkulator dan Terminal non-root. Sesi grafis diaktifkan secara eksplisit pada VM laboratorium tanpa disk atau jaringan. Teks masih ASCII dan raster aplikasi memakai CPU. Backend [komposisi Adreno](documentation/NATIVE_GPU.md) eksperimental menyediakan fallback fbdev dan masih menunggu pengujian native pada Topaz. Perakit [image native Topaz](documentation/NATIVE_TOPAZ.md) tersedia untuk uji offline. Boot fisik native belum terverifikasi.

## Perangkat dan bukti

| Target | Bukti yang tersedia | Pekerjaan tersisa |
|---|---|---|
| **QEMU virt** | Uji host untuk Core, runtime, compositor dan UI native. Pipeline ARM64 menguji dua boot konsol serta input dan tampilan virtio. | Kelulusan boot native harus dibuktikan oleh hasil CI. |
| **Topaz** | Build transisi sebelumnya mengonfirmasi root UFS, OpenRC, sentuhan, tombol, baterai, pengisian dan frame Adreno FD610. | Integrasi sistem native, radio, audio, kamera, sensor serta stabilitas dan pemulihan perangkat. |
| **Tapas** | Profil kernel Khaje dan DTB uji tersendiri. | Identitas board, periferal dan boot pada unit Tapas. |

[Hasil fisik Topaz](documentation/INTEGRATION.md#uji-fisik-build-53116858329) masih berasal dari sistem transisi. Interval frame GPU median 99–108 ms belum mencapai sasaran 60 Hz. Hasil tersebut tidak memverifikasi compositor atau UI native baru.

## Cabang pengembangan

- **main** menjadi jalur platform ORCA independen. [Rencana migrasi](documentation/PLATFORM_MIGRATION.md) menjelaskan penggantian dependensi dan batas implementasi.
- **alpine** menyimpan implementasi Alpine/Qt terdahulu beserta alur build-nya.

## Dokumentasi dan kontribusi

- Pelajari [lingkungan pengembangan](documentation/DEVELOPMENT_ENVIRONMENT.md) dan [panduan kontribusi](CONTRIBUTING.md).
- Baca [persyaratan produk](documentation/PRD.md), [spesifikasi teknis](documentation/TECHNICAL_SPECIFICATION.md) dan [keputusan arsitektur](documentation/DECISIONS.md).
- Periksa [port kernel](documentation/TOPAZ.md), [matriks perangkat keras](documentation/HARDWARE.md) dan [kriteria pengujian](documentation/TESTING.md).
- Tinjau [keamanan](documentation/SECURITY.md), [kriteria rilis](documentation/RELEASE.md) serta [lisensi dan atribusi komponen](documentation/NOTICE.md).

Lisensi umum userspace ORCA dan kesiapan redistribusi belum ditetapkan. Lisensi setiap komponen upstream tetap berlaku. Logo memakai bentuk sirip dan gelombang dari halaman Tentang Telepon ORCA, dengan warna aksen tema gelap yang sama.

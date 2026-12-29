# ORCA

ORCA adalah sistem operasi seluler berbasis Linux untuk Redmi Note 12 4G, dengan profil `topaz` (NFC) dan `tapas` (tanpa NFC). Kernel ORCA menjalankan Alpine Linux ARM64 dengan musl, BusyBox dan OpenRC. Antarmuka ponsel menggunakan Qt Quick.

**Pratinjau tersedia di QEMU ARM64.** Kernel `7.3.11-orca` berhasil menjalankan dua siklus boot dan memuat Beranda. Port Topaz dan Tapas masih dalam pengembangan. Belum tersedia image untuk dipasang di ponsel.

## Menjalankan ORCA

Cabang `userland` menyiapkan [sesi native Topaz](documentation/USERLAND.md) melalui bootloader. Kernel ORCA membawa Alpine dan OpenRC di RAM. Profil grafis menambahkan Qt Quick melalui `linuxfb`. Perakitan lokal sudah diuji. Boot di ponsel masih menunggu [validasi perangkat](documentation/RELEASE.md#prasyarat-uji-fisik).

Untuk uji aplikasi selama Android berjalan, tersedia [klien X11 opsional](documentation/USERLAND_X11.md).

Untuk checkout baru, ikuti [panduan perakitan QEMU](documentation/QEMU.md#merakit-pratinjau). Git hanya menyimpan sumber, konfigurasi dan pengujian. Setelah paket pratinjau tersedia, jalankan dari direktori proyek sebagai pengguna biasa.

```sh
./orca-qemu --bundle out/qemu-orca --check
./orca-qemu --bundle out/qemu-orca
```

Buka **Setelan → Tentang ponsel** untuk melihat versi kernel dan log boot. Seret dari sudut kiri atas untuk membuka Notifikasi atau dari kanan atas untuk membuka Pusat Kontrol. Untuk mencoba Ethernet virtual, tambahkan `--network` lalu pilih **Jaringan → Sambungkan**. Jaringan uji memakai DHCP dan terisolasi dari internet. Sesi berjalan di RAM dan perubahan hilang saat QEMU ditutup.

Perintah `./orca-qemu` tanpa argumen membuka `out/qemu-local`. Paket pembanding ini memakai kernel Alpine `7.3.11-0-virt`. [Panduan shell](documentation/SHELL.md) menjelaskan gestur, pengaturan dan batas tiap aplikasi.

## Dukungan perangkat

| Target | Hasil pengujian | Batas |
|---|---|---|
| QEMU `virt` | Boot, OpenRC, reboot, shutdown, input virtual, UDP, Binder dan zRAM lulus. Shell berjalan dengan rendering perangkat lunak. | Performa GPU dan konsumsi daya pada ponsel belum diukur. |
| Topaz | Profil Khaje dengan driver kandidat NFC ST21. Inventaris Android mengonfirmasi Khaje ID 518 dan ST21. | DTB uji. Boot fisik menunggu validasi device tree, memori, daya dan pemulihan. |
| Tapas | Profil Khaje dengan ID board tersendiri dan NFC dinonaktifkan. | DTB uji. Identitas dan periferal belum diperiksa pada unit Tapas. |

[Status pengembangan](documentation/ROADMAP.md) mencatat hasil setiap komponen. Lihat [port Topaz dan Tapas](documentation/TOPAZ.md) untuk detail driver dan [matriks perangkat keras](documentation/HARDWARE.md) untuk bukti yang masih diperlukan.

## Pengembangan

```sh
python3 -B -m unittest discover -s tests/unit
```

- [Kontribusi](CONTRIBUTING.md) dan [lingkungan pengembangan](documentation/DEVELOPMENT_ENVIRONMENT.md)
- [Arsitektur](documentation/ARCHITECTURE.md), [persyaratan produk](documentation/PRD.md) dan [spesifikasi teknis](documentation/TECHNICAL_SPECIFICATION.md)
- [Build](documentation/BUILD.md), [hasil integrasi](documentation/INTEGRATION.md) dan [panduan pengujian](documentation/TESTING.md)
- [Keamanan](documentation/SECURITY.md), [kriteria rilis](documentation/RELEASE.md) dan [lisensi komponen](documentation/NOTICE.md)

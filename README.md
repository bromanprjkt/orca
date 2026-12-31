# ORCA

ORCA adalah sistem operasi seluler berbasis Linux untuk Redmi Note 12 4G, dengan profil `topaz` (NFC) dan `tapas` (tanpa NFC). Kernel ORCA menjalankan Alpine Linux ARM64 dengan musl, BusyBox dan OpenRC. Antarmuka ponsel menggunakan Qt Quick.

**Status pada 31 Desember 2026.** Versi terdahulu mencapai Beranda dan menerima sentuhan dasar pada Topaz. [Uji boot UFS terakhir](documentation/INTEGRATION.md#uji-perbaikan-pembatas-smmu) masih berhenti pada kernel panic sebelum OpenRC karena perangkat root belum ditemukan. Pembatas SMMU sudah diperbaiki, tetapi penyebab kegagalan probe berikutnya belum terisolasi. Diagnosis penyimpanan kini menyimpan kesalahan awal dan membatasi pengulangan pesan USB. Pratinjau QEMU ARM64 tersedia untuk pengujian antarmuka.

## Menjalankan ORCA

[Topaz userdebug](documentation/USERDEBUG.md) memakai Linux `7.3.11-orca` dan rootfs ext4 pada partisi `userdata` di UFS internal. Build konsol dan Qt menghasilkan `boot.img` serta `userdata.ext4` yang harus berasal dari satu percobaan CI.

**Risiko data.** Kedua slot Android berbagi `userdata`. Menulis image sistem ke partisi tersebut menggantikan data Android. Artefak ini masih untuk pemeriksaan pengembangan.

Untuk checkout baru, ikuti [panduan perakitan QEMU](documentation/QEMU.md#merakit-pratinjau). Git hanya menyimpan sumber, konfigurasi dan pengujian. Setelah paket pratinjau tersedia, jalankan dari direktori proyek sebagai pengguna biasa.

```sh
./orca-qemu --bundle out/qemu-orca --check
./orca-qemu --bundle out/qemu-orca
```

Setelah log boot, usap layar kunci ke atas. Masukkan PIN jika sudah diatur. Buka **Setelan → Tentang ponsel** untuk melihat versi kernel dan log. Tarik dari sudut kiri atas untuk membuka Notifikasi atau dari kanan atas untuk membuka Pusat Kontrol. Untuk mencoba Ethernet virtual, tambahkan `--network` lalu pilih **Jaringan → Sambungkan**. Jaringan uji memakai DHCP dan terisolasi dari internet. Sesi berjalan di RAM dan perubahan hilang saat QEMU ditutup.

Perintah `./orca-qemu` tanpa argumen membuka `out/qemu-local`. Paket pembanding ini memakai kernel Alpine `7.3.11-0-virt`. [Panduan shell](documentation/SHELL.md) menjelaskan gestur, pengaturan dan batas tiap aplikasi.

## Dukungan perangkat

| Target | Hasil pengujian | Batas |
|---|---|---|
| QEMU `virt` | Boot, OpenRC, reboot, shutdown, input virtual, UDP, Binder dan zRAM lulus. Shell berjalan dengan rendering perangkat lunak. | Performa GPU dan konsumsi daya pada ponsel belum diukur. |
| Topaz | [Uji fisik sebelumnya](documentation/INTEGRATION.md#diagnostik-usb-fisik-topaz) mencapai Beranda, menerima sentuhan dasar dan membaca lima laporan [USB ORCA](documentation/TESTING.md#log-usb-topaz). | Boot `userdebug`, tombol dan akselerasi GPU belum terverifikasi. Koneksi USB dan interval frame belum stabil. |
| Tapas | Profil Khaje dengan ID board tersendiri dan NFC dinonaktifkan. | DTB uji. Identitas dan periferal belum diperiksa pada unit Tapas. |

[Profil grafis Topaz](documentation/USERDEBUG.md#layanan-profil-grafis) memuat jalur Adreno, pengaturan jaringan, pemantauan daya, zona waktu, PIN dan klien sidik jari. [Verifikasi lokal](documentation/INTEGRATION.md#profil-grafis-dan-layanan-topaz) menguji perangkat lunak. Boot UFS, firmware dan fungsi periferal masih memerlukan validasi di Topaz.

[Status pengembangan](documentation/ROADMAP.md) mencatat hasil setiap komponen. Lihat [port Topaz dan Tapas](documentation/TOPAZ.md) untuk detail driver dan [matriks perangkat keras](documentation/HARDWARE.md) untuk bukti yang masih diperlukan.

## Pengembangan

```sh
python3 -B -m unittest discover -s tests/unit
```

- [Kontribusi](CONTRIBUTING.md) dan [lingkungan pengembangan](documentation/DEVELOPMENT_ENVIRONMENT.md)
- [Arsitektur](documentation/ARCHITECTURE.md), [persyaratan produk](documentation/PRD.md) dan [spesifikasi teknis](documentation/TECHNICAL_SPECIFICATION.md)
- [Build](documentation/BUILD.md), [hasil integrasi](documentation/INTEGRATION.md) dan [panduan pengujian](documentation/TESTING.md)
- [Keamanan](documentation/SECURITY.md), [kriteria rilis](documentation/RELEASE.md) dan [lisensi komponen](documentation/NOTICE.md)

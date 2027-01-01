# ORCA

ORCA dikembangkan sebagai sistem operasi seluler independen berbasis Linux untuk Redmi Note 12 4G, dengan profil `topaz` (NFC) dan `tapas` (tanpa NFC). Target platform terdiri dari ORCA Kernel, Core, Framework, UI System, Runtime dan Applications. OpenRC dipertahankan pada tahap awal. Wayland/XWayland serta lingkungan Android menjadi kompatibilitas opsional.

**Status pada 1 Januari 2027.** `main` mengembangkan platform independen, sedangkan `alpine` mempertahankan jalur Alpine. [Transisi](documentation/PLATFORM_MIGRATION.md) masih berlangsung. Core daya, runtime proses, raster, compositor, toolkit C, System UI awal dan Kalkulator terpisah lulus pengujian host. Build grafis yang sudah diuji fisik masih memakai paket Alpine dan Qt. Profil native belum memenuhi keamanan, fitur atau penerimaan perangkat untuk penggunaan harian.

[Uji fisik Topaz](documentation/INTEGRATION.md#uji-fisik-build-53116858329) mengonfirmasi root UFS, OpenRC, sentuhan, tombol, baterai, status pengisian serta frame Adreno FD610 melalui DMA-BUF/simpledrm. Interval median 99–108 ms masih gagal memenuhi sasaran 60 Hz. Wi-Fi, Bluetooth, modem dan audio belum aktif. Firefox masih memerlukan perbaikan serta pengujian perangkat.

## Fondasi native pada main

[Workflow platform native](.github/workflows/native-platform.yml) memisahkan uji host, kompilasi userspace sumber, kompilasi kernel, dua boot konsol dan uji tampilan/input native QEMU. Build penuh memakai penanda commit `[build-native]` atau dispatch manual. Profil awal memakai Buildroot terkunci sebagai alat bootstrap, musl, BusyBox dan OpenRC. Paket target Alpine serta Qt tidak disertakan.

Pengembangan lokal memakai uji ringan dan konfigurasi sumber.

```sh
make -C core
make -C graphics
python3 -B scripts/build/native_base.py out/native-config --configure-only
```

Antarmuka native awal memiliki layar pembuka tanpa autentikasi, Beranda, Setelan daya baca saja dan Kalkulator dalam proses terpisah. Raster CPU, teks ASCII dan kebijakan sesama UID membatasi percobaan ini. Jalur grafis hanya diaktifkan dengan opsi eksplisit pada VM laboratorium. Initramfs dipakai untuk uji `virt` sementara. Kontainer boot Topaz, root produksi UFS, keamanan aplikasi dan grafis GPU native masih memerlukan integrasi.

## Menjalankan build transisi

[Topaz userdebug](documentation/USERDEBUG.md) memakai Linux `7.3.11-orca` dan rootfs ext4 pada partisi `userdata` di UFS internal. Untuk instalasi baru, build konsol dan Qt menghasilkan pasangan `boot.img` serta `userdata.ext4` dari satu percobaan CI. Pembaruan kernel dengan rootfs lama memerlukan pemeriksaan kecocokan isi dan kontrak seperti pada [uji terakhir](documentation/INTEGRATION.md#benturan-konsumen-sde-saat-registrasi-smmu).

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
| Topaz | Root UFS, OpenRC, sentuhan, tombol, baterai, pengisian serta presentasi GPU terkonfirmasi pada build transisi. | Radio dan audio belum aktif. Interval frame gagal mencapai 60 Hz. Persistensi setelah reboot dan stabilitas USB jangka panjang belum diuji. |
| Tapas | Profil Khaje dengan ID board tersendiri dan NFC dinonaktifkan. | DTB uji. Identitas dan periferal belum diperiksa pada unit Tapas. |

[Profil grafis Topaz](documentation/USERDEBUG.md#layanan-profil-grafis) memuat jalur Adreno, pengaturan jaringan, pemantauan daya, zona waktu, PIN dan klien sidik jari. [Verifikasi lokal](documentation/INTEGRATION.md#profil-grafis-dan-layanan-topaz) menguji perangkat lunak. Firmware, fungsi periferal, penguncian dan persistensi masih memerlukan validasi di Topaz.

[Status pengembangan](documentation/ROADMAP.md) mencatat hasil setiap komponen. Lihat [port Topaz dan Tapas](documentation/TOPAZ.md) untuk detail driver dan [matriks perangkat keras](documentation/HARDWARE.md) untuk bukti yang masih diperlukan.

## Pengembangan

```sh
python3 -B -m unittest discover -s tests/unit
```

- [Kontribusi](CONTRIBUTING.md) dan [lingkungan pengembangan](documentation/DEVELOPMENT_ENVIRONMENT.md)
- [Arsitektur](documentation/ARCHITECTURE.md), [persyaratan produk](documentation/PRD.md) dan [spesifikasi teknis](documentation/TECHNICAL_SPECIFICATION.md)
- [Build](documentation/BUILD.md), [hasil integrasi](documentation/INTEGRATION.md) dan [panduan pengujian](documentation/TESTING.md)
- [Keamanan](documentation/SECURITY.md), [kriteria rilis](documentation/RELEASE.md) dan [lisensi komponen](documentation/NOTICE.md)

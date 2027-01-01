# Kelayakan ORCA pada Redmi Note 12 4G NFC

> Bagian yang menyebut shell Qt, APK atau perintah rakitan lama merupakan catatan sistem transisi. Implementasi itu sudah dikeluarkan dari main. Gunakan [build sumber](BUILD.md), [QEMU native](QEMU.md) dan [rencana migrasi](PLATFORM_MIGRATION.md) untuk alur aktif. Hasil terdahulu tetap berlaku pada revisi yang dicatat.

Kajian awal 27 Desember 2026 menilai kelayakan sistem Linux mandiri pada Topaz. Pengujian 28 Desember mengonfirmasi bahwa toolchain ARM64, rootfs Alpine dan shell Qt dapat diuji di QEMU. Boot fisik masih memerlukan bukti konfigurasi board, pengelolaan daya dan jalur pemulihan.

## Temuan

| Bidang | Bukti | Dampak pada rancangan |
|---|---|---|
| Perangkat | [Spesifikasi Xiaomi](https://www.mi.com/id/product/redmi-note-12/specs/) dan [inventaris Android](HARDWARE.md) mengarah ke Snapdragon 685, SM6225, Khaje ID 518. Varian NFC memiliki ST21. | Gunakan identitas boot dan ikatan pengendali untuk membedakan varian. |
| Kernel | [Referensi Android 5.15](BOOT.md) mencakup driver dan konfigurasi board. Referensi komunitas masih bergantung pada modul dan DT prebuilt. | Bandingkan konfigurasi dan port komponen berlisensi sesuai kebutuhan. Uji objek sebelum menyusun image perangkat. |
| Userspace | [Minirootfs 3.25.1](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/documentation/ALPINE_PACKAGES.md) memiliki BusyBox dan musl ARM64, tetapi tidak memuat OpenRC. | Rakit 22 paket dengan runlevel eksplisit, uji integritas arsip dan jalankan dua siklus boot. |
| Grafis | Qt dan Wayland tersedia untuk ARM64. [Backend Mesa](ARCHITECTURE.md) yang ditinjau memerlukan kecocokan dengan antarmuka render kernel. | Uji shell lewat rendering perangkat lunak sambil memeriksa DRM/KMS dan input pada perangkat. |
| Android | [Waydroid](ANDROID.md) tersedia sebagai paket. Konfigurasi dasar GKI yang ditinjau menonaktifkan namespace PID. | Tunda runtime sampai isolasi dan dukungan kernel dapat diuji. |
| Infrastruktur | [Workflow ARM64](BUILD.md) menjalankan kompilasi dan pengujian pada runner x86_64 standar. | Batasi keluaran per job. Gunakan validasi ringan untuk perubahan dokumentasi. |

## Batas pengujian

[Hasil integrasi](INTEGRATION.md) mendukung pengembangan lebih lanjut di lingkungan virtual. Hasil tersebut belum menjawab apakah bootloader memilih DTB yang sesuai, Linux dapat mengakses penyimpanan, atau pengendali daya dapat menjaga suhu dan pengisian pada Topaz.

Prioritas pengujian perangkat adalah memeriksa identitas DT aktif dan area memori cadangan, mengonfirmasi sumber clock dan regulator, lalu menilai media rootfs, konsol awal dan [pemulihan](RELEASE.md). [Keputusan teknis](DECISIONS.md) mencatat pilihan yang sudah berlaku. [Rencana pengembangan](ROADMAP.md) mencantumkan persyaratan yang masih terbuka.

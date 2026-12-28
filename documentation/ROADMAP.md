# Status pengembangan

Pembaruan 28 Desember 2026. ORCA dapat menjalankan kernel dan antarmuka ARM64 di QEMU. Target berikutnya adalah memvalidasi prasyarat boot Topaz. Status dalam tabel mengikuti [kriteria pengujian](TESTING.md#status) dan berlaku hanya untuk lingkup tiap baris.

| Fase | Komponen | Implementasi | Verifikasi | Bukti dan batas |
|---|---|---|---|---|
| 0 | [Kelayakan](FEASIBILITY_REPORT.md) dan identitas | `IMPLEMENTED` | `PHYSICAL_DEVICE_TESTED` | Inventaris Android mengonfirmasi Topaz, Khaje 518 dan sembilan ikatan I²C. |
| 1 | [Build ARM64](BUILD.md) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Dua ELF identik, verifikasi unduhan dan eksekusi QEMU user lulus. |
| 2 | [Rootfs](BUILD.md#rootfs-alpine) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Dua rakitan 22 paket identik. Uji arsip dan siklus apk lulus. |
| 3 | [Kernel dan boot virt](INTEGRATION.md) | `IMPLEMENTED` | `EMULATOR_TESTED` | Image `7.3.11-orca` mencapai OpenRC dua kali, reboot dan shutdown. |
| 3 | [Port kernel Topaz](TOPAZ.md) | `IN_PROGRESS` | `COMPILED` | Kompilasi 50 objek ARM64 dan satu DTB uji lulus. |
| 3 | [Boot fisik](BOOT.md) | `BLOCKED` | `NOT_TESTED` | Memerlukan DT aktif, peta RAM, regulator, media rootfs, konsol serta pemulihan. |
| 4 | [Inventaris Linux](HARDWARE.md#inventaris-linux) | `IMPLEMENTED` | `EMULATOR_TESTED` | Enumerasi pada mesin `virt`. Fungsi periferal Topaz belum diuji di ORCA. |
| 4 | Jaringan dan memori virtual | `IMPLEMENTED` | `EMULATOR_TESTED` | UDP dua arah, pembatasan cgroup dan swap zRAM lulus di [QEMU](QEMU.md). |
| 5 | [Shell Qt Quick](SHELL.md) | `IN_PROGRESS` | `EMULATOR_TESTED` | Beranda berjalan di kernel ORCA. Uji gestur lengkap menggunakan kernel pembanding Alpine. |
| 6 | [Binder](ANDROID.md) | `IMPLEMENTED` | `EMULATOR_TESTED` | Transaksi IPC pada binderfs privat di profil `virt`. |
| 6 | Runtime Android | `BLOCKED` | `NOT_TESTED` | Belum ada sesi Waydroid atau pengujian APK. |
| 7 | [Aplikasi native](SHELL.md) | `IN_PROGRESS` | `INTEGRATION_TESTED` | Setelan, Berkas dan Paket berjalan dalam satu proses. Terminal opsional pada host. Transaksi paket memakai salinan sementara. |
| 8 | [Validasi tanda tangan](SECURITY.md) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Satu rootfs laboratorium dan kunci uji sementara. |
| 8 | [Pemulihan dan rilis](RELEASE.md) | `BLOCKED` | `NOT_TESTED` | Jalur pemulihan perangkat dan pengelolaan kunci produksi masih terbuka. |

## Prioritas berikutnya

1. Ulangi rangkaian interaksi delapan tampilan dan uji kegagalan boot dengan Image ORCA. Bandingkan hasil dengan [paket pembanding](QEMU.md#memilih-kernel).
2. Cocokkan board, panel dan overlay dengan sumber yang dapat diverifikasi. Lengkapi dependensi daya, clock, interconnect, IOMMU, proteksi suhu dan akses media awal. Pertahankan batas kompilasi sampai [prasyarat fisik](RELEASE.md#prasyarat-uji-fisik) terpenuhi.
3. Nilai setiap subsistem dalam [matriks perangkat](HARDWARE.md). Prioritaskan tampilan, sentuhan, pengisian, suhu dan shutdown. Ukur renderer, latensi dan daya sebelum menetapkan compositor.
4. Lengkapi layar kunci, notifikasi lintas proses, izin aplikasi dan pengelolaan paket permanen. Evaluasi Android setelah sistem native dan isolasi container teruji.
5. Uji pemulihan, verifikasi versi dan penandatanganan produksi sebelum membuka distribusi atau pembaruan OTA.

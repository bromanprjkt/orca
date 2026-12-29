# Status pengembangan

Pembaruan 29 Desember 2026. ORCA dapat menjalankan kernel dan antarmuka ARM64 di QEMU. GitHub Actions berhasil merakit kernel Topaz dengan sesi konsol dan sesi Qt pada build terpisah. [Build diagnosis konsol terbaru](INTEGRATION.md#kernel-diagnosis-topaz-29-desember-2026) juga lulus pemeriksaan paket boot setelah transfer. Status dalam tabel mengikuti [kriteria pengujian](TESTING.md#status) dan berlaku hanya untuk lingkup tiap baris.

| Fase | Komponen | Implementasi | Verifikasi | Bukti dan batas |
|---|---|---|---|---|
| 0 | [Kelayakan](FEASIBILITY_REPORT.md) dan identitas | `IMPLEMENTED` | `PHYSICAL_DEVICE_TESTED` | Inventaris Android mengonfirmasi Topaz, Khaje 518 dan sembilan ikatan I²C. |
| 1 | [Build ARM64](BUILD.md) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Dua ELF identik, verifikasi unduhan dan eksekusi QEMU user lulus. |
| 2 | [Rootfs](BUILD.md#rootfs-alpine) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Dua rakitan 22 paket identik. Uji arsip dan siklus apk lulus. |
| 3 | [Kernel dan boot virt](INTEGRATION.md) | `IMPLEMENTED` | `EMULATOR_TESTED` | Image `7.3.11-orca` mencapai OpenRC dua kali, reboot dan shutdown. |
| 3 | [Port kernel Topaz dan Tapas](TOPAZ.md) | `IN_PROGRESS` | `COMPILED` | Dua profil Khaje dengan DTB uji terpisah. Lihat status verifikasi per varian. |
| 3 | [Userland native Topaz](USERLAND.md) | `IN_PROGRESS` | `INTEGRATION_TESTED` | [Profil Qt](INTEGRATION.md#kernel-topaz-dengan-qt-29-desember-2026) lulus uji offscreen dan pemeriksaan `boot.img` v4. Percobaan fisik Qt dan konsol menghasilkan bootloop. Kernel dan userland ORCA belum terbukti berjalan di Topaz. |
| 3 | [Boot fisik](BOOT.md) | `BLOCKED` | `PHYSICAL_DEVICE_TESTED` | Percobaan [Qt](INTEGRATION.md#uji-boot-ram-topaz-29-desember-2026) dan [konsol](INTEGRATION.md#uji-boot-ram-konsol-topaz-29-desember-2026) gagal dengan bootloop. Android pulih ke slot `b` setelah masing-masing uji. Belum ada log tahap awal untuk menentukan penyebab kegagalan. |
| 3 | [Diagnostik framebuffer ABL](BOOT.md#diagnostik-boot-topaz) | `IMPLEMENTED` | `COMPILED` | Parser DT lulus uji libfdt dan sanitizer. [Run 52511802437](INTEGRATION.md#kernel-diagnosis-topaz-29-desember-2026) menyelesaikan link Image dengan adaptor dan earlycon. Uji fisik gagal tanpa log kernel terlihat. Tampilan log dan handoff simpledrm pada ponsel belum terbukti. |
| 3 | [Dual boot Android dan ORCA](BOOT.md#kelayakan-dual-boot) | `BLOCKED` | `NOT_TESTED` | Belum ada jalur yang terverifikasi untuk mempertahankan instalasi Android dan menambahkan menu boot. |
| 3 | [Probe sebelum kernel](BOOT.md#probe-sebelum-kernel) | `IMPLEMENTED` | `COMPILED` | Image ARM64 mandiri dan dua kontainer 32 KiB dengan satu perbedaan field header. Uji native, dua kompilasi bersih dan pembaca AOSP lulus. Belum ada bukti fisik untuk probe. |
| 4 | [Inventaris Linux](HARDWARE.md#inventaris-linux) | `IMPLEMENTED` | `EMULATOR_TESTED` | Enumerasi pada mesin `virt`. Fungsi periferal kedua ponsel belum diuji di ORCA. |
| 4 | Jaringan dan memori virtual | `IMPLEMENTED` | `EMULATOR_TESTED` | UDP dua arah, DHCP dari shell, pembatasan cgroup dan swap zRAM lulus di [QEMU](QEMU.md). |
| 5 | [Shell Qt Quick](SHELL.md) | `IN_PROGRESS` | `EMULATOR_TESTED` | Navigasi, gestur dan siklus Ethernet lulus pada kernel ORCA. |
| 5 | [Klien X11 opsional](USERLAND_X11.md) | `IN_PROGRESS` | `EMULATOR_TESTED` | Klien ARM64 dan plugin XCB diuji melalui QEMU user dan Xvnc. Sesi UserLAnd pada Topaz berstatus `NOT_TESTED`. |
| 6 | [Binder](ANDROID.md) | `IMPLEMENTED` | `EMULATOR_TESTED` | Transaksi IPC pada binderfs privat di profil `virt`. |
| 6 | Runtime Android | `BLOCKED` | `NOT_TESTED` | Belum ada sesi Waydroid atau pengujian APK. |
| 7 | [Aplikasi native](SHELL.md) | `IN_PROGRESS` | `INTEGRATION_TESTED` | Berkas, Setelan dan PIN berada di shell. Kamera membutuhkan Qt Multimedia. Firefox memerlukan sesi Wayland. Pengelola paket hanya untuk pengembangan. |
| 8 | [Validasi tanda tangan](SECURITY.md) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Satu rootfs laboratorium dan kunci uji sementara. |
| 8 | [Pemulihan dan rilis](RELEASE.md) | `BLOCKED` | `NOT_TESTED` | Jalur pemulihan perangkat dan pengelolaan kunci produksi masih terbuka. |

## Prioritas berikutnya

1. Cocokkan board, panel dan overlay dengan sumber yang dapat diverifikasi. Lengkapi dependensi daya, clock, interconnect, IOMMU, proteksi suhu dan akses media awal. Pertahankan batas kompilasi sampai [prasyarat fisik](RELEASE.md#prasyarat-uji-fisik) terpenuhi.
2. Nilai setiap subsistem dalam [matriks perangkat](HARDWARE.md). Prioritaskan tampilan, sentuhan, pengisian, suhu dan shutdown. Ukur renderer, latensi dan daya sebelum menetapkan compositor.
3. Lengkapi kontrol Wi-Fi dan Bluetooth setelah driver serta transport kedua radio terverifikasi di perangkat.
4. Lengkapi penguncian seluruh sesi, notifikasi lintas proses, izin aplikasi dan pengelolaan paket permanen. Evaluasi Android setelah sistem native dan isolasi container teruji.
5. Uji pemulihan, verifikasi versi dan penandatanganan produksi sebelum membuka distribusi atau pembaruan OTA.

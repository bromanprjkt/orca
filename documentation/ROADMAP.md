# Status pengembangan

Pembaruan 30 Desember 2026. Uji fisik run 52742104726 mengonfirmasi Beranda, sentuhan dasar, DRM dumb buffer dan delapan CPU online. Respons antarmuka masih lambat. Binding USB dan tombol ditolak, sehingga UDC serta evdev tombol belum tersedia. ORCA juga menjalankan kernel dan antarmuka ARM64 di QEMU. GitHub Actions berhasil merakit kernel Topaz dengan sesi konsol dan sesi Qt pada build terpisah. [Hasil integrasi](INTEGRATION.md#uji-fisik-build-52742104726) memisahkan bukti setiap revisi. Status dalam tabel mengikuti [kriteria pengujian](TESTING.md#status) dan berlaku hanya untuk lingkup tiap baris.

| Fase | Komponen | Implementasi | Verifikasi | Bukti dan batas |
|---|---|---|---|---|
| 0 | [Kelayakan](FEASIBILITY_REPORT.md) dan identitas | `IMPLEMENTED` | `PHYSICAL_DEVICE_TESTED` | Inventaris Android mengonfirmasi Topaz, Khaje 518 dan sembilan ikatan I²C. |
| 1 | [Build ARM64](BUILD.md) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Dua ELF identik, verifikasi unduhan dan eksekusi QEMU user lulus. |
| 2 | [Rootfs](BUILD.md#rootfs-alpine) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Dua rakitan 22 paket identik. Uji arsip dan siklus apk lulus. |
| 3 | [Kernel dan boot virt](INTEGRATION.md) | `IMPLEMENTED` | `EMULATOR_TESTED` | Image `7.3.11-orca` mencapai OpenRC dua kali, reboot dan shutdown. |
| 3 | [Port kernel Topaz dan Tapas](TOPAZ.md) | `IN_PROGRESS` | `COMPILED` | Dua profil Khaje dengan DTB uji terpisah. Lihat status verifikasi per varian. |
| 3 | [Userland native Topaz](USERLAND.md) | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | [Run 52667701699](INTEGRATION.md#build-gpio-dan-konsol-usb) mencapai Beranda dengan sentuhan dasar berfungsi. Respons lambat, multitouch dan periferal lain belum terverifikasi. |
| 3 | [Boot fisik](BOOT.md) | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | Beranda tercapai setelah userdata dihapus dan image ditulis ke slot aktif `a`. Dua salinan boot kini berisi ORCA. Belum ada cadangan Android atau log kernel fisik. |
| 3 | [Diagnostik framebuffer ABL](BOOT.md#diagnostik-boot-topaz) | `IMPLEMENTED` | `PHYSICAL_DEVICE_TESTED` | Beranda tampil melalui handoff ABL dan simpledrm pada uji manual. Log awal pada layar belum direkam. |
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

## Respons antarmuka dan GPU

Evaluasi 30 Desember 2026 pada build `52703330822` mengonfirmasi boot dan sentuhan, dengan kelancaran yang masih gagal. Unit memakai panel IPS pengganti. [Catatan evaluasi](INTEGRATION.md#evaluasi-respons-dan-port-gpu-30-desember-2026) mempertahankan hasil tersebut sebagai regresi performa yang belum terisolasi.

| Komponen | Implementasi | Verifikasi | Batas |
|---|---|---|---|
| GPUCC, DRM MSM dan RPM Khaje | `IN_PROGRESS` | `COMPILED` | Chip ID A610v2, speedbin, domain CX/MX dan DT kompilasi ditambahkan. Handoff, vote rail lengkap, interconnect, firmware dan eksekusi GPU belum teruji. |
| Akselerasi Qt pada GPU Topaz | `IN_PROGRESS` | `NOT_TESTED` | Profil RAM masih memakai CPU. DRM MSM belum diaktifkan. |
| Pemilihan inti dan pengukuran frame | `IN_PROGRESS` | `INTEGRATION_TESTED` | Statistik dan fixture kapasitas diuji lokal. Perbaikan respons fisik belum diukur. |
| Tombol PM6125 dan penguncian layar | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | Binding ditolak pada run 52742104726 dan tombol tidak berfungsi. Alur penguncian Qt diuji terpisah. Backlight dan suspend belum terverifikasi. |
| PHY USB Femto v2 dan protokol ORCA | `IN_PROGRESS` | `INTEGRATION_TESTED` | Daemon dan klien lulus uji terminal virtual. Enumerasi fisik belum berhasil. |
| Presentasi DRM dumb buffer | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | Backend aktif pada run 52742104726. Kelancaran masih gagal. Rasterisasi tetap CPU, scanout fisik belum diukur. |

## Prioritas berikutnya

1. Cocokkan board, panel dan overlay dengan sumber yang dapat diverifikasi. Lengkapi dependensi daya, clock, interconnect, IOMMU, proteksi suhu dan akses media awal. Pertahankan batas kompilasi sampai [prasyarat fisik](RELEASE.md#prasyarat-uji-fisik) terpenuhi.
2. Nilai setiap subsistem dalam [matriks perangkat](HARDWARE.md). Prioritaskan tampilan, sentuhan, pengisian, suhu dan shutdown. Ukur renderer, latensi dan daya sebelum menetapkan compositor.
3. Lengkapi kontrol Wi-Fi dan Bluetooth setelah driver serta transport kedua radio terverifikasi di perangkat.
4. Lengkapi penguncian seluruh sesi, notifikasi lintas proses, izin aplikasi dan pengelolaan paket permanen. Evaluasi Android setelah sistem native dan isolasi container teruji.
5. Uji pemulihan, verifikasi versi dan penandatanganan produksi sebelum membuka distribusi atau pembaruan OTA.

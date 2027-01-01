# Status pengembangan

Pembaruan 1 Januari 2027. [Laporan fisik terbaru](INTEGRATION.md#uji-fisik-build-53108406709) pada run `53108406709` menunjukkan OpenRC, root ext4 baca-tulis dan sesi Qt. Driver Adreno terikat dan Mesa membuat konteks OpenGL FD610. Presentasi DMA-BUF gagal, sehingga sesi kembali ke CPU. Kapasitas baterai 100 persen, tegangan, jumlah siklus serta status pengisian terbaca. CPUFreq dua klaster dan sentuhan tersedia. Firefox berhenti dengan sinyal 11. Audio serta radio belum aktif. Median interval frame sesudah fallback sekitar 46–55 ms belum memenuhi target 60 Hz. Sesi multi-aplikasi memakai Wayland dengan Qt Quick sebagai antarmuka. Status dalam tabel mengikuti [kriteria pengujian](TESTING.md#status).

| Fase | Komponen | Implementasi | Verifikasi | Bukti dan batas |
|---|---|---|---|---|
| 0 | [Kelayakan](FEASIBILITY_REPORT.md) dan identitas | `IMPLEMENTED` | `PHYSICAL_DEVICE_TESTED` | Inventaris Android mengonfirmasi Topaz, Khaje 518 dan sembilan ikatan I²C. |
| 1 | [Build ARM64](BUILD.md) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Dua ELF identik, verifikasi unduhan dan eksekusi QEMU user lulus. |
| 2 | [Rootfs](BUILD.md#rootfs-alpine) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Dua rakitan 22 paket identik. Uji arsip dan siklus apk lulus. |
| 3 | [Kernel dan boot virt](INTEGRATION.md) | `IMPLEMENTED` | `EMULATOR_TESTED` | Image `7.3.11-orca` mencapai OpenRC dua kali, reboot dan shutdown. |
| 3 | [Port kernel Topaz dan Tapas](TOPAZ.md) | `IN_PROGRESS` | `COMPILED` | Dua profil Khaje dengan DTB uji terpisah. Lihat status verifikasi per varian. |
| 3 | [Rootfs ext4 Topaz](USERDEBUG.md) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Perakitan konsol dan Qt, pemeriksaan ext4 dan pencocokan input lokal. |
| 3 | [Boot Topaz dari UFS](BOOT.md#format-boot-topaz) | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | [Run 52947000860](INTEGRATION.md#boot-ufs-dan-usb-setelah-pemisahan-konteks-layar) mencapai antarmuka dan OpenRC `default`. USB mengonfirmasi SMMU terikat serta root ext4 `rw`. Persistensi setelah reboot belum diuji. |
| 3 | [Boot fisik profil RAM terdahulu](BOOT.md) | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | Beranda tercapai setelah userdata dihapus dan image ditulis ke slot aktif `a`. Dua salinan boot kini berisi ORCA. Log kernel terpilih tersedia lewat USB. Cadangan boot Android belum tersedia. |
| 3 | [Diagnostik framebuffer ABL](BOOT.md#diagnostik-boot-topaz) | `IMPLEMENTED` | `PHYSICAL_DEVICE_TESTED` | Beranda tampil melalui handoff ABL dan simpledrm pada uji manual. Log awal pada layar belum direkam. |
| 3 | [Dual boot Android dan ORCA](BOOT.md#kelayakan-dual-boot) | `BLOCKED` | `NOT_TESTED` | Belum ada jalur yang terverifikasi untuk mempertahankan instalasi Android dan menambahkan menu boot. |
| 3 | [Probe sebelum kernel](BOOT.md#probe-sebelum-kernel) | `IMPLEMENTED` | `COMPILED` | Image ARM64 mandiri dan dua kontainer 32 KiB dengan satu perbedaan field header. Uji native, dua kompilasi bersih dan pembaca AOSP lulus. Belum ada bukti fisik untuk probe. |
| 4 | [Inventaris Linux](HARDWARE.md#inventaris-linux) | `IMPLEMENTED` | `EMULATOR_TESTED` | Enumerasi pada mesin `virt`. Fungsi periferal kedua ponsel belum diuji di ORCA. |
| 4 | Jaringan dan memori virtual | `IMPLEMENTED` | `EMULATOR_TESTED` | UDP dua arah, DHCP dari shell, pembatasan cgroup dan swap zRAM lulus di [QEMU](QEMU.md). |
| 5 | [Shell Qt Quick](SHELL.md) | `IN_PROGRESS` | `EMULATOR_TESTED` | Navigasi, gestur dan siklus Ethernet lulus pada kernel ORCA pada revisi terdahulu. Verifikasi rombakan tampilan dicatat terpisah. |
| 5 | [Rombakan tampilan shell](INTEGRATION.md#papan-ketik-gerak-antarmuka-dan-slider-perangkat) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Kartu dengan tangkapan halaman nyata, papan ketik, transisi, slider kecerahan serta volume lulus pengujian native Qt dengan 28 hasil offscreen. Kompilasi ARM64 dan pengujian revisi ini di Topaz masih diperlukan. |
| 5 | [Material kaca](INTEGRATION.md#material-kaca-dan-perataan-pencarian) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Pembiasan wallpaper dan pantulan tepi lulus uji OpenGL native. Jalur CPU dan pengurangan transparansi diuji terpisah. GPU Topaz belum diuji untuk efek ini. |
| 6 | [Binder](ANDROID.md) | `IMPLEMENTED` | `EMULATOR_TESTED` | Transaksi IPC pada binderfs privat di profil `virt`. |
| 6 | Runtime Android | `BLOCKED` | `NOT_TESTED` | Belum ada sesi Waydroid atau pengujian APK. |
| 7 | [Aplikasi native](SHELL.md) | `IN_PROGRESS` | `INTEGRATION_TESTED` | Berkas, Setelan, PIN dan Terminal berada di shell. Sesi Wayland dan paket Firefox tersedia pada userdebug. Firefox ARM64 berhenti dengan sinyal 11 pada run 53108406709. Kompatibilitas browser belum tercapai. Pengelola paket hanya untuk pengembangan. |
| 8 | [Validasi tanda tangan](SECURITY.md) | `IMPLEMENTED` | `INTEGRATION_TESTED` | Satu rootfs laboratorium dan kunci uji sementara. |
| 8 | [Pemulihan dan rilis](RELEASE.md) | `BLOCKED` | `NOT_TESTED` | Jalur pemulihan perangkat dan pengelolaan kunci produksi masih terbuka. |

## Respons antarmuka dan GPU

Evaluasi 30 Desember 2026 pada build `52703330822` mengonfirmasi boot dan sentuhan, dengan kelancaran yang masih gagal. Unit memakai panel IPS pengganti. [Catatan evaluasi](INTEGRATION.md#evaluasi-respons-dan-port-gpu-30-desember-2026) mempertahankan hasil tersebut sebagai regresi performa yang belum terisolasi.

| Komponen | Implementasi | Verifikasi | Batas |
|---|---|---|---|
| GPUCC, DRM MSM dan RPM Khaje | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | Run 53108406709 mengikat GPUCC, SMMU GPU dan Adreno. Mesa membuat konteks FD610. Vote rail lengkap, interconnect, proteksi termal dan kestabilan GPU masih perlu diuji. |
| Akselerasi Qt pada GPU Topaz | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | Run 53108406709 membuat konteks FD610, lalu impor DMA-BUF gagal dengan 12291 dan Qt kembali ke CPU. Koreksi pitch 4352 byte lulus tujuh uji presenter beserta ASan dan UBSan pada batas DRM/EGL yang dimock. Presentasi fisik revisi ini belum diuji. |
| Layar kunci, PIN dan zona waktu | `IN_PROGRESS` | `EMULATOR_TESTED` | Qt ARM64 menampilkan layar kunci setelah boot. Persistensi pada UFS belum diuji. |
| Radio, SIM dan biometrik | `IN_PROGRESS` | `INTEGRATION_TESTED` | Kontrak D-Bus diuji pada bus privat. Port modem MDT64, WLAN dan Bluetooth memiliki fixture resource serta objek AArch64. Firmware lokal diperiksa sebelum start modem. Firmware WLAN/BT khusus unit dan fungsi RF/SIM belum terverifikasi. |
| Audio, kamera dan sensor | `IN_PROGRESS` | `COMPILED` | Adaptor GPR dan descriptor ADSP tersedia. Startup DSP, DMA APM, backend DAI dan rantai kamera Khaje belum lengkap. Model serta sambungan sensor fisik masih perlu diverifikasi. |
| Baterai dan pengisian | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | Run 53108406709 melaporkan kapasitas 100 persen, tegangan 4.455.000 µV, 83 siklus, USB online dan Charging. Akurasi kapasitas, kontrol arus serta proteksi termal belum teruji. |
| CPUFreq dan pengukuran frame | IN_PROGRESS | PHYSICAL_DEVICE_TESTED | Run 52957689787 mengaktifkan dua kebijakan qcom-cpufreq-hw dengan schedutil. Snapshot median interval 29–35 ms. Target 60 Hz belum tercapai. |
| Tombol PM6125 dan penguncian layar | IN_PROGRESS | PHYSICAL_DEVICE_TESTED | Run 52957689787 mengikat power, resin dan gpio-keys. Power berfungsi pada uji manual. Volume belum memberi efek yang diharapkan. |
| PHY USB Femto v2 dan protokol ORCA | IN_PROGRESS | PHYSICAL_DEVICE_TESTED | Laporan lengkap run 52957689787 diterima lewat protokol ORCA. UDC configured pada laporan berikutnya. Koneksi masih memerlukan penyambungan ulang. |
| Presentasi DRM dumb buffer | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | Backend aktif pada run 52742104726. Kelancaran masih gagal. Rasterisasi tetap CPU, scanout fisik belum diukur. |

## Prioritas berikutnya

1. Cocokkan board, panel dan overlay dengan sumber yang dapat diverifikasi. Lengkapi dependensi daya, clock, interconnect, IOMMU, proteksi suhu dan akses media awal. Pertahankan batas kompilasi sampai [prasyarat fisik](RELEASE.md#prasyarat-uji-fisik) terpenuhi.
2. Nilai setiap subsistem dalam [matriks perangkat](HARDWARE.md). Prioritaskan tampilan, sentuhan, pengisian, suhu dan shutdown. Ukur renderer, latensi dan daya sebelum menetapkan compositor.
3. Verifikasi transport radio, firmware yang diizinkan, pengikatan driver, registrasi SIM dan akses jaringan melalui layanan pada [profil grafis](USERDEBUG.md#layanan-profil-grafis).
4. Lengkapi penguncian seluruh sesi, notifikasi lintas proses, izin aplikasi dan pengelolaan paket permanen. Evaluasi Android setelah sistem native dan isolasi container teruji.
5. Uji pemulihan, verifikasi versi dan penandatanganan produksi sebelum membuka distribusi atau pembaruan OTA.

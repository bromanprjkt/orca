# Rantai boot

> Bagian yang menyebut shell Qt, APK atau perintah rakitan lama merupakan catatan sistem transisi. Implementasi itu sudah dikeluarkan dari main. Gunakan [build sumber](BUILD.md), [QEMU native](QEMU.md) dan [rencana migrasi](PLATFORM_MIGRATION.md) untuk alur aktif. Hasil terdahulu tetap berlaku pada revisi yang dicatat.

Profil virtual menjalankan Image Linux ARM64 dan initramfs Alpine di QEMU. Profil Topaz dan Tapas menghasilkan bukti kompilasi objek serta DTB uji. Uji manual 30 Desember 2026 mencapai [antarmuka interaktif Topaz](INTEGRATION.md#build-gpio-dan-konsol-usb) dari run 52667701699 dengan sentuhan dasar berfungsi. Respons masih lambat. Percobaan sebelumnya yang menghasilkan bootloop tetap dicatat sebagai riwayat. Kedua partisi boot kini berisi ORCA setelah pengujian. Cadangan boot Android belum tersedia.

## Boot virtual ARM64

[Pengujian layanan](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/boot/virt_services.py) menyusun initramfs [newc](https://docs.kernel.org/driver-api/early-userspace/buffer-format.html) dari [rootfs tervalidasi](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/documentation/BUILD.md#rootfs-alpine). QEMU memuat Image `7.3.11-orca` dengan konsol serial. BusyBox menjalankan PID 1 dan memanggil OpenRC. Satu proses QEMU menjalankan dua siklus boot dengan keadaan awal bersih.

1. Periksa runlevel `default`, layanan, inventaris paket, perangkat virtio dan loopback. Pastikan tidak ada penanda sesi sebelumnya di `/run`.
2. Hentikan layanan hostname, uji penolakan nama 65 karakter lalu pulihkan `orca`. Periksa kembali layanan dan jaringan.
3. Uji UDP melalui hub terisolasi, Binder pada namespace privat dan pembatasan memori dengan zRAM. Catat sampel swap tiap siklus.
4. Minta reboot pada siklus pertama dan shutdown pada siklus kedua. [Pemeriksa](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/scripts/validation/check_services.py) memvalidasi urutan log, rilis, hash dan hasil tiap langkah.

[Pratinjau grafis](QEMU.md) menambahkan Qt melalui SquashFS baca saja. Uji grafis dan uji layanan memakai paket initramfs berbeda. Keduanya bekerja di RAM. Persistensi data dan perpindahan ke media rootfs fisik masih perlu diuji.

### Pembanding minimal

[Uji boot dasar](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/scripts/build/virt_boot.py) memakai [linux-virt Alpine](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/boot/virt.json), satu CPU Cortex-A53 dan RAM 192 MiB tanpa jaringan, disk atau tampilan. Alat memeriksa format EFI zboot, magic ARM64 dan hash Image. Batas dua boot adalah 900 detik dan log 1 MB. Jalankan hanya peluncur host. [Skrip guest](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/boot/guest-check.sh) khusus untuk initramfs uji.

```sh
python3 -B scripts/build/virt_boot.py out/rootfs out/virt-cycle
python3 -B scripts/validation/check_build.py out/rootfs --virt out/virt-cycle
```

Opsi `--kernel-apk PATH` dan `--qemu PATH` menerima berkas lokal yang cocok dengan manifes. Uji dua siklus pada 27 Desember 2026 menghasilkan SHA-256 initramfs `7a53552ece3208a173887c88ff6624eb3b6e5084faefef99920f47838dfdd9dc`.

## Format boot Topaz

[Topaz userdebug](USERDEBUG.md) memisahkan `boot.img` dari `userdata.ext4`. Kontainer v4 memuat kernel dan ramdisk generik kosong yang hanya berisi penutup CPIO. Kernel mengabaikan ramdisk eksternal dan meminta `root=PARTLABEL=userdata rootfstype=ext4 rootwait=30 ro init=/sbin/orca-init`. Pencarian partisi memakai nama GPT, terlepas dari urutan disk SCSI. Jika root tidak tersedia, sistem tidak beralih ke rootfs sementara.

[Resep Xiaomi](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/345999da0be9cd37afdf87b15449d30b585a7091/build.config.msm.topaz) menetapkan header v4, halaman 4096 byte, `init_boot`, overlay DT, `vendor_dlkm` dan `system_dlkm`. [BoardConfig](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz/blob/ff21dea8318e41901157ddf0b84f13276fa4661d/BoardConfig.mk), [konfigurasi produk](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz/blob/ff21dea8318e41901157ddf0b84f13276fa4661d/device.mk) dan [fstab](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz/blob/ff21dea8318e41901157ddf0b84f13276fa4661d/rootdir/etc/fstab.qcom) komunitas menyebut ARM64, API awal 33, Virtual A/B, partisi dinamis, LZ4, `slotselect` dan AVB. Tabel memuat batas build referensi. Kapasitas fisik unit belum diukur.

| Komponen | Batas build | Fungsi yang perlu dicocokkan |
|---|---:|---|
| `boot` | 128 MiB | Kernel dan [versi header](https://source.android.com/docs/core/architecture/bootloader/boot-image-header). |
| `init_boot` | 8 MiB | [Ramdisk generik](https://source.android.com/docs/core/architecture/partitions/generic-boot) pada skema perangkat Android 13. |
| `vendor_boot` | 96 MiB | [DTB, ramdisk vendor, tabel fragmen dan bootconfig](https://source.android.com/docs/core/architecture/partitions/vendor-boot-partitions) pada format v4. |
| `dtbo` | 24 MiB | Overlay sesuai board, SKU dan urutan penerapan. |
| `recovery` | 100 MiB | Konfigurasi referensi mengecualikan kernel. Pemulihan dapat bergantung pada komponen boot lain. |
| `vbmeta`, `vbmeta_system` | Belum diketahui | Rantai verifikasi dan perlindungan rollback. |
| `super` | 7.168 MiB | [Partisi dinamis](https://source.android.com/docs/core/ota/dynamic_partitions/implement) untuk `odm`, `product`, `system`, `system_dlkm`, `system_ext`, `vendor` dan `vendor_dlkm`. |
| `metadata`, `userdata`, `persist`, `misc` | Belum diketahui | Enkripsi, data pengguna, kalibrasi dan status boot. |
| `modem`, `dsp`, `bluetooth` | Belum diketahui | Pemilihan slot dan penyediaan firmware. |

Tiga resep memberi nilai berbeda untuk `super`. Resep kernel Xiaomi memuat `SUPER_IMAGE_SIZE=0x10000000` atau 256 MiB. [Konfigurasi topnotchfreaks](https://github.com/topnotchfreaks/device_xiaomi_topaz/blob/ef8b7b823abd46ed12338e6c684f4633260834a4/BoardConfig.mk) menyebut 6.144 MiB dan Xiaomi Topaz Dev 7.168 MiB. Periksa konteks build, metadata tata letak dan [status snapshot](https://source.android.com/docs/core/ota/virtual_ab) untuk versi unit yang tepat. Nilai tabel ini tidak boleh digunakan sebagai dasar operasi partisi.

## Diagnostik boot Topaz

Profil `userdebug` memakai `earlycon=topazfb` dan adaptor [framebuffer ABL](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-bootfb.c). Adaptor memerlukan identitas board Topaz, Khaje 518 revisi 1.0 dan tepat satu reservasi aktif berlabel `cont_splash_region` pada `0x5c000000`, sepanjang 15 MiB. Daftar ID dasar juga boleh memuat KhajeIoT 586 revisi 1.0. Ketidakcocokan menolak pemetaan. DTB probe tetap nonaktif dan tidak menggantikan DT ABL.

Konsol awal menggambar teks 1080 × 2400 dengan stride 4320 pada buffer yang sudah disiapkan firmware. Baris berputar tanpa menyalin seluruh layar. Adaptor kemudian mendaftarkan perangkat `simple-framebuffer` untuk simpledrm dan konsol VT. Tidak ada inisialisasi panel, GPU atau pengendali sentuh pada adaptor ini. Reservasi yang cocok belum membuktikan bahwa panel fisik sedang memindai buffer tersebut.

Konfigurasi awal yang mencapai antarmuka interaktif memilih VA 48 bit dan satu CPU aktif melalui `maxcpus=1`. Profil pengembangan berikutnya memilih `SMP=y`, `NR_CPUS=8` dan `maxcpus=8` untuk menguji delapan node CPU dengan enable-method PSCI pada DT referensi. Buffer log 1 MiB, `panic=0` serta clock dan domain daya firmware tetap dipertahankan. Frekuensi dan tegangan tidak dinaikkan. Jumlah CPU online dibaca kembali dari sysfs dan ditampilkan pada Tentang ponsel. Pengoperasian delapan inti, suhu, daya dan kinerja masih memerlukan pengujian fisik.

### Ruang pemuatan kernel

Batas partisi boot 128 MiB hanya memeriksa ukuran kontainer. [Kebijakan perakit](../build/kernel/topaz-boot.json) juga memeriksa `image_size` ARM64 yang mencakup BSS. Acuannya adalah [ABL publik](https://github.com/SHIFTPHONES/android_bootable_bootloader_edk2/blob/7d391d8b1059ed48259728cab004ca6f16ee3de2/QcomModulePkg/Library/BootLib/BootLinux.c), dengan offset kernel 512 KiB, akhir buffer fallback 86 MiB, cadangan DTB 2 MiB dan dua halaman penjaga. Batas atas konservatifnya 87.547.904 byte sebelum memperhitungkan ramdisk vendor.

Image Qt percobaan pertama meminta 100.532.224 byte memori kernel. Perakit sekarang menolaknya sebelum membuat bundle. Image konsol sebelumnya meminta 18.481.152 byte dan berada di bawah batas acuan. Nilai aktual firmware Topaz dan ukuran ramdisk vendor masih `UNKNOWN`. Kecocokan batas acuan tidak mengonfirmasi keberhasilan boot. Build diagnosis berikutnya memakai sesi konsol.

## Probe sebelum kernel

[Probe mandiri](../device/xiaomi/redmi-note-12-4g/boot/probe/probe.c) menyediakan titik pengamatan sebelum Linux. Tujuannya memisahkan penerimaan entry ARM64 dan device tree dari inisialisasi kernel. Probe menerima entry EL1 atau EL2 dengan MMU dan data cache nonaktif, lalu memakai libfdt yang dikunci pada Linux 7.3.11. Framebuffer hanya ditulis bila DT Khaje memuat tepat satu reservasi aktif dengan alamat dan ukuran splash yang sesuai. Pemeriksaan label dan ID board kernel dilaporkan secara terpisah agar penolakan guard dapat diamati.

Layar probe menampilkan exception level, SCTLR, MIDR, MMFR0, ukuran DTB, ID board dan hasil validator framebuffer kernel. Handler exception dapat menampilkan ESR, ELR dan FAR setelah framebuffer tersedia. Probe tidak memuat Linux, tidak melakukan handoff kernel, tidak menyediakan shell dan tidak mengakses UFS atau partisi. Ketiadaan tampilan belum menentukan penyebab kegagalan karena guard DT, keadaan MMU atau framebuffer yang tidak dipindai masih dapat menghalangi keluaran.

[Perakit probe](../scripts/build/topaz_probe.py) bekerja pada berkas lokal dan toolchain terkunci. Kompilasi kecil ini dapat dijalankan lokal. Berikan sumber Linux yang sesuai [manifes](../build/kernel/topaz-probe.json). Perakit memeriksa hash sumber libfdt, menjalankan uji native dan memeriksa ELF, relokasi, Image serta header v4.

```sh
python3 -B scripts/build/topaz_probe.py out/topaz-probe --linux /path/to/linux-7.3.11 --profile arch
python3 -B scripts/build/topaz_probe.py out/topaz-probe --verify
```

Paket berisi `probe.elf`, Image, dua kontainer v4, manifes, log, lisensi dan checksum. `boot-probe.img` memakai `os_version=0`. `boot-probe-reference.img` memakai nilai `13.0.0` dan `2025-01` pada field header, mengikuti resep [referensi komunitas](https://api.github.com/repositories/1432508741/contents/shim/build.sh?ref=8a54c9a06534babd1dd412140feada41af6400f5). Angka tersebut merupakan parameter percobaan kompatibilitas ABL dan tidak menyatakan versi ORCA atau tingkat patch keamanan. Kedua kontainer memuat Image yang sama dan hanya berbeda pada field empat byte tersebut.

Status probe adalah `IMPLEMENTED` dengan verifikasi `COMPILED`. Build tidak menjalankan ADB, Fastboot, reboot atau flashing. Nilai `storage_access=NONE` dan `slot_operations=NONE` menjelaskan kode probe. Bootloader tetap dapat mengubah metadata A/B saat percobaan gagal. Uji perangkat memerlukan persetujuan operasi dan jalur pemulihan yang sesuai.

## Penyimpanan userdata

Pemeriksaan baca-saja pada 29 Desember 2026 menemukan `userdata` pada `/dev/block/sda19`, `metadata` pada `/dev/block/sda12`, serta `boot_a` dan `boot_b` yang terpisah. Tidak ditemukan `userdata_a` atau `userdata_b`. Mount `/data` Android memakai F2FS melalui device mapper. `userdata` adalah penyimpanan bersama dan tidak mengikuti slot boot yang aktif.

[Referensi komunitas](https://api.github.com/repositories/1432508741/contents/README.md?ref=8a54c9a06534babd1dd412140feada41af6400f5) menempatkan rootfs HFS+ pada `userdata`. Jalur itu menggantikan data Android dan bergantung pada driver penyimpanan kernel referensi. [Catatan pemulihan](https://api.github.com/repositories/1432508741/contents/RECOVERY.md?ref=8a54c9a06534babd1dd412140feada41af6400f5) melaporkan kerusakan GPT akibat penulisan UFS. Tidak ada driver penulisan atau perintah pemulihan partisi dari sumber tersebut yang dijalankan oleh ORCA.

Profil `userdebug` memerlukan sistem berkas ext4 yang sudah terisi pada `userdata`. Penghapusan partisi tanpa penggantian image membuat root tidak tersedia. Perakitan image berlangsung pada host dan tidak menyentuh perangkat. [Uji 29 Desember 2026](INTEGRATION.md#beranda-fisik-topaz-29-desember-2026) pada profil RAM menghapus `userdata`, kemudian mencapai Beranda setelah kontainer ditulis ke slot aktif `a`. Kedua perubahan belum diuji terpisah sehingga penyebab bootloop sebelumnya belum terisolasi.

## Identifikasi device tree

[Makefile Qualcomm](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/Makefile) pada revisi `c262319f01ff` memuat overlay [Topaz](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/topaz-khaje-idp-nopmi-overlay.dts) dan [Tapas](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/tapas-khaje-idp-nopmi-overlay.dts). Keduanya memakai ID SoC `586 0x10000`, board `0x30022 0`, PMIC `0x2d 0 0 0` dan daftar `compatible` yang sama. [DTSI Topaz](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/topaz-khaje-idp-nopmi.dtsi) menambahkan `st,st21nfc` di `0x08`. Node ini tidak terdapat di [DTSI Tapas](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/tapas-khaje-idp-nopmi.dtsi).

[Referensi Khaje](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/khaje.dtsi) juga memakai ID 586. [Pemetaan MiCode](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/345999da0be9cd37afdf87b15449d30b585a7091/drivers/soc/qcom/socinfo.c) mengaitkan 586 dengan `KHAJEIOT` dan 518 dengan `KHAJE`. [Unit Android](HARDWARE.md) melaporkan 518 revisi 1.0. [Pasangan overlay SM5602](TOPAZ.md#overlay-sm5602) memakai ID 518 dengan board berbeda pada kedua varian. Periksa [metadata tabel DT](https://source.android.com/docs/core/architecture/dto/partitions) dan kecocokan [overlay layar](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/display/display/topaz-khaje-sde-display-idp-nopmi-overlay.dts) sebelum memilih susunan untuk perangkat.

## Referensi kernel dan modul

| Sumber | Temuan dan batas |
|---|---|
| [Xiaomi MiCode](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/tree/345999da0be9cd37afdf87b15449d30b585a7091) | [Linux 5.15.41](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/345999da0be9cd37afdf87b15449d30b585a7091/Makefile) dan [fragmen Khaje](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/345999da0be9cd37afdf87b15449d30b585a7091/arch/arm64/configs/vendor/topaz_GKI.config) menjadi acuan awal. Sumber [audio](https://github.com/MiCode/vendor_qcom_opensource_audio-kernel/blob/e7d713af130f28e10e8f58e60b50765fbcea3b7d/Makefile), [kamera](https://github.com/MiCode/vendor_qcom_opensource_camera-kernel/blob/7a9d44aeb19678b5fbe4e4366c8a7004e32c65b1/Makefile) dan [WLAN](https://github.com/MiCode/vendor_qcom_opensource_wlan_qcacld-3.0/blob/f3991203244683ae28fd1758b0e77f991c06a6e3/qcacld-3.0/Makefile) terpisah. [Konfigurasi bersama](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/345999da0be9cd37afdf87b15449d30b585a7091/build.config.msm.common) mengharapkan DT vendor. |
| [TapasKitchen](https://github.com/TapasKitchen/kernel_common-android13-5.15-lts/tree/00c0734df8e5f973b4ae932ac40cfd80245ac9b0) | Versi [5.15.227](https://github.com/TapasKitchen/kernel_common-android13-5.15-lts/blob/00c0734df8e5f973b4ae932ac40cfd80245ac9b0/Makefile) menggunakan DTB, DTBO dan modul prebuilt. [Pemeriksa KMI](https://github.com/TapasKitchen/kernel_common-android13-5.15-lts/blob/00c0734df8e5f973b4ae932ac40cfd80245ac9b0/tapas/check_kmi.py) membandingkan simbol, CRC dan vermagic. |
| [topnotchfreaks](https://github.com/topnotchfreaks/kernel_msm-5.15/blob/6cb9b0d656f8b4fa6827f496e6cce7e3317784ac/.github/workflows/main.yml) | Resep memilih [CodeLinaro 5.15.206](https://github.com/topnotchfreaks/kernel_msm-5.15/blob/96a892bd69e2e7ce39334494fd1e38de090f3eb8/Makefile). [Cabang 5.15.194](https://github.com/topnotchfreaks/kernel_msm-5.15/blob/f28543db2d1e64fe65f7cd3eb51d4223481b1cb2/Makefile) memiliki [resep Topaz](https://github.com/topnotchfreaks/kernel_msm-5.15/blob/f28543db2d1e64fe65f7cd3eb51d4223481b1cb2/build.config.msm.topaz) dan [fragmen Khaje](https://github.com/topnotchfreaks/kernel_msm-5.15/blob/f28543db2d1e64fe65f7cd3eb51d4223481b1cb2/arch/arm64/configs/vendor/topaz_GKI.config). Periksa [lisensi builder](https://github.com/topnotchfreaks/kernel_msm-5.15/blob/6cb9b0d656f8b4fa6827f496e6cce7e3317784ac/LICENCE) dan [lisensi kernel](https://github.com/topnotchfreaks/kernel_msm-5.15/blob/f28543db2d1e64fe65f7cd3eb51d4223481b1cb2/COPYING) secara terpisah. |
| [Konfigurasi perangkat](https://github.com/topnotchfreaks/device_xiaomi_topaz/blob/ef8b7b823abd46ed12338e6c684f4633260834a4/BoardConfig.mk) | Revisi `ef8b7b823abd` menggunakan kernel, DTB, DTBO dan modul prebuilt. Direktori modul `5.15.94` belum membuktikan versi atau kompatibilitas kernel. |
| [Komponen vendor](https://github.com/topnotchfreaks/vendor_xiaomi_topaz/blob/fde27976aa02c01bd434d7c4aa75bd3520812b99/topaz-vendor.mk) | [Daftar ekstraksi](https://github.com/topnotchfreaks/device_xiaomi_topaz/blob/ef8b7b823abd46ed12338e6c684f4633260834a4/proprietary-files.txt) menyebut `V14.0.8.0.TMGMIXM`. Asal dan izin tiap komponen masih memerlukan pemeriksaan. |
| [Linux v7.4](https://github.com/torvalds/linux/tree/87b69755cfd30f028f8f8822a7f1ea88036f7d88) | [Daftar DTB](https://github.com/torvalds/linux/blob/87b69755cfd30f028f8f8822a7f1ea88036f7d88/arch/arm64/boot/dts/qcom/Makefile) dan [binding board](https://github.com/torvalds/linux/blob/87b69755cfd30f028f8f8822a7f1ea88036f7d88/Documentation/devicetree/bindings/arm/qcom.yaml) yang ditinjau belum mencantumkan Topaz, Tapas atau SM6225. [Port ORCA](TOPAZ.md) memakai Linux 7.3.11 dengan patch terpisah. |

Periksa [KMI](https://source.android.com/docs/core/architecture/kernel/stable-kmi), konfigurasi efektif, simbol, CRC, tanda tangan, dependensi dan urutan muat untuk satu set kernel dan modul. Bedakan modul [tahap awal](https://github.com/topnotchfreaks/device_xiaomi_topaz-kernel/blob/69659c0b0a518346b27377e5920f5d6bdd30d603/modules/ramdisk/modules.load), [recovery](https://github.com/topnotchfreaks/device_xiaomi_topaz-kernel/blob/69659c0b0a518346b27377e5920f5d6bdd30d603/modules/ramdisk/modules.load.recovery) dan [vendor](https://github.com/topnotchfreaks/device_xiaomi_topaz-kernel/blob/69659c0b0a518346b27377e5920f5d6bdd30d603/modules/vendor/modules.load). Ikuti [panduan pemuatan modul](https://source.android.com/docs/core/architecture/kernel/kernel-module-support) dan [ketentuan distribusi](NOTICE.md). Pastikan pengendali penyimpanan, clock dan pinctrl tersedia sebelum membuka media yang memuat rootfs.

## Batas pengujian fisik

Pada 28 Desember 2026, Android melaporkan slot `_b`, partisi dinamis, Virtual A/B, `dtb_idx=1` dan `dtbo_idx=51`. Properti boot menunjukkan `flash.locked=1`, `vbmeta.device_state=locked` dan `verifiedbootstate=green`. Nilai tersebut berasal dari sistem yang sedang berjalan. Keadaan bootloader, [AVB dan perlindungan rollback](https://source.android.com/docs/security/features/verifiedboot) masih memerlukan verifikasi independen.

Pemeriksaan langsung pada 29 Desember 2026 menunjukkan hasil berbeda. Fastboot bootloader melaporkan `product=topaz`, `unlocked=yes`, `is-userspace=no` dan `current-slot=b`. Perintah `oem device-info` mengonfirmasi `Device unlocked=true`. Kedua partisi `boot_a` dan `boot_b` berukuran `0x8000000` atau 128 MiB. Informasi dari Fastboot ini menggantikan dugaan status kunci berdasarkan properti Android. `secure=yes` dan `Verity mode=true` juga dilaporkan, sehingga hasil tersebut tidak berarti seluruh mekanisme verifikasi dinonaktifkan.

Perpindahan Android ke bootloader dan kembali ke Android berhasil. Fastboot baru muncul di USB setelah kabel disambungkan ulang saat layar FASTBOOT aktif. ADB mengonfirmasi Android selesai boot dan kernel Zepharo tetap berjalan. Pemeriksaan ini belum menjalankan kernel ORCA. [Catatan pengujian](INTEGRATION.md#pemeriksaan-bootloader-topaz-29-desember-2026) memisahkan hasil tersebut dari status boot ORCA.

Sebelum merencanakan uji fisik, cocokkan DT aktif, peta memori dan area cadangan, format header, lokasi ramdisk, daya, suhu, konsol awal dan jalur [pemulihan](RELEASE.md). Profil Topaz belum menghasilkan image instalasi. Jangan gunakan Image atau initramfs QEMU pada perangkat.

## Kelayakan dual boot

Boot manager Android dan ORCA berstatus `BLOCKED` dengan verifikasi `NOT_TESTED`. Status unlocked yang teramati memungkinkan peninjauan boot sementara, tetapi belum membuktikan dukungan menu boot permanen. Penempatan sistem, pemilihan OS dan pemulihan masih memerlukan rancangan tersendiri. [Sesi RAM ORCA mencapai Beranda](INTEGRATION.md#beranda-fisik-topaz-29-desember-2026) melalui partisi boot aktif. Kedua partisi boot kini berisi ORCA dan cadangan boot Android belum tersedia.

[Virtual A/B](https://source.android.com/docs/core/ota/virtual_ab) memakai slot dan snapshot untuk pembaruan Android. [Konfigurasi Topaz](https://github.com/topnotchfreaks/device_xiaomi_topaz/blob/ef8b7b823abd46ed12338e6c684f4633260834a4/device.mk) mengaktifkan mekanisme ini. `super` memuat partisi logis Android, dan [fstab](https://github.com/topnotchfreaks/device_xiaomi_topaz/blob/ef8b7b823abd46ed12338e6c684f4633260834a4/rootdir/etc/fstab.qcom) mencantumkan `userdata` dan `metadata` tanpa pemilihan slot. Memakai satu slot untuk OS kedua dapat mengganggu pembaruan atau pemulihan Android.

[Port Windows komunitas](https://github.com/MakrSas/topaz-woa/tree/2029e1f02f0728c9ed668424e2621cc5bc384a09) melaporkan boot alternatif pada keluarga perangkat ini. Tata letak yang dipakai menambah partisi dan mencadangkan slot untuk UEFI. Susunan tersebut berada di luar batas pengembangan ORCA.

Boot satu sesi ke RAM dapat ditinjau terpisah jika didukung bootloader unit pengujian. [Fastboot AOSP](https://android.googlesource.com/platform/system/core/+/android-16.0.0_r1/fastboot/fastboot.cpp) mengirim image sementara melalui operasi `boot`. Dukungan protokol ini tidak menjamin bootloader Topaz menerima image ORCA atau meneruskan DTB serta ramdisk yang sesuai. [Percobaan pertama ORCA](INTEGRATION.md#uji-boot-ram-topaz-29-desember-2026) berhasil mengirim image, kemudian menghasilkan putusnya USB dan bootloop. Slot aktif berubah setelah kegagalan tersebut. Pemulihan memerlukan pemilihan kembali slot Android semula. Jalur ini belum berhasil menjalankan ORCA dan tidak menyediakan menu boot permanen.

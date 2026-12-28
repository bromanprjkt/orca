# Port kernel Topaz

ORCA menggunakan Linux 7.3.11 dengan versi lokal `-orca`. [Manifes kernel](../build/kernel/linux.json) mengunci revisi `5e357b17c0c27529e0b1b9f1cf9abac3050b4d6f`, hash arsip, sumber driver, hasil patch dan daftar objek. [Sumber Android 5.15](../device/xiaomi/redmi-note-12-4g/kernel/sources.json) menyediakan referensi perangkat keras dan bahan pembandingan. Alpine menyediakan userspace.

## Cakupan build

| Profil | Implementasi | Verifikasi | Hasil |
|---|---|---|---|
| [virt](../build/kernel/virt.config) | `IMPLEMENTED` | `EMULATOR_TESTED` | 12 objek uji, Image ARM64 dan [dua boot di QEMU](INTEGRATION.md). |
| [topaz](../build/kernel/topaz.config) | `IN_PROGRESS` | `COMPILED` | 50 objek ARM64 dan satu DTB uji tanpa diagnostik dtc. |
| Boot Redmi | `BLOCKED` | `NOT_TESTED` | Peta RAM, urutan daya, integrasi bootloader dan pemulihan masih memerlukan bukti. |

[Pemeriksa objek](../scripts/validation/kernel_objects.py) memeriksa Kconfig, versi rilis, target, format ELF atau bitcode AArch64, simbol dan SHA-256. Sebagian objek merupakan bagian dari driver gabungan. Build dengan LLVM 23.1.7 dan [CI](../.github/workflows/build-kernel.yml) dengan LLVM 18.1.3 menghasilkan daftar objek Topaz dan hash DTB uji yang sama. Konfigurasi lengkap berbeda pada versi toolchain, `ARM64_BTI_KERNEL` dan `ARM64_LSUI`.

## Komponen port

### GPIO dan clock

[Patch TLMM](../build/kernel/khaje.patch) menyesuaikan tabel pinctrl Khaje berlisensi GPL-2.0-only dari Xiaomi ke API pinctrl MSM. Tabel mendeskripsikan 114 GPIO dengan jalur 14 sampai 17 dicadangkan. Pemetaan MPM tetap tersedia. Dukungan register wake per bank belum tersedia.

[Driver GCC Khaje](../device/xiaomi/redmi-note-12-4g/kernel/drivers/clk/qcom/gcc-khaje.c) mendefinisikan 20 ID untuk GPLL0, GPLL6, pembagi, enam serial engine QUPv3, core dan AHB. Tabel statis mencakup kelompok frekuensi terendah hingga 75 MHz. Verifikasi DFS firmware, clock display, GPU, UFS, USB serta permintaan tegangan CX/MX masih terbuka.

### Baterai dan periferal

[SM5602](../device/xiaomi/redmi-note-12-4g/kernel/drivers/power/supply/sm5602_battery.c) menggunakan transaksi baca SMBus pada `0x71`. Driver memeriksa ID, status inisialisasi serta dua bagian versi parameter dengan batas minimum 6 dan 2. [Dekoder](../device/xiaomi/redmi-note-12-4g/kernel/drivers/power/supply/sm5602_data.h) menolak nilai tidak valid. Antarmuka `power_supply` menyediakan kapasitas, tegangan dalam µV dan siklus baterai. [Uji C](../tests/unit/sm5602_test.c) memeriksa nilai batas. Driver tidak menulis register, mengatur pengisian, mengganti kalibrasi atau mengendalikan suhu.

Kompilasi juga mencakup kandidat BQ25890, FSA4480, SoundWire Qualcomm, WCD937x beserta transport SDW, inti ST NCI dan transport I²C. Cocokkan varian IC serta parameter board dengan [ikatan Android](HARDWARE.md#jalur-pengendali) sebelum mengaktifkan driver.

### Device tree

[Khaje](../device/xiaomi/redmi-note-12-4g/device-tree/khaje.dtsi) mencakup delapan CPU, PSCI, timer, GICv3, TLMM, SPMI dan model clock XO. [Topaz](../device/xiaomi/redmi-note-12-4g/device-tree/topaz.dts) menyertakan `pm6125.dtsi`, tombol daya dan volume. SPI 183 untuk SPMI berasal dari pemetaan MPM 86. ID 518 dan revisi 1.0 sesuai `soc0`. Nilai board `0x30022` dan PMIC `0x2d` berasal dari kandidat overlay.

GCC, QUP, I²C SE1, SE2, SE4, SM5602, sentuhan dan NFC masih dinonaktifkan. Pemetaan RPM, interconnect, IOMMU, DMA, RAM dan area cadangan belum lengkap. SHA-256 DTB uji adalah `b886293a98f0ef86ea4b9e2bf687bd777469705aff43b21bb22d6e2a08e7a6cc`. DTB ini hanya digunakan untuk pemeriksaan kompilasi.

## Layar dan sentuhan

[Pemeriksa M7](../scripts/validation/topaz_panels.py) membaca lima berkas revisi `c262319f01ff41f33d942f057d2e04ca1f6e79d8` dan menghitung panjang serta hash paket DSI tanpa mengirim perintah ke perangkat.

| Varian | Sentuhan pada I²C SE2 | Paket aktivasi DSI | Penonaktifan |
|---|---|---|---|
| [M7 0a](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/display/display/dsi-panel-m7-38-0c-0a-fhdp-video.dtsi) | `focaltech,fts` di `0x38` | 45 paket, 534 byte | `pre-off`, dua paket |
| [M7 0b](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/display/display/dsi-panel-m7-38-0c-0b-fhdp-video.dtsi) | `goodix,gt9896` di `0x5d` | 43 paket, 540 byte | `off`, dua paket |

Kedua profil mencantumkan 1080 × 2400, empat lane DSI, DSC 8 bit per piksel, dua slice 540 × 20 per paket dan mode 120, 90 serta 60 Hz. [Pemetaan sentuhan](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/display/display/khaje-sde-display-idp.dtsi) menggunakan GPIO 80 untuk IRQ, 86 untuk reset dan 36 untuk AVDD. Panel memakai TLMM 82 dan GPIO 9 pada PM6125.

Ikatan `fts_ts` dan rentang mentah 10800 × 24000 mendukung kandidat M7 0a. [Pilihan bawaan](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/display/display/khaje-sde-display-common.dtsi) belum membuktikan panel aktif. Jangan menyamakan `focaltech,ft3518` pada `edt-ft5x06` dengan `focaltech,fts_ts` atau FT3519T tanpa identifikasi IC. Untuk NFC, [jalur SE4](https://github.com/topnotchfreaks/android_kernel_xiaomi_sm6225-devicetrees/blob/733af9533a754684023a7839b64e086bb7b9bfcd/qcom/bengal-qupv3.dtsi) menggunakan [GPIO 96 dan 97](https://github.com/topnotchfreaks/android_kernel_xiaomi_sm6225-devicetrees/blob/733af9533a754684023a7839b64e086bb7b9bfcd/qcom/bengal-pinctrl.dtsi). Varian NCI dan jenis IRQ masih perlu diverifikasi.

## Pembandingan referensi

[Analisis Kconfig](../scripts/validation/topaz.py) membandingkan 313 opsi fragmen Xiaomi. Resolusi lintas sumber menghasilkan kode 2 karena perbedaan berikut masih ada.

| Referensi | Opsi cocok | Temuan |
|---|---:|---|
| Xiaomi `topaz-t-oss` 5.15.41 | 313 | Basis, board dan overlay layar referensi dapat digabung. |
| Zepharo 5.15.220 | 312 | `SPMI_QTI_GLINK_DEBUG` belum dideklarasikan. Satu pasangan alternatif memiliki ID board 586 dan display 518 tanpa irisan. |
| CodeLinaro 5.15.206 | 287 | 33 nama kanal IIO dari board Xiaomi tidak tersedia. Kecocokan penyedia data masih perlu diperiksa. |

Branch Google menjadi pembanding GKI. BoardConfig Shelby dan Xiaomi-SD685-Devs menggunakan platform `bengal`, prebuilt 5.15, header boot 4 dan halaman 4096 byte. Kernel Android yang teramati sesuai dengan [Zepharo R10](https://github.com/topnotchfreaks/kernel_msm-5.15/commit/d246c8c17548bb1a2756092cabf34d11eedcde8c) 5.15.216. [Manifes R10](../device/xiaomi/redmi-note-12-4g/kernel/zepharo-r10.json) mengunci Makefile dan `unified_defconfig`. Defconfig menyatakan `ZRAM=y`, sedangkan kernel aktif menggunakan `ZRAM=m`.

### Overlay SM5602

Kedua hasil penggabungan memuat SM5602 dan FocalTech. Pemeriksa mencocokkan ID board serta subtype dengan overlay layar. Peringatan dtc berikut berasal dari sumber referensi.

| Kandidat | ID SoC bersama | Board dan layar | ST21 | Peringatan basis, board, layar |
|---|---:|---|---|---|
| [topaz-sm5602](https://github.com/topnotchfreaks/android_kernel_xiaomi_sm6225-devicetrees/blob/733af9533a754684023a7839b64e086bb7b9bfcd/qcom/topaz-sm5602-khaje-idp-nopmi-overlay.dts) | 518 | `0x30022 0` | Ada | 165, 29, 58 |
| [tapas-sm5602](https://github.com/topnotchfreaks/android_kernel_xiaomi_sm6225-devicetrees/blob/733af9533a754684023a7839b64e086bb7b9bfcd/qcom/tapas-sm5602-khaje-idp-nopmi-overlay.dts) | 518 | `0x20022 0` | Tidak ada | 165, 28, 58 |

SHA-256 gabungan Topaz adalah `79fd4ea58cfa540eb97d12274fae26af0fc85930123c8aa775d2bb77421d392a`. Kontrol Tapas menghasilkan `64da0843b73705422009298183d5f0d06d54385f67b1f2d38c129b859617e51c`. ID board DT aktif pada ponsel belum terbaca.

### Mengulang analisis

Atur `CACHE` ke direktori cache sumber Git dan `LLVM_PREFIX` ke lokasi instalasi [LLVM yang sesuai](../build/toolchain/arm64-musl.json). Gunakan sistem berkas Linux. Opsi `--fetch` hanya diperlukan untuk melengkapi sumber yang belum tersedia.

```sh
python3 -B scripts/validation/topaz.py "$CACHE" out/topaz-variants --fetch --resolve --llvm "$LLVM_PREFIX"
python3 -B scripts/validation/topaz_panels.py "$CACHE" out/topaz-panels.json
```

Periksa `comparison.json` dan catat setiap perbedaan sebelum menilai [rantai boot](BOOT.md). Konfigurasi efektif, simbol, ABI modul dan [hak distribusi](NOTICE.md) harus dinilai terpisah.

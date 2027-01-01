# Port kernel Topaz dan Tapas

ORCA menggunakan Linux 7.3.11 dengan versi lokal `-orca`. [Manifes kernel](../build/kernel/linux.json) mengunci revisi `5e357b17c0c27529e0b1b9f1cf9abac3050b4d6f`, hash arsip, sumber driver, hasil patch dan daftar objek. [Sumber Android 5.15](../device/xiaomi/redmi-note-12-4g/kernel/sources.json) menyediakan referensi perangkat keras dan bahan pembandingan. Alpine menyediakan userspace.

## Cakupan build

| Profil | Implementasi | Verifikasi | Hasil |
|---|---|---|---|
| [virt](../build/kernel/virt.config) | `IMPLEMENTED` | `EMULATOR_TESTED` | 12 objek uji, Image ARM64 dan [dua boot di QEMU](INTEGRATION.md). |
| [topaz](../build/kernel/topaz.config) | `IN_PROGRESS` | `COMPILED` | 63 objek ARM64 dan satu DTB uji. |
| [topaz-userdebug](../build/kernel/topaz-userdebug.config) | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | [Run 52947000860](INTEGRATION.md#boot-ufs-dan-usb-setelah-pemisahan-konteks-layar) mencapai antarmuka dan OpenRC. Laporan USB mengonfirmasi SMMU, host UFS, PHY serta root ext4 baca-tulis. |
| [tapas](../build/kernel/tapas.config) | `IN_PROGRESS` | `COMPILED` | 59 objek ARM64 dan satu DTB uji. |
| Boot Topaz pada profil RAM terdahulu | `IN_PROGRESS` | `PHYSICAL_DEVICE_TESTED` | Beranda tercapai melalui slot aktif `a`. Pemulihan, periferal dan pengelolaan daya masih memerlukan bukti. |

Kompilasi lokal menggunakan Clang dan LLD 23.1.7. [Pemeriksa objek](../scripts/validation/kernel_objects.py) memeriksa Kconfig, versi rilis, target, format ELF atau bitcode AArch64, simbol dan SHA-256. Sebagian objek merupakan bagian dari driver gabungan. [Konfigurasi Khaje](../build/kernel/khaje.config) menampung opsi yang dipakai kedua varian. [Workflow kernel](../.github/workflows/build-kernel.yml) dapat membuat Image ARM64 mentah untuk masing-masing varian. Perakitan `topaz-userdebug` memakai patch Topaz dan konfigurasi penyimpanan tersendiri. Riwayat build lengkap tersedia dalam [hasil integrasi](INTEGRATION.md).

## Komponen port

### GPIO dan clock

[Patch TLMM](../build/kernel/khaje.patch) menyesuaikan tabel pinctrl Khaje berlisensi GPL-2.0-only dari Xiaomi ke API pinctrl MSM. Tabel mendeskripsikan 114 GPIO dengan jalur 14 sampai 17 dicadangkan. Pemetaan MPM tetap tersedia. Dukungan register wake per bank belum tersedia.

[Driver GCC Khaje](../device/xiaomi/redmi-note-12-4g/kernel/drivers/clk/qcom/gcc-khaje.c) mendefinisikan 54 ID untuk PLL, enam serial engine QUPv3, bus, USB, GPU dan UFS. Tabel QUP mencakup frekuensi hingga 75 MHz. Tambahan GPU mencakup gate AXI, MemNoC, SNOC, dua vote GPLL0, referensi dan throttle. GCC juga menyediakan reset dan power domain UFS. Verifikasi DFS firmware, clock display, GPU, USB serta permintaan tegangan CX/MX masih terbuka.

GCC menyediakan clock PLL, QUP, SE2 dan USB2. Jika [validasi UFS](#penyimpanan-ufs-dan-regulator) lulus, adaptor meminta deskriptor GCC lengkap dengan clock, reset dan domain daya UFS. Jika gagal, deskriptor terbatas tetap menyediakan clock input dan USB. Dalam kondisi itu, boot dari UFS tidak dapat dilanjutkan. Runtime PM aktif untuk callback clock dan IRQ GENI. Suspend masih nonaktif.

### GPU dan clock Khaje

[GPUCC Khaje](../device/xiaomi/redmi-note-12-4g/kernel/drivers/clk/qcom/gpucc-khaje.c), [header binding](../device/xiaomi/redmi-note-12-4g/kernel/include/dt-bindings/clock/qcom,gpucc-khaje.h) dan [patch build](../build/kernel/gpucc-khaje.patch) tersedia untuk profil kompilasi. Port mempertahankan PLL Zonda dan Lucid, register RCG, gate, lima reset serta domain lokal CX/GX menurut sumber terkunci. PLL tersebut berbeda dari GPUCC SM6115. API tegangan downstream belum dipindahkan ke OPP dan domain daya upstream.

Objek GPUCC dan GCC lulus kompilasi AArch64. Profil `userdebug` memilih GPUCC dan DRM MSM. Kesesuaian PLL, speedbin dan rail Khaje pada unit fisik tetap memerlukan [verifikasi](TESTING.md#verifikasi-akselerasi-gpu-topaz).

Sesi yang telah boot masih menggunakan Qt software dan framebuffer ABL. Perubahan berikutnya menyediakan pemilihan inti berdasarkan kapasitas scheduler serta pengukuran fase render, CPU proses dan scroll. Tidak ada pemaksaan frekuensi CPU, perubahan tegangan atau mode panel. [Kriteria pengujian GPU](TESTING.md#verifikasi-akselerasi-gpu-topaz) memisahkan hasil kompilasi dari akselerasi fisik.

### Penyimpanan UFS dan regulator

[Patch UFS Khaje](../build/kernel/ufs-khaje.patch) menyesuaikan tabel QMP v4 Xiaomi untuk dua lane hingga HS-G3. Driver menerapkan urutan bit RX saat memasuki dan keluar dari analog power collapse. DTB uji mencantumkan pengendali UFS, PHY, reset GPIO, serta regulator `vcc`, `vccq2`, `vdda-phy` dan `vdda-pll` dari PM6125.

[Patch RPM](../build/kernel/rpm-khaje.patch) menambahkan clock TCXO Khaje aktif dan tidur serta daftar clock interconnect untuk serah terima dari firmware. Device tree memetakan GLINK RPM melalui mailbox APCS dan message RAM. [Manifes](../build/kernel/linux.json) mencatat revisi dan hash sumber Linux serta tabel acuan Xiaomi. Pada DTB uji, RPM, GCC dan UFS tetap nonaktif.

Untuk boot [Topaz userdebug](USERDEBUG.md), [validator UFS](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-ufs-fdt.h) mencocokkan host `0x04804000`, PHY QMP, clock GCC, reset, SMMU dan jalur DMA pada DTB firmware. [Validasi penyedia](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-storage-fdt.h) memeriksa identitas dan rentang tegangan regulator, GDSC, GLINK RPM, mailbox APCS serta tabel interupsi SMMU sebelum penyesuaian binding.

[Overlay penyimpanan](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-ufs.dtso) menghubungkan host dan PHY ke L4, L11, L18 dan L24 PM6125 melalui RPM. GCC mengelola domain `GCC_UFS_PHY_GDSC` pada `0x01445004`. SMMU memakai binding MMU-500 dengan pemetaan stream UFS dari firmware. [Driver interconnect Khaje](../device/xiaomi/redmi-note-12-4g/kernel/drivers/interconnect/qcom/khaje.c) mempertahankan ID Bengal untuk jalur `ufs-ddr`, `cpu-ufs` dan CPU ke TCU. Overlay GPU diterapkan terpisah sesudah penyimpanan.

PHY UFS dan DSI berbagi L4 dan L18. Selama layar masih dikendalikan firmware, overlay mempertahankan kedua regulator pada batas bawah sesuai `qcom,init-voltage` sebesar 880.000 µV dan 1.232.000 µV. Untuk pembacaan framebuffer 1080 × 2400 piksel RGBA8888, driver meminta bandwidth rata-rata 622.080 kB/s dan puncak 2.400.000 kB/s melalui MMRT dan BIMC. Perhitungan ini memakai sasaran 60 Hz. Laju aktual pada panel belum diukur.

Suplai I/O panel terhubung ke L9 PM6125 pada DTB referensi. Node L9 di overlay dinonaktifkan secara bawaan. [Pemeriksa VDDIO](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-storage-fdt.h) menelusuri `vddio-supply` dari DSI primer dan tabel suplai panel bawaan. Permintaan 1.800.000 µV dengan beban 62.000 µA hanya berlaku jika identitas regulator, tegangan dan beban cocok. Jika data berbeda, pengaturan L9 tetap mengikuti firmware dan pemeriksaan UFS berlanjut. DTB tidak memastikan jenis panel pengganti atau tegangan aktual pada perangkat.

Ketidakcocokan DTB menghentikan adaptasi UFS. Keberhasilan pemasangan overlay hanya mengonfirmasi perubahan device tree dalam memori. Probe penyedia, enumerasi SCSI dan mount ext4 memerlukan [uji perangkat](TESTING.md#rootfs-topaz-pada-ufs).

#### Perbandingan jalur I/O dengan kernel Android

Pembandingan memakai [Zepharo R10](../device/xiaomi/redmi-note-12-4g/kernel/zepharo-r10.json) dan tiga [revisi terkunci](../device/xiaomi/redmi-note-12-4g/kernel/sources.json) pada `topnotchfreaks/kernel_msm-5.15`. Kolom `storage_sha256` mencatat sembilan berkas referensi R10.

| Revisi | Hasil perbandingan dengan R10 `d246c8c17548` |
|---|---|
| Zepharo `ed9d1d06326b` | Kesembilan berkas identik, termasuk PHY Khaje, GCC dan SMMU. |
| CodeLinaro `96a892bd69e2` | Delapan berkas identik. Pada `ufs-qcom.c`, posisi penyertaan header trace berbeda. |
| Google `3e3ac8d65805` | `ufshcd.c`, `ufshcd-pltfrm.c`, `sd.c` dan `efi.c` identik. Driver GCC dan PHY khusus Khaje tidak ditemukan pada jalur yang sama. |

Pada DTB referensi, host UFS memakai IRQ SPI 356, reset GPIO 113 aktif rendah, dua lane hingga HS-G3 dan PHY QMP v4 di `0x04807000`. [Adaptor](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-input.c) menyesuaikan nama clock, domain daya dan batas gear dengan API Linux 7.3.11. Pengendali UFS memakai stream DMA `0x100` pada SMMU aplikasi.

Untuk baca dan tulis, `sd_setup_read_write_cmnd()` membentuk perintah SCSI berdasarkan arah transfer, alamat blok dan panjang permintaan. `ufshcd_queuecommand()` menyiapkan UPIU dan pemetaan DMA. `ufshcd_send_command()` menyerahkan permintaan ke pengendali. Jalur interupsi menyelesaikan transfer dan mengembalikan status ke SCSI. Linux 5.15 menyimpan kode UFS di `drivers/scsi/ufs/`. Linux 7.3.11 memisahkan inti di `drivers/ufs/core/` dan driver Qualcomm di `drivers/ufs/host/`.

Setelah SCSI mengenali disk, `block/partitions/efi.c` membaca GPT. Kernel mencari `PARTLABEL=userdata` dan memasang ext4 dalam mode baca saja. [Init](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/system/userdebug/init.sh) memeriksa nomor perangkat, jalur pengendali dan label sebelum meminta mode baca tulis. Konfirmasi Fastboot hanya mencakup operasi bootloader. Verifikasi persistensi memerlukan pembacaan kembali berkas setelah reboot.

#### Pemetaan layar selama inisialisasi SMMU

Driver Android memeriksa `qcom,handoff-smrs` sebelum memprogram ulang SMMU. [Patch ORCA](../build/kernel/topaz-smmu.patch) memeriksa register aktif untuk layar nonaman `0x420` dengan mask `0x2` atau dua entri terpisah `0x420` dan `0x422`. Driver mempertahankan grup dan bank konteks yang sesuai selama reset MMU-500. Entri UFS, USB dan layar aman tidak termasuk. Batas akses port untuk SMMU aplikasi adalah 50 grup dan 48 bank. SMMU Adreno memiliki batas terpisah sebesar 4 grup dan 5 bank.

Properti `qcom,num-smr-override` dan `qcom,num-context-banks-override` mengikuti semantik opsional driver Android. Jumlah efektif merupakan nilai terkecil dari register ID, batas port dan override yang tersedia. Properti hilang memakai jumlah perangkat keras dengan batas port yang sama. Properti bernilai nol, kosong atau berisi beberapa sel ditolak. Pengurangan jumlah bank harus tetap menyisakan bank tahap pertama dan menampung bank layar yang dipertahankan. Petunjuk `qcom,handoff-smrs` boleh hilang jika endpoint SDE tetap cocok. Petunjuk yang tersedia harus tepat `0x420 0x2`. [Diagnosis fisik](INTEGRATION.md#build-diagnosis-ufs) mencatat kedua properti jumlah sebagai `absent`.

Node vendor `qcom,smmu_sde_unsec_cb` dinonaktifkan dalam overlay setelah resource aslinya divalidasi. Node tersebut tidak dipakai simpledrm dan tidak boleh meminta domain Linux baru untuk stream layar yang masih dimiliki ABL. Pengaman SMMU tetap menolak alokasi ulang entri tersebut. UFS memakai stream `0x100` dan USB `0x120` dengan domainnya sendiri. [Uji overlay](../tests/kernel/topaz_storage_overlay_test.c) memeriksa status node SDE serta keutuhan ketiga referensi DMA.

[Uji fisik run 52947000860](INTEGRATION.md#boot-ufs-dan-usb-setelah-pemisahan-konteks-layar) mengonfirmasi SMMU aplikasi terikat dengan 50 grup, 48 bank dan satu translasi layar dipertahankan. Host serta PHY UFS terikat, root ext4 tersedia dalam mode baca-tulis dan OpenRC mencapai runlevel `default`. Dua laporan USB berhasil dibaca. Pengujian persistensi dan stabilitas I/O lanjutan masih terbuka.

### Baterai dan periferal

[SM5602](../device/xiaomi/redmi-note-12-4g/kernel/drivers/power/supply/sm5602_battery.c) menggunakan transaksi baca SMBus pada `0x71`. Driver memeriksa ID, bit inisialisasi serta dua bagian versi parameter dengan batas minimum 6 dan 1, sesuai profil Topaz publik. Batas ini menentukan kelayakan telemetri dan belum memvalidasi kecocokan parameter dengan baterai terpasang. [Dekoder](../device/xiaomi/redmi-note-12-4g/kernel/drivers/power/supply/sm5602_data.h) menolak nilai sentinel dan data tidak valid. Antarmuka `power_supply` menyediakan kapasitas, tegangan dalam µV dan siklus baterai jika seluruh prasyarat terpenuhi. [Uji C](../tests/unit/sm5602_test.c) memeriksa batas versi, status inisialisasi dan dekode nilai. Driver tidak menulis register, menginisialisasi ulang gauge, mengatur pengisian, mengganti kalibrasi atau mengendalikan suhu.

Pada profil `userdebug`, [validator SE1](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-input-fdt.h) memeriksa pengendali GENI `0x04a84000`, IRQ, clock, SM5602 pada `0x71` dan BQ2589x pada `0x6a` sebelum adaptasi FIFO 100 kHz. [Monitor BQ2589x](../device/xiaomi/redmi-note-12-4g/kernel/drivers/power/supply/topaz_bq2589x.c) memeriksa identitas IC melalui REG14 dan membaca REG0B untuk melaporkan daya eksternal serta status pengisian `topaz-usb`. [Dekoder produksi](../device/xiaomi/redmi-note-12-4g/kernel/drivers/power/supply/topaz_bq2589x_data.h) mencakup PN 1 untuk SY6970D dan PN 4 untuk SC89890H berdasarkan referensi Xiaomi terkunci. [Uji C](../tests/unit/topaz_bq2589x_test.c) mencakup seluruh byte identitas serta status, nilai tidak valid dan kesalahan pembacaan. Identitas fisik IC pada sesi ORCA belum terverifikasi. Register kesalahan REG0C tidak dibaca dan tidak ada penulisan register. Pengaturan batas arus dan perlindungan termal belum diuji.

Validasi resource SE1 dipisahkan dari masing-masing client. Gauge dan monitor yang cocok dapat disiapkan sendiri ketika client lainnya hilang, dinonaktifkan, tidak cocok atau beralamat ganda. Compatible, alamat, jalur QUP, clock, IRQ dan parent GIC tetap diperiksa. Kedua pembaca memakai transaksi SMBus langsung. Properti IIO vendor dilepas dari kedua node agar probe pembaca tidak menunggu penyedia yang tidak dipakainya. Adaptasi mencatat penyiapan DT, sementara pesan probe membedakan kegagalan SMBus, identitas IC dan registrasi `power_supply`. Penyiapan DT belum membuktikan pengisian atau data baterai tersedia pada perangkat.

Kompilasi mencakup kandidat BQ25890, FSA4480, SoundWire Qualcomm dan WCD937x beserta transport SDW. Profil Topaz menambahkan inti ST NCI dan transport I²C. Cocokkan varian IC serta parameter board dengan [ikatan Android](HARDWARE.md#jalur-pengendali) sebelum mengaktifkan driver.

### Sidik jari

[Pemetaan Khaje](https://github.com/topnotchfreaks/android_kernel_xiaomi_sm6225-devicetrees/blob/733af9533a754684023a7839b64e086bb7b9bfcd/qcom/khaje-idp.dtsi) mencantumkan FPC1020 dan Goodix. Kedua kandidat memakai TLMM 83 untuk IRQ, 104 untuk reset dan 65 untuk suplai. Sumber [Zepharo](https://github.com/topnotchfreaks/kernel_msm-5.15/tree/ed9d1d06326b3fe7b44c973fe478771afc4183f8) memakai tepi naik dan memilih implementasi berdasarkan sensor. Keberadaan dua modul di konfigurasi kernel tidak menentukan sensor pada unit.

[Probe ORCA](../device/xiaomi/redmi-note-12-4g/kernel/drivers/misc/topaz-fingerprint-irq.c) hanya meminta IRQ eksklusif agar kernel dapat menghitung interupsi di `/proc/interrupts`. Node Topaz tetap `disabled`. Probe tidak mengubah suplai atau reset, tidak mengambil data biometrik dan tidak mengirim peristiwa input. Profil Tapas tidak memilihnya. Status kompilasi probe `COMPILED`. Pendaftaran sidik jari dan autentikasi berstatus `BLOCKED` / `NOT_TESTED`.

[Pemeriksa USB](../scripts/validation/topaz_unit.py) membaca tautan perangkat yang terikat ke driver platform `fpc1020` atau `goodix_fp` saat Android berjalan. Keluaran `fingerprint_driver` tetap `UNKNOWN` bila bukti tidak ada atau ambigu. Sebelum mengaktifkan node, verifikasi unit, alokasi GPIO dan regulator. Autentikasi memerlukan jalur tepercaya untuk pendaftaran, pencocokan dan penghapusan templat. IRQ sendiri tidak dapat membuka layar.

### Device tree

[Khaje](../device/xiaomi/redmi-note-12-4g/device-tree/khaje.dtsi) mencakup delapan CPU, PSCI, timer, GICv3, TLMM, SPMI dan model clock XO. [Device tree bersama](../device/xiaomi/redmi-note-12-4g/device-tree/redmi-note-12-4g.dtsi) menyertakan PM6125 dan tombol. ID SoC 518 revisi 1.0 cocok dengan pembacaan Topaz. ID board serta PMIC `0x2d` berasal dari overlay referensi, sehingga masih perlu dicocokkan dengan DT aktif.

| Varian | ID board dari sumber | NFC | SHA-256 DTB uji |
|---|---|---|---|
| [Topaz](../device/xiaomi/redmi-note-12-4g/device-tree/topaz.dts) | `0x30022 0` | ST21 tersedia sebagai node nonaktif. | `ec5a87c1f77d1270c3d0348ce5861a059e98632bb545ba660748cabec42f6ddc` |
| [Tapas](../device/xiaomi/redmi-note-12-4g/device-tree/tapas.dts) | `0x20022 0` | Tanpa node atau konfigurasi driver NFC. | `43de7aee4894dbd2c591dd6f4b3da6bc4db6865eee9caf0bb808977cb73aad63` |

GCC, RPM, UFS, QUP, I²C SE1, SE2, SE4, SM5602 dan sentuhan masih dinonaktifkan. Pemetaan interconnect, IOMMU, DMA, RAM dan area cadangan belum lengkap. Kedua DTB hanya untuk pemeriksaan kompilasi.

Pada Topaz, `chosen/framebuffer@5c000000` dan reservasinya tetap `disabled`. Ukuran cadangan 15 MiB cocok dengan `splash_region` pada gabungan referensi SM5602. [Konfigurasi tampilan komunitas](https://api.github.com/repositories/1432508741/contents/shim/console.h?ref=8a54c9a06534babd1dd412140feada41af6400f5) memberi format `a8r8g8b8` dan stride 4.320 byte. Bingkai 1080 × 2400 membutuhkan 10.368.000 byte. Periksa peta RAM dan buffer yang benar-benar dipakai saat ABL menyerahkan kendali. Cadangan memori saja belum membuktikan layar aktif.

## Radio

Profil `userdebug` mengompilasi kandidat ath10k SNOC, HCI Qualcomm UART dan SMD, remoteproc Q6V5 PAS, QRTR, IPA dan RMNET. [Layanan grafis](USERDEBUG.md#layanan-profil-grafis) memakai NetworkManager, ModemManager dan BlueZ. Android pada Topaz mencantumkan `wlan` serta `icnss2`. Kecocokan firmware, transport, kalibrasi dan binding pada unit masih terbuka. Lihat [matriks driver](HARDWARE.md#matriks-driver).

1. Cocokkan identitas radio, transport Wi-Fi dan HCI, jalur regulator dan clock, serta dependensi IOMMU, interconnect, remoteproc dan QRTR dari board aktual. Catat firmware dan data kalibrasi sesuai [hak distribusi](NOTICE.md).
2. Verifikasi deteksi perangkat dan transisi rfkill. Untuk Wi-Fi, uji pemindaian nl80211, asosiasi, DHCP, DNS dan sambung ulang. Setelah driver lulus, integrasikan `wpa_supplicant` lewat OpenRC dengan penyimpanan kredensial terbatas.
3. Verifikasi adapter Bluetooth dan event HCI. Setelah driver lulus, uji discovery, pairing dan penghapusan pasangan melalui D-Bus BlueZ. Hubungkan fungsi ini ke shell setelah status adapter dapat dibaca konsisten.

## Layar dan sentuhan

[Pemeriksa M7](../scripts/validation/topaz_panels.py) membaca lima berkas revisi `c262319f01ff41f33d942f057d2e04ca1f6e79d8` dan menghitung panjang serta hash paket DSI tanpa mengirim perintah ke perangkat.

| Varian | Sentuhan pada I²C SE2 | Paket aktivasi DSI | Penonaktifan |
|---|---|---|---|
| [M7 0a](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/display/display/dsi-panel-m7-38-0c-0a-fhdp-video.dtsi) | `focaltech,fts` di `0x38` | 45 paket, 534 byte | `pre-off`, dua paket |
| [M7 0b](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/display/display/dsi-panel-m7-38-0c-0b-fhdp-video.dtsi) | `goodix,gt9896` di `0x5d` | 43 paket, 540 byte | `off`, dua paket |

Kedua profil mencantumkan 1080 × 2400, empat lane DSI, DSC 8 bit per piksel, dua slice 540 × 20 per paket dan mode 120, 90 serta 60 Hz. [Pemetaan sentuhan](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/display/display/khaje-sde-display-idp.dtsi) menggunakan GPIO 80 untuk IRQ, 86 untuk reset dan 36 untuk AVDD. Panel memakai TLMM 82 dan GPIO 9 pada PM6125.

Ikatan `fts_ts` dan rentang mentah 10800 × 24000 mendukung kandidat M7 0a. [Pilihan bawaan](https://github.com/xiaomi-6225-AD/android_kernel_xiaomi_sm6225-devicetrees/blob/c262319f01ff41f33d942f057d2e04ca1f6e79d8/qcom/display/display/khaje-sde-display-common.dtsi) belum membuktikan panel aktif. Jangan menyamakan `focaltech,ft3518` pada `edt-ft5x06` dengan `focaltech,fts_ts` atau FT3519T tanpa identifikasi IC. Untuk NFC, [jalur SE4](https://github.com/topnotchfreaks/android_kernel_xiaomi_sm6225-devicetrees/blob/733af9533a754684023a7839b64e086bb7b9bfcd/qcom/bengal-qupv3.dtsi) menggunakan [GPIO 96 dan 97](https://github.com/topnotchfreaks/android_kernel_xiaomi_sm6225-devicetrees/blob/733af9533a754684023a7839b64e086bb7b9bfcd/qcom/bengal-pinctrl.dtsi). Varian NCI dan jenis IRQ masih perlu diverifikasi.

[Driver FTS Topaz](../device/xiaomi/redmi-note-12-4g/kernel/drivers/input/touchscreen/topaz-fts.c) menangani laporan resolusi tinggi menurut [referensi protokol](https://api.github.com/repositories/1432508741/contents/xnu/patches/0951-topaz-touch-ft3519t-protocol.patch?ref=8a54c9a06534babd1dd412140feada41af6400f5). [Dekoder](../device/xiaomi/redmi-note-12-4g/kernel/drivers/input/touchscreen/topaz-fts-report.h) membaca 64 byte dari register `0x01`, membedakan dua format dan mengirim hingga sepuluh kontak melalui Linux multitouch tipe B. Laporan kosong melepas kontak. [Pengujian C](../tests/unit/topaz_fts_test.c) mencakup batas sumbu, slot ganda, data terpotong dan jumlah kontak yang tidak konsisten.

Binding `xiaomi,topaz-fts` kini memerlukan GPIO IRQ, AVDD dan reset serta firmware aplikasi yang sudah tersimpan pada controller. Driver mengatur IRQ sebagai input, menahan reset aktif-rendah, menyalakan AVDD, melepas reset dan menunggu register ID aplikasi. Hanya pasangan ID `5452` dan `5652` dari sumber FocalTech yang dikunci diterima. Driver tidak mengunggah firmware. Atribut sysfs `stats` memuat jumlah IRQ, laporan sah dan kesalahan tanpa koordinat sentuhan. Pada [uji fisik](INTEGRATION.md#diagnostik-usb-fisik-topaz), FTS `5452` mengirim laporan melalui `/dev/input/event0`. Sebagian pembacaan gagal.

[Adaptor input](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-input.c) hanya dipilih oleh profil `topaz-userdebug`. Ia memeriksa board, reservasi splash, MMIO, alamat I²C, rentang koordinat, IRQ dan ketiga GPIO pada DTB firmware sebelum membuat changeset OF. Perubahan dilakukan pada `core_initcall_sync`, sebelum pemindaian GPIO bersama dan enumerasi perangkat platform. Alias GPIO FocalTech dihapus setelah validasi, kemudian diganti dengan binding standar. Node alternatif Goodix `0x5d` hanya dinonaktifkan bila identitas dan ketiga GPIO-nya cocok dengan referensi. Node saudara aktif yang tidak dikenal menggagalkan adaptasi. DTB uji tetap nonaktif dan tidak menggantikan DTB firmware.

Adaptor menerjemahkan binding SE2 menjadi pengendali GENI FIFO tanpa DMA pada XO 19,2 MHz. Clock GCC memakai sumber XO yang sudah dideklarasikan board. Rujukan RPM tegangan, interconnect dan IOMMU downstream untuk jalur tersebut dilepas. TLMM memakai interupsi aktif melalui GIC SPI 227, sehingga suspend dinonaktifkan sampai port MPM tersedia. Rujukan panel downstream pada FTS dilepas karena sesi memakai framebuffer ABL yang sudah aktif. Perubahan tidak menulis regulator PMIC, firmware atau media penyimpanan.

Pengujian libfdt memakai fixture sintetis untuk menerima wiring yang sesuai dan menolak properti hilang, GPIO, IRQ, clock, SoC, board serta node nonaktif yang berbeda. Uji ini memeriksa validator. Polaritas IRQ, koordinat tepi, multitouch dan latensi sentuhan tetap perlu diuji secara terpisah. Jika input tidak terikat, sesi mencatat driver TLMM, GCC, wrapper QUP dan SE2 serta menampilkan diagnosis di Beranda.

## Presentasi layar Topaz

Qt linuxfb sebelumnya menulis ke pemetaan fbdev shmem. Pada Linux yang dikunci, `drivers/gpu/drm/drm_fbdev_shmem.c` menetapkan penundaan deferred I/O sebesar `HZ / 20`. Batas pembaruan ini terpisah dari laju rasterisasi Qt dan dapat menunda tampilan hingga sekitar 50 ms. Perubahan sesi memakai backend DRM dumb buffer upstream Qt melalui `QT_QPA_FB_DRM=1` bila kartu terikat ke `simple-framebuffer`. Dua buffer disiapkan Qt, lalu perubahan dipresentasikan lewat KMS tanpa batching mmap fbdev tersebut.

Mode tetap berasal dari framebuffer ABL. Sesi mempertahankan timing panel IPS. Jalur linuxfb memakai fbdev jika presentasi DRM gagal. Simpledrm tetap menyalin ke buffer scanout firmware dan tidak menyediakan sinkronisasi vblank panel yang terukur. Kelancaran 60 Hz belum terbukti.

## Tombol PMIC dan penguncian layar

[Validator PM6125](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-keys-fdt.h) memeriksa resource SPMI, IRQ, PON, GPIO dan kode tombol sebelum adaptor mengubah binding. Power serta Volume Bawah memakai driver upstream `pm8941-pwrkey` dan `pm8941-resin`. Volume Atas memakai GPIO5 PM6125 melalui `gpio-keys`. Jalur SPMI aktif memakai GIC SPI 183 sesuai pemetaan MPM Khaje. Suspend tetap nonaktif.

Shell membaca perangkat evdev tombol yang dipilih sesi. Tombol power mengunci sesi lalu menampilkan bidang hitam. Penekanan berikutnya menampilkan halaman buka layar. PIN yang sudah dikonfigurasi tetap wajib. Keadaan tanpa PIN menyediakan tombol buka layar. Bidang hitam belum mematikan backlight IPS atau menjalankan suspend. Volume memakai mixer ALSA yang benar-benar tersedia dan melaporkan ketidaktersediaan bila audio belum terikat. Kartu audio belum tersedia pada profil pengembangan. Pengamatan build `52729709615` menemukan tombol fisik belum merespons. Sesi berikutnya mengulang pemilihan evdev bersama penantian probe selama 15 detik, termasuk nama `gpio_keys`. Perbaikan penemuan perangkat telah diuji dengan fixture. Pada [uji fisik berikutnya](INTEGRATION.md#diagnostik-usb-fisik-topaz), validasi PON gagal dan probe SPMI tertunda. Shell tidak menemukan perangkat evdev tombol.

## Diagnostik USB

[Adaptor USB](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-usb.c) menyiapkan DWC3 untuk peripheral USB2 pada profil `userdebug`. Validator memeriksa board Topaz, reservasi splash, resource wrapper dan core, lima clock GCC, IRQ GIC serta referensi PHY HS Synopsys. QSCRATCH memakai jendela `0x04ef8800` sepanjang `0x400` di dalam resource wrapper yang tervalidasi. Adaptor mempertahankan stream `0x120` pada SMMU aplikasi serta menyiapkan jalur `usb-ddr` dan `apps-usb`. Peran host dan suspend tetap nonaktif.

Driver upstream `g_serial` menyediakan transport CDC ACM. Layanan [ORCA USB debug](../system/debug/usb-debug.c) memakai protokol `ORCA_DEBUG/1` dengan klien [orca-debug](../orca-debug). Konsol kernel pada `ttyGS0` dinonaktifkan agar pesan boot tidak bercampur dengan balasan protokol. Log boot tetap terlihat melalui `tty0` dan disaring ke snapshot teknis. Layanan dimulai terpisah dari UI dan tidak menunggu koneksi komputer.

Perintah yang diterima adalah `HELLO`, `STATUS`, `SNAPSHOT`, `KERNEL`, `FRAMES` dan `INPUT`. Payload diagnostik dibatasi 48 KiB, permintaan dibatasi 96 byte dan sepuluh balasan per detik. Tidak tersedia shell, jalur berkas bebas, reboot atau operasi partisi. Proses melepas hak root setelah membuka terminal dan menetapkan `no-new-privs`. Transport pengembangan belum memiliki autentikasi atau enkripsi. Akses fisik USB memungkinkan pembacaan diagnostik terpilih, sehingga layanan ini belum sesuai untuk image produksi.

Pada profil `userdebug`, PHY Femto v2 memakai suplai `vdda-pll`, `vdda18` dan `vdda33` dari regulator PM6125 L4, L12 dan L15. Pengikatan driver serta stabilitas USB perlu diuji pada perangkat. Profil terdahulu memakai `REGULATOR=n` dan mengandalkan konfigurasi firmware. Pada [run 52754572086](INTEGRATION.md#diagnostik-usb-fisik-topaz), klien menerima kelima laporan melalui USBFS dengan UDC `configured`. Pada [uji boot UFS](INTEGRATION.md#uji-boot-ufs-topaz), host melaporkan kesalahan `-71` tanpa menerima laporan.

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

Metadata pemilihan overlay berbeda dari properti akar DTB hasil penggabungan. Akar tersebut masih memuat ID 518 dan 586, `qcom,board-id = <0 0>` serta `memory/reg` bernilai nol. [Pemeriksaan DTB](TESTING.md#identitas-perangkat) mengenali 16 rentang cadangan statis dan ST21. Ia menolak DTB gabungan karena identitas ambigu, RAM kosong, framebuffer tidak tersedia dan binding I²C serta sentuhan berbeda dari driver ORCA.

### Mengulang analisis

Atur `CACHE` ke direktori cache sumber Git dan `LLVM_PREFIX` ke lokasi instalasi [LLVM yang sesuai](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/build/toolchain/arm64-musl.json). Gunakan sistem berkas Linux. Opsi `--fetch` hanya diperlukan untuk melengkapi sumber yang belum tersedia.

```sh
python3 -B scripts/validation/topaz.py "$CACHE" out/topaz-variants --fetch --resolve --llvm "$LLVM_PREFIX"
python3 -B scripts/validation/topaz_panels.py "$CACHE" out/topaz-panels.json
```

Periksa `comparison.json` dan catat setiap perbedaan sebelum menilai [rantai boot](BOOT.md). Konfigurasi efektif, simbol, ABI modul dan [hak distribusi](NOTICE.md) harus dinilai terpisah.

## Port Adreno 610v2 dan RPM

Katalog [DRM MSM](../build/kernel/adreno-khaje.patch) membedakan chip Khaje 0x06010001 dari Bengal 0x06010000. Tiga speedbin 0, 235 dan 216 mengikuti overlay GPU SM6225 yang dikunci. Objek katalog diperiksa bersama driver DRM MSM pada profil Topaz dan Tapas.

[Domain RPM](../build/kernel/rpmpd-khaje.patch) menyediakan vote level CX dan MX pada resource PM6125 rwcx/0 dan rwmx/0. [Device tree GPU](../device/xiaomi/redmi-note-12-4g/device-tree/khaje-gpu.dtsi) menghubungkan GPUCC, GMU wrapper, SMMU dan speedbin baca saja. OPP kompilasi dibatasi pada 320 MHz, yang terdapat pada semua bin referensi, dengan level LOW_SVS. Angka tersebut adalah level RPM dan tidak menyatakan tegangan mikrovolt.

DTB probe tetap terpisah dari DTB firmware. Pada `userdebug`, [adaptor GPU](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-gpu.c) memeriksa board, ketersediaan GCC lengkap dan resource firmware sebelum menerapkan [overlay Adreno](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-adreno.dtso). Validator SMMU menerima tepat daftar compatible `qcom,qsmmu-v500` tunggal atau daftar yang ditambah `qcom,adreno-smmu`. [Manifes](../build/kernel/linux.json) mencatat referensi lama beserta checksum. Register, clock, IRQ, parent IRQ dan batas context tetap diperiksa. IRQ extended ditolak karena dapat menggantikan daftar IRQ yang telah divalidasi. Overlay memilih satu OPP uji 320 MHz. Kegagalan pemeriksaan dilaporkan per kelompok resource melalui log kernel yang dibatasi. Run 53091437145 meluluskan adaptor dan mengikat GPUCC serta SMMU GPU. Probe Adreno selanjutnya gagal dengan `-22`.

Pemetaan UBWC Khaje memakai versi 1.0 dan highest bank bit 14 sesuai referensi terkunci. Tabel upstream yang tidak mengenali mesin menghasilkan `-EINVAL`, sehingga patch menambahkan `qcom,khaje` dan `qcom,sm6225` ke konfigurasi yang sesuai. Penanganan SMEM tetap aktif. Log tahap address space, core, GMU dan UBWC membedakan kegagalan inisialisasi tanpa mengabaikan hasil kesalahan. `DEVFREQ_THERMAL` dan properti cooling dua sel melengkapi prasyarat registrasi cooling GPU. Pesan cooling pada run fisik sebelumnya tidak diteruskan sebagai kegagalan probe oleh upstream. Koreksi baru memerlukan pengujian perangkat tersendiri.

Sesi memeriksa simpledrm, `qcom/a630_sqe.fw`, `qcom/xiaomi/topaz/a610_zap.mdt` serta node render Adreno pada `0x05900000`. [Presenter Qt](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/ui/shell/TopazDisplay.h) memeriksa renderer dan ukuran EGL, mengirim frame melalui DMA-BUF lalu menunggu penyelesaian page flip. Kegagalan mengembalikan sesi ke linuxfb. Gunakan `./orca-debug frames` untuk memeriksa renderer dan penyelesaian frame pertama. Dukungan rail, interconnect, SMMU dan firmware bertanda tangan harus divalidasi di unit.

Profil grafis menyertakan SQE dari [manifes firmware](../build/firmware/topaz.json) dengan lisensi dan checksum. Shader ZAP dibaca dari partisi modem FAT atau vendor perangkat yang dipasang baca saja. Pemetaan vendor memakai metadata liblp dan dm-linear baca saja dengan pemeriksaan rentang, kontinuitas, sumber fisik tunggal serta nama partisi. EROFS dan ext4 didukung, dengan pemulihan jurnal ext4 dinonaktifkan. Reservasi shader ditelusuri dari memory-region GPU. Adaptor memeriksa area 8 KiB, no-map, tanpa reusable, batas alamat serta reservasi Linux sebelum pemakaian. Kegagalan menampilkan diagnosis publik yang dibatasi. Keberhasilan jalur baru masih memerlukan pengujian fisik. Tidak ada penggantian dengan firmware perangkat OEM lain atau perubahan autentikasi SCM. Objek A6xx, RPM dan SMMU yang terkompilasi belum membuktikan akselerasi GPU atau 60 Hz.

Adaptor menerima placeholder GPU maupun tata letak KGSL Khaje yang memiliki register, IRQ, chip ID dan clock sesuai referensi. Resolusi resource memakai path serta phandle yang diperiksa sehingga tidak bergantung pada `__symbols__` ABL. Referensi suplai tingkat vendor digantikan oleh domain CX/MX upstream. Konteks KGSL lama yang cocok dinonaktifkan sebelum DRM MSM meminta stream GPU. Pemetaan layar ABL dan stream UFS serta USB tetap dipertahankan. Uji negatif menolak perubahan resource dan konteks IOMMU.

Clock `GCC_BIMC_GPU_AXI_CLK` pada resource KGSL memakai indeks 3 dari header Khaje. Fixture serta pemeriksa harus memakai nilai yang sama dengan referensi terkunci. Uji regresi menolak indeks 75 yang menyebabkan penolakan pada run `52991784607`. Pemetaan vendor menggunakan berkas tabel sebagai argumen posisi `dmsetup create` dengan `--readonly`. Opsi `--table` menerima isi tabel dan tidak digunakan untuk nama berkas. [Catatan integrasi](INTEGRATION.md#penolakan-gpu-kgsl-dan-pemetaan-firmware-vendor) memisahkan hasil koreksi lokal dari pengujian GPU fisik.

CPUFreq menggunakan driver Qualcomm upstream, tabel firmware dan dua klaster yang diperiksa melalui [validator topologi](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-cpu-fdt.h). Adaptor mengganti binding domain dua sel menjadi satu sel dan menyambungkan XO serta GPLL0 ke penyedia upstream. Kebijakan menggunakan `schedutil`. Frekuensi aktual dan dampak suhu masih harus diukur pada perangkat.

## Diagnosis USB dan tombol dari layar

Pada run 52742104726, foto perangkat mengonfirmasi penolakan binding USB serta tombol, UDC yang belum tersedia dan nol perangkat evdev tombol. Backend DRM dumb buffer aktif dengan CPU 0-7 online. Kelancaran serta tombol masih gagal.

Validator lanjutan mengikuti pewarisan interrupt-parent dan menerima satu referensi USB2. Kegagalan mencatat tahap pemeriksaan dan resource MMIO, clock serta IRQ terpilih, tanpa menyalin DTB penuh atau identitas unit. Informasi ini tersedia dalam log boot pada Tentang ponsel dan protokol debug ORCA.

PHY khusus Khaje mempertahankan qcom,param-override-seq dari DT firmware. Setiap tuple memuat nilai satu byte dan offset 0x6c, 0x70, 0x74 atau 0x78. Offset ganda, nilai di luar byte dan panjang yang tidak sesuai ditolak. Urutan mask REFCLK diperbaiki. Perubahan ini tidak mengatur ulang tegangan supply. Status fisik revisi lanjutan tetap NOT_TESTED sampai image baru diuji.

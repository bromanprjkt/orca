# Perangkat keras Redmi Note 12 4G

ORCA menyiapkan profil kernel `topaz` dengan NFC dan `tapas` tanpa NFC. [Katalog perangkat](https://storage.googleapis.com/play_public/supported_devices.csv) mengaitkan `23021RAA2Y` dengan Topaz dan mencantumkan `23021RAAEG`, `23027RAD4I` serta `23028RA60L` sebagai Tapas. [Spesifikasi Xiaomi](https://www.mi.com/id/product/redmi-note-12/specs/) menyebut Snapdragon 685, Adreno 610, LPDDR4X, UFS 2.2 dan ketersediaan NFC sesuai pasar.

## Identitas perangkat

[Inventaris baca saja](TESTING.md#identitas-perangkat) pada 28 Desember 2026 berjalan melalui ADB saat unit menggunakan Android 17. Status bukti adalah `OBSERVED_ON_DEVICE`. Pemeriksa mencocokkan 12 nilai identitas dan sembilan ikatan I²C dengan kode keluar 0.

| Atribut | Hasil |
|---|---|
| Produk | Redmi Note 12 4G, `23021RAA2Y`, `topaz_global`, SKU `m7n`, wilayah Global, revisi hardware `2.39.2`. |
| Platform | `bengal`, ARM64, `SM6225`, Khaje ID 518 revisi 1.0, `IDP`, SKU SoC `KHAJE-1-AD`. |
| CPU | Delapan inti online. Batas kebijakan frekuensi `policy0` dan `policy4` masing-masing 1.900.800 dan 2.803.200 kHz. |
| Kernel | `5.15.216-Zepharo-R10-gd246c8c17548`. |
| Memori | `MemTotal` 7.814.608 KiB dan `SwapTotal` 3.907.300 KiB. Peta RAM fisik dan area cadangan belum diketahui. |
| Layar | 1080 × 2400, 440 dpi, mode aktif 120 Hz. KGSL melaporkan `Adreno610v2`, SurfaceFlinger melaporkan GLES 3.2. |
| Penyimpanan | `ufshcd-qcom` di `0x04804000` dan PHY QMP v4 Khaje di `0x04807000`. Slot yang dilaporkan saat pengamatan adalah `_b`. |

Properti `ro.product.device` dan `ro.boot.hwname` menyebut `topaz`, sedangkan `ro.product.vendor.device` menyebut `tapas`. [Libinit komunitas](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz/blob/ff21dea8318e41901157ddf0b84f13276fa4661d/libinit/init_topaz.cpp) memilih identitas produk melalui properti boot. Profil menerima nama vendor tersebut hanya bila identitas lain cocok dan tepat satu `st21nfc` terikat pada SE4 di `0x08`. Android juga mencantumkan `android.hardware.nfc`. Tanpa bukti itu, pertahankan status `UNKNOWN`.

Inventaris ini hanya mencakup unit Topaz. Pemetaan Tapas bersumber dari [overlay referensi](TOPAZ.md#overlay-sm5602) dan belum diperiksa pada unit fisik.

### Jalur pengendali

[Pemeriksa](../scripts/validation/topaz_unit.py) menggunakan alamat MMIO pengendali dan alamat I²C karena nomor adaptor dapat berubah saat boot.

| Pengendali | Driver dan alamat I²C |
|---|---|
| QUP SE1 `0x04a84000` | `sm5602` di `0x71`, `bq2589x-1` di `0x6a`, `ln8000_charger` di `0x51`, `sc8551-charger` di `0x66`, `usb_type_c` di `0x4e`, `fsa4480-driver` di `0x42` dan `aw87xxx_pa` di `0x59`. |
| QUP SE2 `0x04a88000` | `fts_ts` di `0x38`. |
| QUP SE4 `0x04a90000` | `st21nfc` di `0x08`. |

SE1 juga memperlihatkan `ovti,wl2866d-i2c` di `0x28` dan `sipa` di `0x2b`. Pemetaan platform mencakup TLMM `0x00400000`, GCC `0x01400000`, QUP `0x04ac0000`, DWC3 `0x04e00000`, DSI `0x05e94000`, TSENS `0x04410000` dan CPUFreq `0x0f521000`. Pertahankan SE4 untuk NFC dan hindari pemetaan UART pada jendela yang sama.

## Matriks driver

Uji manual run 52667701699 mencapai [antarmuka interaktif ORCA](INTEGRATION.md#build-gpio-dan-konsol-usb) pada Topaz dengan sentuhan dasar berfungsi. Respons masih lambat. Multitouch dan fungsi periferal lainnya belum terverifikasi. Kolom tengah menggabungkan observasi Android dan kandidat dari sumber. [Port Topaz dan Tapas](TOPAZ.md) mencatat komponen yang sudah dikompilasi.

Profil RAM yang sudah diuji berbeda dari profil kompilasi driver. Image fisik terakhir belum menyertakan pengukur SM5602, tombol PMIC, CPUFreq, radio, audio, kamera atau DRM MSM. Perbaikan berikutnya menambahkan jalur tombol PM6125 dan PHY USB upstream, dengan fungsi fisik yang masih perlu diuji. CDC ACM belum muncul pada pemeriksaan sesi ORCA. Driver yang lulus kompilasi pada profil lain belum otomatis tersedia di image fisik. Render Qt masih memakai CPU dan penerimaan kelancaran belum tercapai.

### Layar pengganti dan jalur grafis

Unit uji saat ini memakai panel IPS pengganti. Keterangan AMOLED dan mode 120 Hz dalam inventaris Android merupakan catatan konfigurasi pada saat pengambilan data. Identitas controller panel pengganti, mode aktual, scanout dan kendali backlight masih belum terverifikasi. Handoff ABL mempertahankan geometri 1080 × 2400 yang telah mencapai Beranda. Perubahan ini tidak mengirim perintah panel atau memaksakan mode 60/120 Hz.

[Port GPUCC Khaje](TOPAZ.md#gpu-dan-clock-khaje) menyediakan deskripsi clock, reset dan domain lokal untuk kompilasi. Jalur akselerasi masih memerlukan OPP, rail CX/MX, speedbin Khaje, IOMMU, firmware dan runtime Mesa yang sesuai. Driver GPUCC SM6115 memakai tipe PLL berbeda dari referensi Khaje. Penggantian nama compatible saja belum mencukupi. Driver CPUFreq upstream juga memerlukan penyesuaian binding domain dan batas LUT sesuai Khaje sebelum diaktifkan. Batas kebijakan yang terlihat di Android tidak menetapkan frekuensi CPU pada ORCA.

| Subsistem | Observasi dan kandidat | Bukti penerimaan pada ORCA |
|---|---|---|
| CPU, RAM dan clock | `gcc-khaje`, `pinctrl-khaje`, `qnoc-bengal`. | Cocokkan SoC dan DT, inti aktif, RAM, frekuensi dan kestabilan suhu. |
| Penyimpanan dan microSD | [QMP UFS Khaje](TOPAZ.md#penyimpanan-ufs-dan-regulator), `ufs_qcom` dan `sdhci-msm` berstatus `COMPILED`. | Deteksi media dan baca media uji dari initramfs tanpa menggunakan data pribadi. |
| USB-C | `usbpd`, `dwc3-msm`, PHY, `tcpc_rt1711h` dan FSA4480. | Periksa peran USB, deteksi kabel, jalur diagnostik awal dan pengisian aman. |
| Layar | AMOLED 6,67 inci. Dua [varian M7](TOPAZ.md#layar-dan-sentuhan) tersedia di sumber. Akses `panel_info` ditolak. | Konfirmasi panel, DSI, mode KMS, presentasi bingkai, peredupan dan siklus daya. |
| GPU | `msm_kgsl`, EGL Adreno, `a610_zap.mdt` dan `a630_sqe.fw`. | Verifikasi [ABI render](ARCHITECTURE.md#tampilan-dan-input), EGL/GLES, impor buffer dan presentasi. |
| Sentuhan | `fts_ts` pada SE2. Rentang mentah X 0 sampai 10799 dan Y 0 sampai 23999. | Identifikasi IC dan IRQ. Uji evdev, libinput, multitouch, orientasi dan koordinat tepi. |
| Baterai dan suhu | Android melaporkan Li-poly 5.000.000 µAh. SM5602, BQ2589x, LN8000, SC8551 dan TSENS perlu validasi terpisah. | Verifikasi `power_supply`, sensor suhu dan proteksi sebelum pengujian beban. |
| Daya dan tombol | `gpio-keys`, `qpnp_pon`, RTC PM6125 dan `qcom_lpm`. | Uji tombol, shutdown, reboot, arus diam dan beberapa siklus suspend/resume. |
| Wi-Fi | Android melaporkan `UMC` dan `bdm7eu.bin`. Modul `wlan` dan `icnss2` terdaftar. | Petakan radio dan kalibrasi. Uji nl80211, asosiasi, DHCP, DNS, transfer dan sambung ulang. |
| Bluetooth | Android menyediakan stack Bluetooth. Radio nonaktif saat observasi. Kandidat `btpower` dan firmware Bluetooth. | Verifikasi HCI, pemasangan aksesori, transfer dan sambung ulang. |
| Audio dan mikrofon | `bengal-idp-snd-card`, WCD937x, ADSP dan penguat AW87xxx. | Verifikasi ALSA, routing, batas aman penguat, pemutaran dan perekaman dengan izin. |
| LTE, telepon dan SMS | `ipa_clientsm`, `rmnet_core`, `qrtr-smd` dan layanan radio vendor. | Pisahkan hasil deteksi modem, registrasi, data, SMS, suara dan IMS. |
| Kamera dan lampu kilat | HAL mencantumkan tujuh perangkat kamera. Sumber memuat profil JN1 dan OV08D10. | Identifikasi sensor dan ISP. Uji aliran gambar, fokus, privasi dan batas suhu lampu. |
| Sensor dan lokasi | Android mencatat 34 sensor termasuk `bmi3x0`, `mmc56x3x` dan `tmd2755`. | Periksa jalur IIO atau DSP, satuan, orientasi, jarak, inframerah dan GNSS. |
| NFC | ST21 terikat pada SE4. Subtipe NCI belum diketahui. | Baca tag uji melalui NCI. Nilai secure element dan pembayaran secara terpisah. |
| Sidik jari | Kandidat FPC dan Goodix, dengan kemungkinan dependensi TEE. | Identifikasi sensor dan tinjau privasi sebelum pengujian biometrik. |

## Inventaris Linux

[Skrip inventaris](../system/hardware/inventory.sh) menghitung antarmuka sysfs untuk DRM, input, backlight, daya, audio, IIO dan NFC. Tanpa argumen, skrip membaca `/sys` pada sistem yang menjalankannya. Untuk [pengujian](../tests/unit/test_system.py), berikan jalur absolut ke direktori sysfs uji. Keluaran TSV hanya memuat kategori dan jumlah. Nilai nol berarti tidak ada entri yang cocok saat pengamatan. `UNKNOWN` berarti direktori tidak dapat diperiksa.

## Referensi perangkat

[Konfigurasi produk](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz/blob/ff21dea8318e41901157ddf0b84f13276fa4661d/device.mk), [fstab](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz/blob/ff21dea8318e41901157ddf0b84f13276fa4661d/rootdir/etc/fstab.qcom) dan [daftar komponen vendor](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz/blob/ff21dea8318e41901157ddf0b84f13276fa4661d/proprietary-files.txt) berasal dari [Xiaomi Topaz Dev](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz/tree/ff21dea8318e41901157ddf0b84f13276fa4661d). Repositori [kernel pendamping](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz-kernel/tree/87390d084636abd5ef6185a80cbd0ac8b445df27) mencatat modul [vendor_boot](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz-kernel/blob/87390d084636abd5ef6185a80cbd0ac8b445df27/modules/vendor_boot/modules.load), [vendor_dlkm](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz-kernel/blob/87390d084636abd5ef6185a80cbd0ac8b445df27/modules/vendor_dlkm/modules.load) dan [system_dlkm](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz-kernel/blob/87390d084636abd5ef6185a80cbd0ac8b445df27/modules/system_dlkm/modules.load). Tinjau [hak distribusi](NOTICE.md) sebelum menggunakan firmware, modul atau HAL. Simpan kalibrasi dan identitas radio di luar repositori.

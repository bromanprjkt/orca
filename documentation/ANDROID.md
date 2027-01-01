# Kompatibilitas Android

> Bagian yang menyebut shell Qt, APK atau perintah rakitan lama merupakan catatan sistem transisi. Implementasi itu sudah dikeluarkan dari main. Gunakan [build sumber](BUILD.md), [QEMU native](QEMU.md) dan [rencana migrasi](PLATFORM_MIGRATION.md) untuk alur aktif. Hasil terdahulu tetap berlaku pada revisi yang dicatat.

Integrasi Waydroid berstatus `BLOCKED`. Eksekusi APK pada ORCA berstatus `NOT_TESTED`. Sistem native harus dapat boot, menjalankan shell dan melakukan shutdown saat layanan Android dinonaktifkan.

## Pemasangan dari Berkas

Susun [profil aplikasi](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/documentation/SHELL.md#profil-aplikasi-arm64) dengan `--phone-apps --waydroid-tools`. Paket memuat alat Waydroid dan LXC. Image Android, inisialisasi container dan layanan otomatis tidak disertakan. Installer memerlukan proses shell non-root di Wayland, CLI dan sesi Android yang sudah disiapkan.

Buka **Berkas**, pilih satu berkas `.apk`, tinjau nama dan ukuran lalu konfirmasikan **Pasang APK**. [Pemeriksa berkas](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/ui/shell/Inventory.h) menolak symlink, berkas khusus, nama di luar folder, ukuran di atas 512 MiB dan awalan ZIP yang tidak cocok. Pemeriksaan ini tidak membuktikan integritas APK. Unduh aplikasi dari sumber tepercaya dan periksa tanda tangan paket.

[Peluncur](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/ui/shell/AppServices.h) mencocokkan UID, layar Wayland, status sesi dan container. Peluncur memeriksa ulang identitas berkas lalu meneruskan deskriptor terbuka ke `waydroid app install` tanpa shell perintah. Mengunci layar membatalkan pemeriksaan yang tertunda. Permintaan yang sudah diterima Android dapat terus diproses. Kode keluar nol hanya mencatat pengiriman permintaan. Uji lokal menggunakan CLI pengganti untuk memeriksa argumen dan pembacaan berkas. Konfirmasi pemasangan dan eksekusi tetap mengikuti kriteria penerimaan di bawah.

## Hasil pengujian Binder

[Uji IPC](../tests/arm64/binder.c) lulus pada dua boot profil [ORCA virt](INTEGRATION.md) dan pembanding Alpine LTS. Proses membuat namespace mount, IPC, PID dan jaringan, memasang [binderfs](https://docs.kernel.org/admin-guide/binderfs.html) privat dan meminta perangkat lewat `BINDER_CTL_ADD`. Dua proses bertukar permintaan dan balasan melalui `BINDER_WRITE_READ`. Mount tidak terlihat di namespace asal setelah uji selesai.

| Profil | Temuan | Implikasi |
|---|---|---|
| Linux ORCA `virt` | Binder dan binderfs aktif tanpa perangkat Android global. | IPC berstatus `EMULATOR_TESTED`. Sesi LXC dan aplikasi belum diuji. |
| Linux ORCA `topaz` dan `tapas` | Binder dan binderfs dikompilasi tanpa perangkat global. | Objek `COMPILED`. IPC fisik dan sesi container `NOT_TESTED`. |
| Zepharo R10 pada Android | Binder aktif. `PID_NS`, `USER_NS`, `SYSVIPC` dan `DEVTMPFS` nonaktif. | Isolasi PID dan kebutuhan awal Alpine belum terpenuhi. |
| Enam konfigurasi dasar Android | Binder, binderfs, namespaces dan cgroups aktif. `PID_NS=n`. | Evaluasi konfigurasi akhir setelah penerapan fragmen dan dependensi Kconfig. |

## Prasyarat container

[Pemeriksa konfigurasi](../scripts/validation/kernel_config.py) membaca [enam sumber terkunci](../device/xiaomi/redmi-note-12-4g/kernel/defconfigs.json) atau konfigurasi hasil build.

```sh
python3 -B scripts/validation/kernel_config.py --sources
python3 -B scripts/validation/kernel_config.py --config out/kernel/kernel.config
```

Kode 2 menunjukkan prasyarat Binder atau container yang dimatikan secara eksplisit. Kode 0 hanya berarti pemeriksa tidak menemukan penonaktifan eksplisit. Status `m` memerlukan pemeriksaan modul. `UNKNOWN` berarti opsi tidak tercantum. [LXC 7.0.0](https://github.com/lxc/lxc/blob/e4415af07e3ec291205bc828e2b4e8141f91a499/src/lxc/cmd/lxc-checkconfig.in) memerlukan namespace PID dan IPC. Periksa dependensi `IPC_NS` terhadap `SYSVIPC` atau `POSIX_MQUEUE` pada [MiCode](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/345999da0be9cd37afdf87b15449d30b585a7091/init/Kconfig) dan [TapasKitchen](https://github.com/TapasKitchen/kernel_common-android13-5.15-lts/blob/00c0734df8e5f973b4ae932ac40cfd80245ac9b0/init/Kconfig).

[Resep Alpine](https://github.com/alpinelinux/aports/blob/7078755e528144fd01701a8118488bf4e07066f5/community/waydroid/APKBUILD) menyediakan Waydroid 1.6.3-r0 dan integrasi OpenRC. Verifikasi dependensi Python, D-Bus, GObject, gbinder, LXC, FUSE dan loop pada musl. [Layanan](https://github.com/alpinelinux/aports/blob/7078755e528144fd01701a8118488bf4e07066f5/community/waydroid/waydroid-container.initd) memerlukan cgroups. [Driver](https://github.com/waydroid/waydroid/blob/5b7e2e71be3f6bfaaaab3b461251dacaf1ce4991/tools/helpers/drivers.py) mencari perangkat Binder, hwbinder dan vndbinder. [Integrasi LXC](https://github.com/waydroid/waydroid/blob/5b7e2e71be3f6bfaaaab3b461251dacaf1ce4991/tools/helpers/lxc.py) dapat menggunakan memfd jika ashmem tidak tersedia.

## Image ARM64

Tabel mencatat metadata yang diperiksa pada 27 Desember 2026. [Pengelola image](https://github.com/waydroid/waydroid/blob/5b7e2e71be3f6bfaaaab3b461251dacaf1ce4991/tools/helpers/images.py) membandingkan SHA-256 arsip dengan `id` penerbit. Pemeriksaan terbatas pada metadata. Kompatibilitas pasangan, hak distribusi, patch keamanan dan kebutuhan ruang setelah ekstraksi masih perlu diverifikasi.

| Sumber | Nama berkas menurut penerbit | Byte | `id` penerbit |
|---|---|---:|---|
| [System VANILLA](https://ota.waydro.id/system/lineage/waydroid_arm64/VANILLA.json) | `lineage-20.0-20260927-VANILLA-waydroid_arm64-system.zip` | 912.267.974 | `5fb8179ed4455f45919c5a2bfbfdd1591619295994ad321217f03bb1dcfc53a7` |
| [Vendor MAINLINE](https://ota.waydro.id/vendor/waydroid_arm64/MAINLINE.json) | `lineage-20.0-20261022-MAINLINE-waydroid_arm64-vendor.zip` | 147.676.229 | `89d5fb9a5c977adcc9fc7755483d3762c397b9c8579524f9d1df052b51c83fb3` |

## Kriteria penerimaan

Tinjau [konfigurasi LXC](https://github.com/waydroid/waydroid/blob/5b7e2e71be3f6bfaaaab3b461251dacaf1ce4991/data/configs/config_base) dan [jaringan](https://github.com/waydroid/waydroid/blob/5b7e2e71be3f6bfaaaab3b461251dacaf1ce4991/data/scripts/waydroid-net.sh) sebelum mengaktifkan layanan. Batasi capability, mount, pemetaan UID, akses GPU dan Binder, serta soket Wayland dan audio. Periksa seccomp dan penolakan izin. Setelah penghentian sesi, pastikan tidak ada proses, mount, rute atau aturan firewall tersisa. DNS, audio dan compositor native harus tetap berfungsi.

| Tahap | Bukti untuk satu versi APK, ABI dan pasangan image |
|---|---|
| 1. Instalasi | Paket muncul di inventaris dan dapat dihapus beserta data uji yang terisolasi. |
| 2. Eksekusi | Aplikasi berjalan, menghasilkan bingkai, merespons masukan dan berhenti dengan bersih. |
| 3. Layanan | Fokus jendela, siklus hidup, notifikasi, clipboard, berbagi berkas dan audio bekerja sesuai izin. |
| 4. Perangkat | Renderer, kamera, mikrofon, sensor, lokasi, DNS dan jaringan lulus uji terpisah. Catat dampak daya. |

Laporkan hanya fungsi yang benar-benar diuji. Dukungan GMS, atestasi, DRM dan kompatibilitas umum APK belum terbukti.

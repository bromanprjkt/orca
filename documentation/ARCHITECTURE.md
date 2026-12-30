# Arsitektur ORCA

ORCA menjalankan Linux ARM64 dengan userspace Alpine. Kernel menyediakan akses perangkat, penjadwalan, memori dan isolasi proses. BusyBox menjalankan PID 1, OpenRC mengatur layanan, dan apk mengelola paket. Klien Qt Quick menyediakan antarmuka pengguna.

## Profil eksekusi

| Lingkungan | Jalur eksekusi | Cakupan |
|---|---|---|
| QEMU user | Program ARM64, loader musl dan pustaka target pada kernel host | Uji program, transaksi apk dan klien Qt dengan Weston. |
| QEMU system `virt` | Image ORCA, initramfs Alpine, BusyBox init dan OpenRC | Boot penuh, driver virtio, layanan, diagnostik dan pratinjau linuxfb. |
| Topaz | Kernel ORCA dengan konfigurasi Khaje dan DTS uji | Kompilasi objek dan DTB. Integrasi bootloader dan periferal masih terbuka. |
| [Topaz userdebug](USERDEBUG.md) | Kernel ORCA, DTB firmware, rootfs ext4 pada UFS dan OpenRC | Pemeriksaan image lokal. Boot fisik dari UFS belum diuji. |

[Keputusan arsitektur](DECISIONS.md) mencatat batas setiap profil. [Spesifikasi teknis](TECHNICAL_SPECIFICATION.md) memetakan direktori dan format artefak.

## Init dan perangkat

[Inittab](../system/init/inittab) memanggil OpenRC untuk `sysinit`, `boot`, `default` dan `shutdown`. [Rootfs dasar](../build/rootfs/alpine.json) menjalankan `devfs` dan `sysfs` pada `sysinit`, `hostname` pada `boot` dan `killprocs` pada `shutdown`. Runlevel `default` awalnya kosong. Profil uji menambahkan layanan sesuai kebutuhan.

Pada Topaz, kernel memasang ext4 dan devtmpfs sebelum memulai `/sbin/orca-init`. PID 1 memeriksa jenis filesystem, perangkat blok dan partisi lalu menjalankan BusyBox init. Pada QEMU, initramfs menyediakan konsol dan node perangkat. [Kconfig](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/345999da0be9cd37afdf87b15449d30b585a7091/drivers/base/Kconfig) menjelaskan batas `DEVTMPFS_MOUNT` saat memakai initramfs. Periksa pemasangan devtmpfs sejak awal dan uji event sambung serta lepas setelah sistem aktif. [Skrip mdev Alpine](ALPINE_PACKAGES.md#isi-paket-dasar) memakai antarmuka hotplug yang bergantung pada [UEVENT_HELPER](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/345999da0be9cd37afdf87b15449d30b585a7091/kernel/sysctl.c). Aktivasi hotplug dan pemilihan pengelola perangkat produksi masih terbuka.

Gunakan sysfs, netlink, evdev, ALSA dan D-Bus sesuai kebutuhan. Bila compositor memerlukan udev dan pengelolaan seat, evaluasi eudev dan seatd. Hindari dua pengelola yang mengubah node perangkat yang sama.

## ABI dan kompilasi silang

Alat build berjalan pada x86_64. Header, objek awal, pustaka dan plugin target berasal dari sysroot `aarch64-linux-musl`. [Aturan kompilasi silang Qt](https://doc.qt.io/qt-6/cross-compiling-qt.html) mengharuskan alat host sesuai versi target. Periksa interpreter ELF, dependensi dan impor QML sebelum menjalankan klien. Pustaka host glibc dan HAL Android berbasis Bionic memakai ABI berbeda dari musl.

## Tampilan dan input

[Pratinjau QEMU](QEMU.md) menggunakan framebuffer virtio, tablet virtual dan rendering perangkat lunak. Pengujian Wayland memakai klien Qt dan Weston headless. Pada perangkat fisik, jalur yang perlu divalidasi adalah sebagai berikut.

```text
Layar sentuh → evdev → libinput → compositor → klien Qt Quick
Klien Qt Quick → buffer Wayland → compositor → DRM/KMS → panel
```

[Qt Wayland](https://doc.qt.io/qt-6/wayland-and-qt.html) memisahkan plugin klien dari compositor. [Mesa Alpine](https://github.com/alpinelinux/aports/blob/4948897631db1d0bc16932000e0a3c4eda7a99bc/main/mesa/APKBUILD) menyertakan Freedreno dengan backend `msm,virtio`. [Modul Android](https://github.com/xiaomi-topaz-dev/android_device_xiaomi_topaz-kernel/blob/87390d084636abd5ef6185a80cbd0ac8b445df27/modules/vendor_dlkm/modules.load) mencantumkan `msm_drm` dan `msm_kgsl`. Bila rendering hanya tersedia melalui KGSL, dukungan paket Mesa tersebut belum mencukupi.

Uji [DRM/KMS](https://docs.kernel.org/gpu/drm-kms.html), node render, ABI, format dan modifier DMA-BUF, sinkronisasi, GBM, EGL serta renderer aktif. Catat scanout panel, rendering perangkat lunak dan akselerasi GPU secara terpisah. [Katalog Adreno](https://github.com/torvalds/linux/blob/87b69755cfd30f028f8f8822a7f1ea88036f7d88/drivers/gpu/drm/msm/adreno/a6xx_catalog.c) mencantumkan A610 dengan catatan khusus speedbin Khaje.

### Pemilihan compositor

| Kandidat | Pertimbangan |
|---|---|
| [Weston](https://wayland.pages.freedesktop.org/weston/toc/running-weston.html) | Acuan untuk menguji akses seat, DRM/KMS dan [libinput](https://wayland.freedesktop.org/libinput/doc/latest/what-is-libinput.html) secara terpisah dari antarmuka Qt. |
| [wlroots](https://github.com/alpinelinux/aports/blob/6d0151845e85b8f94ce241e94250459f4a18f794/community/wlroots0.20/APKBUILD) | Menyediakan komponen untuk compositor khusus. Proyek perlu memelihara integrasi dan kebijakan jendela. |
| [Qt Wayland Compositor](https://doc.qt.io/qt-6/qtwaylandcompositor-index.html) | Memungkinkan integrasi QML. Tinjau beban rendering serta ketentuan lisensi modul compositor. |

Pemilihan produksi menunggu pengukuran latensi sentuhan, waktu antarbingkai, penggunaan memori, daya diam dan resume pada Topaz. [Layanan Android](ANDROID.md) tetap opsional dan terpisah dari sesi native.

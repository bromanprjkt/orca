# Paket Alpine Linux ARM64

[Manifes rootfs](../build/rootfs/alpine.json) menetapkan 22 paket dasar Alpine v3.25 untuk `aarch64`. [Manifes Qt](../build/qt/alpine.json) mengatur dependensi grafis secara terpisah. Gunakan kedua manifes tersebut untuk [build](BUILD.md). Tabel di bawah mencatat hasil pemeriksaan katalog pada 27 Desember 2026, termasuk kandidat yang belum diaktifkan.

## Pemilihan sistem dasar

[Arsip minirootfs 3.25.1](https://dl-cdn.alpinelinux.org/alpine/v3.25/releases/aarch64/latest-releases.yaml) berukuran 4.048.131 byte dengan [SHA-256 penerbit](https://dl-cdn.alpinelinux.org/alpine/v3.25/releases/aarch64/alpine-minirootfs-3.25.1-aarch64.tar.gz.sha256) `ec3045bc27d4fdb0a6f4405f7f8a71058477832225c03f853f062e949d442964`. BusyBox, apk dan loader musl memakai ELF64 little-endian AArch64. Basis data memuat 16 paket, termasuk musl 1.2.6-r7, BusyBox 1.38.0-r9 dan apk-tools 3.0.12-r0.

Arsip tersebut ditujukan untuk container dan chroot. [Inittab](https://github.com/alpinelinux/aports/blob/5b1304f9d08f9bd7f8780f7d0cf47f99518b6a65/main/alpine-baselayout/inittab) memanggil OpenRC, tetapi arsip tidak menyertakan paket OpenRC, executable `/sbin/openrc` atau direktori `/etc/runlevels`. ORCA merakit rootfs dari paket terpilih dan menetapkan layanan tiap runlevel secara eksplisit.

## Indeks paket

Hash berikut berlaku untuk berkas terkompresi pada tanggal pemeriksaan. Indeks dapat berubah saat paket baru diterbitkan.

| APKINDEX | Revisi indeks | SHA-256 |
|---|---|---|
| [main/aarch64](https://dl-cdn.alpinelinux.org/alpine/v3.25/main/aarch64/APKINDEX.tar.gz) | `v3.25.1-124-gbda7dadb872` | `1929289d35876080211d46da104843cbbf095e8bd9af84b9764e3f9e190b1da5` |
| [main/x86_64](https://dl-cdn.alpinelinux.org/alpine/v3.25/main/x86_64/APKINDEX.tar.gz) | `v3.25.1-124-gbda7dadb872` | `08967caab1901336c6c3378bb9130cb275f2bcebe99ba616685adef7dfd469da` |
| [community/aarch64](https://dl-cdn.alpinelinux.org/alpine/v3.25/community/aarch64/APKINDEX.tar.gz) | `v3.25.1-131-g62d3348bd86` | `08e32670ccb6402795e7273cc3dacd53b1fa06b5376e31fc1e6b8fb930332b52` |
| [community/x86_64](https://dl-cdn.alpinelinux.org/alpine/v3.25/community/x86_64/APKINDEX.tar.gz) | `v3.25.1-131-g62d3348bd86` | `73cc800aa68f9a3a0ed4ed2766be7d90a5c19dbd2acf5e2fbd33151767e01f1d` |

Kolom revisi merujuk ke commit resep `aports`. Sembilan paket Qt juga tersedia dalam indeks `community/x86_64` dengan versi dan revisi yang sama. Versi `musl` mengikuti [pembaruan 31 Desember 2026](INTEGRATION.md#dependensi-kompilasi-silang-topaz).

| Paket ARM64 | Versi Alpine | Repositori | Revisi resep |
|---|---|---|---|
| `alpine-base` | 3.25.1-r0 | main | [`23591324c1a3`](https://github.com/alpinelinux/aports/blob/23591324c1a3658d08c79dbf8ddda4dec89627a4/main/alpine-base/APKBUILD) |
| `alpine-baselayout` | 3.8.0-r0 | main | [`5b1304f9d08f`](https://github.com/alpinelinux/aports/blob/5b1304f9d08f9bd7f8780f7d0cf47f99518b6a65/main/alpine-baselayout/APKBUILD) |
| `alpine-keys` | 2.6-r0 | main | [`b9f23becced4`](https://github.com/alpinelinux/aports/blob/b9f23becced4d7b3ccc0fa0f28530243ccd314a0/main/alpine-keys/APKBUILD) |
| `apk-tools` | 3.0.15-r0 | main | [`1ab06b81452f`](https://github.com/alpinelinux/aports/blob/1ab06b81452f9ddca1beed16552c2244afe2fac1/main/apk-tools/APKBUILD) |
| `busybox`, `busybox-openrc` | 1.38.0-r13 | main | [`4d62dac8d4f4`](https://github.com/alpinelinux/aports/blob/4d62dac8d4f41291a4424ce7bc29773a53d72336/main/busybox/APKBUILD) |
| `dbus` | 1.16.6-r0 | main | [`19c6067a3b54`](https://github.com/alpinelinux/aports/blob/19c6067a3b54b9859e1fd782a265a12d8e74f037/main/dbus/APKBUILD) |
| `dnsmasq` | 2.93-r0 | main | [`94f55ddec206`](https://github.com/alpinelinux/aports/blob/94f55ddec206a0269ec324d3907e1de8b514ab22/main/dnsmasq/APKBUILD) |
| `eudev` | 3.2.15-r1 | main | [`0a6c89a0bf3f`](https://github.com/alpinelinux/aports/blob/0a6c89a0bf3ff60d301007f1ad7366d985da3283/main/eudev/APKBUILD) |
| `iptables` | 1.8.13-r0 | main | [`8848fb97f5ec`](https://github.com/alpinelinux/aports/blob/8848fb97f5ec1aa887b836cf412d88eaabe312b6/main/iptables/APKBUILD) |
| `kmod` | 34.4-r0 | main | [`a535a9c07f31`](https://github.com/alpinelinux/aports/blob/a535a9c07f310bf25aef7f958c0d334b648263eb/main/kmod/APKBUILD) |
| `libdrm` | 2.4.134-r0 | main | [`2015800769b7`](https://github.com/alpinelinux/aports/blob/2015800769b781bef45917b668d10bffe2ac538f/main/libdrm/APKBUILD) |
| `lxc`, `lxc-openrc` | 7.0.0-r1 | main | [`bda7dadb8723`](https://github.com/alpinelinux/aports/blob/bda7dadb872359749036d5f42106dd9c9d1d886d/main/lxc/APKBUILD) |
| `mesa-dri-gallium`, `mesa-egl`, `mesa-gbm`, `mesa-gles` | 26.3.2-r0 | main | [`4948897631db`](https://github.com/alpinelinux/aports/blob/4948897631db1d0bc16932000e0a3c4eda7a99bc/main/mesa/APKBUILD) |
| `musl` | 1.2.6-r9 | main | [`f38c79623bca`](https://github.com/alpinelinux/aports/blob/f38c79623bcab99467ca6e99bc76a85f6bdd0ba7/main/musl/APKBUILD) |
| `nftables` | 1.1.7-r1 | main | [`174f6ef6c740`](https://github.com/alpinelinux/aports/blob/174f6ef6c7401e77351c7b14e556a9513876403e/main/nftables/APKBUILD) |
| `openrc` | 0.64.3-r1 | main | [`d67735c2209c`](https://github.com/alpinelinux/aports/blob/d67735c2209c102fc1c6b0695f6f35b3646a6fbf/main/openrc/APKBUILD) |
| `py3-dbus` | 1.4.0-r1 | main | [`8cf4104b8b28`](https://github.com/alpinelinux/aports/blob/8cf4104b8b283cd19d0b5dafaa5f191051acef6b/main/py3-dbus/APKBUILD) |
| `py3-gobject3` | 3.58.1-r0 | main | [`6497aa90f4ab`](https://github.com/alpinelinux/aports/blob/6497aa90f4ab609a8d7f3b6ea8ab81718975b3c6/main/py3-gobject3/APKBUILD) |
| `python3` | 3.14.11-r0 | main | [`30e4c1c62605`](https://github.com/alpinelinux/aports/blob/30e4c1c626052d2b05c8db4e5f6b56cb00a5bcd3/main/python3/APKBUILD) |
| `wayland` | 1.26.0-r0 | main | [`13b755bcd1f1`](https://github.com/alpinelinux/aports/blob/13b755bcd1f1ee9fc241c6e02d7ea22519ea7729/main/wayland/APKBUILD) |
| `gbinder-python` | 1.3.1-r1 | community | [`f160252d6967`](https://github.com/alpinelinux/aports/blob/f160252d6967c7e7e3c1c4b443cbb923ec187ad1/community/gbinder-python/APKBUILD) |
| `libgbinder` | 1.1.56-r0 | community | [`68d331e89f82`](https://github.com/alpinelinux/aports/blob/68d331e89f8297e6ee15dc384de2570803ef6cd7/community/libgbinder/APKBUILD) |
| `libinput` | 1.32.0-r0 | community | [`465ef3d83072`](https://github.com/alpinelinux/aports/blob/465ef3d8307203fa3762b0871478ce2d702937a4/community/libinput/APKBUILD) |
| `libseat`, `seatd` | 0.9.3-r1 | community | [`d266f30be9d5`](https://github.com/alpinelinux/aports/blob/d266f30be9d5c0e2d291e63f6458ce93128864a7/community/seatd/APKBUILD) |
| `py3-pyclip` | 0.7.0-r3 | community | [`ae42ece561ac`](https://github.com/alpinelinux/aports/blob/ae42ece561acdde906c1978080ca55d656ee2b5b/community/py3-pyclip/APKBUILD) |
| `qt6-qtbase`, `qt6-qtbase-dev`, `qt6-qtbase-wayland` | 6.12.1-r0 | community | [`dc470b1c8837`](https://github.com/alpinelinux/aports/blob/dc470b1c8837558f4b746a387eda619fa409f433/community/qt6-qtbase/APKBUILD) |
| `qt6-qtdeclarative`, `qt6-qtdeclarative-dev` | 6.12.1-r0 | community | [`dc470b1c8837`](https://github.com/alpinelinux/aports/blob/dc470b1c8837558f4b746a387eda619fa409f433/community/qt6-qtdeclarative/APKBUILD) |
| `qt6-qtshadertools`, `qt6-qtshadertools-dev` | 6.12.1-r0 | community | [`dc470b1c8837`](https://github.com/alpinelinux/aports/blob/dc470b1c8837558f4b746a387eda619fa409f433/community/qt6-qtshadertools/APKBUILD) |
| `qt6-qtwayland`, `qt6-qtwayland-dev` | 6.12.1-r0 | community | [`dc470b1c8837`](https://github.com/alpinelinux/aports/blob/dc470b1c8837558f4b746a387eda619fa409f433/community/qt6-qtwayland/APKBUILD) |
| `waydroid`, `waydroid-nftrules`, `waydroid-openrc` | 1.6.3-r0 | community | [`7078755e5281`](https://github.com/alpinelinux/aports/blob/7078755e528144fd01701a8118488bf4e07066f5/community/waydroid/APKBUILD) |
| `weston` | 16.0.0-r0 | community | [`8da0699642e6`](https://github.com/alpinelinux/aports/blob/8da0699642e63156a96bba0e41c076aa60d5de53/community/weston/APKBUILD) |
| `wlroots0.20` | 0.20.2-r1 | community | [`6d0151845e85`](https://github.com/alpinelinux/aports/blob/6d0151845e85b8f94ce241e94250459f4a18f794/community/wlroots0.20/APKBUILD) |

## Isi paket dasar

Empat arsip dari `main/aarch64` diperiksa tanpa menjalankan skrip instalasi. Ukuran setiap berkas cocok dengan metadata indeks.

| Arsip Alpine | SHA-256 | Isi yang diperiksa |
|---|---|---|
| [openrc-0.64.3-r1.apk](https://dl-cdn.alpinelinux.org/alpine/v3.25/main/aarch64/openrc-0.64.3-r1.apk) | `1c222aa24ba5dc8b6402c63621205f18d97294e6fea35205fb9720b0febf3266` | ELF `/sbin/openrc` AArch64, direktori runlevel dan skrip `devfs`, `sysfs`, `modules`, `cgroups`. |
| [busybox-mdev-openrc-1.38.0-r13.apk](https://dl-cdn.alpinelinux.org/alpine/v3.25/main/aarch64/busybox-mdev-openrc-1.38.0-r13.apk) | `92376aeb1caa8e10faeb0a5ca7d39507373d75d89f993856e76c6ae94d49a9de` | Skrip `/etc/init.d/mdev` memerlukan `sysfs` dan `dev-mount`. |
| [musl-dev-1.2.6-r9.apk](https://dl-cdn.alpinelinux.org/alpine/v3.25/main/aarch64/musl-dev-1.2.6-r9.apk) | `27fa499db0309fe7e44be2e60491fcd70b4011b52c4ec3dc92714c7e043c511c` | Header `stdio.h`, `libc.so`, `crt1.o` dan `Scrt1.o`. Kedua objek awal adalah ELF AArch64. |
| [busybox-openrc-1.38.0-r13.apk](https://dl-cdn.alpinelinux.org/alpine/v3.25/main/aarch64/busybox-openrc-1.38.0-r13.apk) | `2f8b39350c0eb698093d70e5d60d994e14c1469ca3b40f3a3b54322dd23902f3` | Tidak memuat `/etc/init.d/mdev`. Skrip itu berada di subpaket tersendiri. |

Paket OpenRC menyediakan direktori runlevel. Perakit menambahkan tautan layanan. [Pengelolaan perangkat](ARCHITECTURE.md) perlu memperhitungkan ketersediaan devtmpfs dan dukungan hotplug sebelum mengaktifkan mdev.

## Kompilasi silang

[Toolchain](../build/toolchain/arm64-musl.json) memisahkan executable host dari header, objek awal dan loader target. `musl-dev` harus sesuai dengan versi musl dalam sysroot. Periksa target dan jalur pencarian sesuai [panduan Clang](https://clang.llvm.org/docs/CrossCompilation.html). Verifikasi ELF dan dependensinya sebelum menjalankan uji ARM64.

## Alat Qt dan kebutuhan ruang

Lokasi alat pada paket Alpine x86_64 berikut berguna untuk memeriksa versi dan pencarian executable saat kompilasi silang.

| Paket host | Direktori | Alat |
|---|---|---|
| `qt6-qtbase` | `/usr/lib/qt6/libexec` | `moc`, `rcc` |
| `qt6-qtdeclarative` | `/usr/lib/qt6/libexec` | `qmlcachegen`, `qmltyperegistrar`, `qmlimportscanner` |
| `qt6-qtshadertools` | `/usr/lib/qt6/bin` | `qsb` |

Subtotal berikut berasal dari ukuran arsip dan ukuran terpasang di indeks. Perhitungannya belum mencakup seluruh dependensi transitif, cache atau direktori sementara.

| Cakupan | Arsip, byte | Terpasang, byte |
|---|---:|---:|
| Sembilan paket x86_64 | 734.974.976 | 1.512.601.268 |
| Sembilan paket aarch64 | 728.126.619 | 2.766.455.593 |
| Hanya tiga paket host yang memuat enam alat di atas | 30.287.120 | 94.975.823 |

Paket `qt6-qtdeclarative-dev` [host](https://pkgs.alpinelinux.org/package/v3.25/community/x86_64/qt6-qtdeclarative-dev) dan [target](https://pkgs.alpinelinux.org/package/v3.25/community/aarch64/qt6-qtdeclarative-dev) masing-masing melebihi 650 MiB dalam bentuk terkompresi. Pisahkan alat host, sysroot pengembangan dan runtime agar artefak uji tetap kecil. Periksa [kebijakan dukungan Alpine](https://alpinelinux.org/releases/) saat mengganti cabang atau memperbarui paket `community`. Hindari mencampur paket stabil dan `edge`.

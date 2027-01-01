# Asal dan lisensi komponen

## Bootstrap platform native

[Profil sumber ORCA](../build/native/source-base.json) memakai Buildroot 2026.11 sebagai alat build berlisensi GPL-2.0-or-later. Arsip terkunci mencakup resep, hash sumber serta lisensi masing-masing komponen. Target konsol membangun compiler dan userspace dari sumber dengan external tree ORCA, tanpa paket target Alpine. OpenRC 0.64.3 berlisensi BSD-2-Clause dikunci terpisah. Patch sysctl BusyBox disalin utuh dari paket OpenRC dalam arsip Buildroot tersebut dengan identitas pembuat dan riwayat patch dipertahankan.

Manifes Core memakai `NOASSERTION` karena lisensi umum userspace ORCA belum ditetapkan. Penambahan API C dan alat telemetri tidak mengubah lisensi proyek secara keseluruhan. Paket sumber, teks lisensi dan kewajiban distribusi perlu ditinjau sebelum rilis. Verifikasi signature rilis Buildroot mengikat daftar checksum bertanda tangan, kemudian SHA-256 arsip dicocokkan secara terpisah. Pemeriksaan ini tidak memakai kebijakan tanda tangan update ORCA sebagai pengganti.

## Compositor Wayland userdebug

Pengembangan sesi Wayland memakai Qt Wayland Compositor dengan API XDG Shell dan integrasi Qt Quick. Modul tersebut tersedia menurut GPLv3 atau lisensi komersial Qt. Pemakaian paket sumber terbuka pada image laboratorium memerlukan pemenuhan ketentuan GPLv3 saat hasil didistribusikan. Ketentuan ini berlaku pada modul dan hasil gabungan yang terkait sesuai lisensinya. Penetapan lisensi umum sumber ORCA tetap terbuka dan tidak berubah melalui pemilihan komponen ini.

Firefox memakai ketentuan MPL-2.0 serta lisensi dependensinya yang dicatat dalam manifes paket. Sandbox browser tetap diperlukan. Ketersediaan paket dan kelulusan kompilasi tidak membuktikan kompatibilitas browser atau keamanan penguncian sesi pada Topaz.

## Kernel Linux

[Manifes kernel](../build/kernel/linux.json) mengunci Linux 7.3.11, revisi sumber, arsip dan hash. [Teks GPL versi 2](../LICENSES/GPL-2.0) berasal dari `LICENSES/preferred/GPL-2.0` dalam arsip Linux yang diperiksa. SHA-256 salinan tersebut adalah `8780e78a1a737e127f25a65f6d95269bffd36158dc261114de7859b490bfc5aa`.

Bagian port kernel, header, DTS dan pengujian dekoder SM5602 yang bertanda `GPL-2.0-only` mengikuti lisensi tersebut. [Sumber Xiaomi](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/tree/345999da0be9cd37afdf87b15449d30b585a7091) menjadi acuan pinctrl Khaje, clock QUPv3 dan pengukur baterai. Berkas clock mempertahankan pemberitahuan hak cipta Qualcomm. Proses build mengambil pinctrl dari sumber yang dikunci.

[Port GPUCC Khaje](../device/xiaomi/redmi-note-12-4g/kernel/drivers/clk/qcom/gpucc-khaje.c) menyesuaikan deskripsi register GPL-2.0-only Xiaomi ke API clock upstream. Domain CX/GX menggunakan register yang cocok dengan referensi perangkat dan struktur dari driver SM6115 dalam sumber Linux terkunci. Pemberitahuan Qualcomm, The Linux Foundation dan Linaro dipertahankan. [Manifes kernel](../build/kernel/linux.json) mencatat hash sumber driver, header dan referensi domain. Perubahan ini tidak menambahkan firmware GPU, shader ZAP atau kalibrasi perangkat.

[Driver interconnect Khaje](../device/xiaomi/redmi-note-12-4g/kernel/drivers/interconnect/qcom/khaje.c) mengadaptasi topologi Bengal untuk UFS dan TCU dari sumber Xiaomi berlisensi GPL-2.0-only. [Manifes kernel](../build/kernel/linux.json) mencatat revisi, checksum `bengal.c`, `rpm-ids.h` dan `qcom,bengal.h` serta hasil penerapan patch Linux. Pemberitahuan hak cipta The Linux Foundation dan Qualcomm Innovation Center dipertahankan.

[Patch SMMU Topaz](../build/kernel/topaz-smmu.patch) dan [pemilihan entri layar](../device/xiaomi/redmi-note-12-4g/kernel/drivers/iommu/arm/arm-smmu/topaz-smmu.h) memakai GPL-2.0-only. Implementasi mengacu pada `arm_smmu_handoff_cbs()` di kernel Xiaomi. Bagian `topaz_smmu` dalam manifes kernel mencatat hash referensi, sumber Linux dan hasil penerapan patch. [Perbandingan driver penyimpanan](TOPAZ.md#perbandingan-jalur-io-dengan-kernel-android) memakai kode sumber publik untuk memeriksa alur I/O tanpa menyertakan biner Android.

Driver dan pengujian FTS Topaz memakai GPL-2.0-only. [Manifes kernel](../build/kernel/linux.json) mencatat revisi dan SHA-256 referensi protokol sentuh serta tata letak framebuffer. Berkas acuan dipakai untuk membandingkan data perangkat. Build tidak mengambil patch komunitas atau firmware sentuh.

[Manifes referensi perangkat](../device/xiaomi/redmi-note-12-4g/kernel/sources.json) mencatat bahan pembandingan. Repositori tidak menyertakan tabel perintah panel, firmware, modul biner Android atau isi partisi.

[Adaptor suhu PM6125](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-pmic-fdt.h) memakai GPL-2.0-only. Resource ADC5, alarm termal dan kanal die mengacu pada `qcom/pm6125.dtsi` dari revisi devicetree yang dikunci dalam bagian `topaz_input.key_reference_sha256` manifes kernel. Adaptor tidak membawa data kalibrasi unit atau mengatur batas arus pengisian.

## Probe boot Topaz

Sumber di `device/xiaomi/redmi-note-12-4g/boot/probe/`, termasuk font bitmap kecilnya, ditulis untuk ORCA dengan GPL-2.0-only. Probe membandingkan hasil dengan validator framebuffer kernel yang berlisensi sama. Alur shim komunitas digunakan sebagai referensi arsitektur. Kode pemuat, XNU dan penulisan UFS dari referensi tersebut tidak masuk ke probe.

[Manifes probe](../build/kernel/topaz-probe.json) mengunci sumber libfdt dari Linux 7.3.11. Probe memilih BSD-2-Clause dari lisensi ganda libfdt. [Teks lisensi](../LICENSES/BSD-2-Clause) berasal dari arsip sumber yang sama. Paket build menyertakan GPL versi 2 serta pemberitahuan hak cipta dan BSD-2-Clause untuk libfdt. Header freestanding hanya menyediakan deklarasi operasi byte yang diimplementasikan probe. Tidak ada allocator atau libc hosted di dalam image.

## Userspace dan alat uji

[Daemon diagnostik USB ORCA](../system/debug/usb-debug.c) ditulis untuk protokol ORCA dengan penanda SPDX MIT dan hanya memakai antarmuka libc serta Linux standar. Komponen ini tidak mengambil kode ADB atau daemon Android. Ketentuan ini berlaku pada sumber daemon tersebut. Lisensi komponen lain tetap mengikuti pemberitahuannya masing-masing.

Perakitan [rootfs ext4 Topaz](USERDEBUG.md) memakai `mke2fs`, `debugfs` dan `e2fsck` dari e2fsprogs pada host. Alat tersebut hanya digunakan selama perakitan dan verifikasi. Perakit tidak menyertakan binari host ke dalam image.

[Paket Alpine](../build/rootfs/alpine.json), [Qt](../build/qt/alpine.json), [aplikasi ponsel](../build/qt/phone.json), [alat Waydroid](../build/qt/waydroid.json), [alat kompilasi](../build/toolchain/arm64-musl.json) dan [QEMU](../tests/boot/qemu-linux.json) memiliki ketentuan masing-masing. Periksa lisensi tiap paket dan materi sumber yang perlu disertakan sebelum mendistribusikan hasil build.

Lisensi umum untuk bagian ORCA lainnya masih perlu ditetapkan sebelum [rilis](RELEASE.md). Paket pratinjau lokal dan cache unduhan berada di luar distribusi sumber.

[Alat verifikasi metadata lab](../build/security/openssl.json) mengunci OpenSSL 3.5.10 x86_64 dengan lisensi Apache-2.0 serta loader musl dengan lisensi MIT dari paket Alpine resmi. Penyiap hanya memakai executable dan pustaka terpilih dalam direktori privat host. Paket, ELF dan sumber resep aports dicatat beserta checksum. Alat ini tidak ditambahkan ke image ponsel. Bootstrap memakai apk statis terkunci yang lisensinya tercatat pada manifes rootfs. Tinjau kewajiban lisensi dan penyediaan sumber sebelum mendistribusikan bundel host tersebut.

## Layanan perangkat Topaz

Port MDT64, adaptor radio, adaptor GPR serta descriptor ADSP memakai GPL-2.0-only. [Manifes kernel](../build/kernel/linux.json) mencatat revisi, hash referensi dan hash hasil patch. Header indeks domain audio menyediakan pilihan GPL-2.0-only atau BSD-2-Clause. Firmware modem tetap berasal dari partisi perangkat baca saja dan tidak dimasukkan ke repositori maupun artefak CI.

[Manifes paket grafis](../build/rootfs/topaz-mobile.json) mencatat versi, repositori, commit aports, SHA-256 dan lisensi tiap paket Alpine ARM64 tambahan. Alamat mirror serta kunci verifikasi mengikuti [manifes dasar](../build/rootfs/alpine.json). Tinjau kewajiban tiap paket sebelum redistribusi. Image tidak menyertakan firmware radio, ZAP, templat biometrik atau data kalibrasi perangkat.

[Monitor BQ2589x](../device/xiaomi/redmi-note-12-4g/kernel/drivers/power/supply/topaz_bq2589x.c) memakai GPL-2.0-only. Definisi bidang register mengacu pada `drivers/power/supply/bq25890_charger.c` dalam [revisi Linux yang dikunci](../build/kernel/linux.json).

## Port GPU dan PHY Khaje

Patch katalog A6xx mempertahankan lisensi GPL-2.0-only Linux. ID chip dan speedbin memakai referensi GPU SM6225 dari repositori devicetree dan modul yang dikunci pada manifes kernel. Port RPM menggunakan resource PM6125 yang dicatat dalam sumber tersebut. Header indeks power domain tersedia dengan pilihan GPL-2.0-only atau BSD-2-Clause.

Port PHY memakai alur driver Femto upstream dan referensi Xiaomi berlisensi GPL-2.0-only. Dekoder tuning hanya menerima tuple register yang dibatasi dan tidak menyertakan firmware atau data kalibrasi unit.

Profil grafis mengambil `qcom/a630_sqe.fw` tanpa modifikasi dari revisi linux-firmware yang dikunci dalam [manifes firmware](../build/firmware/topaz.json). Berkas berukuran 34.188 byte tersebut memakai ketentuan [LICENSE.qcom](../LICENSES/qcom-firmware-license.txt). [NOTICE.qcom](../LICENSES/qcom-firmware-notice.txt) menyertai salinannya di `/usr/share/licenses/orca-firmware`. Ketentuan membatasi penggunaan pada chipset Qualcomm dan mengharuskan pemberitahuan tetap disertakan. Build memeriksa checksum firmware serta kedua pemberitahuan sebelum perakitan dan setelah transfer ext4.

Shader ZAP tidak didistribusikan. [Layanan firmware perangkat](../system/userdebug/device-firmware.sh) mencari shader pada partisi modem FAT atau vendor Android yang sudah ada. Seluruh pemasangan memakai mode baca saja. Pemetaan vendor memakai dm-linear baca saja dari metadata super yang diperiksa liblp. Mount ext4 menonaktifkan pemulihan jurnal. Layanan tidak menyalin isi partisi, tidak mengekspor biner melalui USB dan tidak mengubah firmware. Autentikasi shader oleh firmware aman tetap berlaku. Firmware OEM atau board lain tidak dipakai sebagai pengganti.

[Manifes alat sistem berkas](../build/firmware/filesystem-tools.json) mengunci dua executable ARM64, lpdump dan dmsetup, beserta seluruh pustaka dinamis yang diperlukan dari APK Alpine bertanda tangan. Tidak ada layanan Android, ADB, interpreter Python atau skrip pemasang paket dalam pilihan ini. Paket asal, lisensi, commit resep aports, hash arsip dan hash setiap ELF dicatat. Teks lisensi, termasuk [Apache-2.0](../LICENSES/firmware-tools/Apache-2.0.txt), dan alamat sumber paket disertakan pada direktori privat alat di image. Ekspresi lisensi paket Alpine dipertahankan. Ketentuan runtime GCC juga dicatat sebagai GPL-3.0-or-later dengan GCC-exception-3.1. Distribusi rilis tetap memerlukan penyediaan sumber yang sesuai ketentuan setiap komponen.

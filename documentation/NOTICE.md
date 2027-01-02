# Asal dan lisensi komponen

## Bootstrap platform native

[Profil sumber ORCA](../build/native/source-base.json) memakai Buildroot 2026.11 sebagai alat build berlisensi GPL-2.0-or-later. Arsip terkunci mencakup resep, hash sumber serta lisensi masing-masing komponen. Target konsol membangun compiler C/C++, musl, BusyBox, OpenRC dan kode ORCA dari sumber dengan external tree ORCA. Bootstrap Rust dijelaskan terpisah di bawah. OpenRC 0.64.3 berlisensi BSD-2-Clause dikunci terpisah. Patch sysctl BusyBox disalin utuh dari paket OpenRC dalam arsip Buildroot tersebut dengan identitas pembuat dan riwayat patch dipertahankan.

Manifes Core memakai `NOASSERTION` karena lisensi umum userspace ORCA belum ditetapkan. Penambahan API C dan alat telemetri tidak mengubah lisensi proyek secara keseluruhan. Paket sumber, teks lisensi dan kewajiban distribusi perlu ditinjau sebelum rilis. Verifikasi signature rilis Buildroot mengikat daftar checksum bertanda tangan, kemudian SHA-256 arsip dicocokkan secara terpisah. Pemeriksaan ini tidak memakai kebijakan tanda tangan update ORCA sebagai pengganti.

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

Sistem dasar main membangun compiler C/C++ target, musl, BusyBox, OpenRC serta kode ORCA dari sumber melalui [resep native](../build/native/source-base.json). Buildroot menyediakan resep dan hash sumber. Inventaris legal-info, arsip sumber, patch dan sumber ORCA disertakan dalam licenses.tar. Paket dengan lisensi umum ORCA yang belum dipilih diberi NOASSERTION dan tidak dinyatakan siap distribusi.

[Bootstrap Rust](../build/toolchain/rust.json) memakai compiler host dan standard library ARM64 musl dari arsip biner resmi Rust. Versi dan digest cocok dengan resep rust/rust-bin dalam Buildroot terkunci. Rust memakai pilihan lisensi Apache-2.0 atau MIT. Lisensi komponen lain dalam distribusi toolchain tetap berlaku. Profil ini tidak membangun ulang compiler Rust atau standard library target. Core serta runtime ORCA dikompilasi dari sumber tanpa crate eksternal.

[Alat host](../build/native/host-tools.json) membangun OpenSSL 3.5.10 dengan lisensi Apache-2.0 serta QEMU 11.0.0 dan dependensinya dari sumber. Sumber dependensi serta lisensinya mengikuti arsip Buildroot terkunci. Bundel tersebut dipakai privat di runner dan tidak menjadi payload ARM64.

Daemon diagnostik USB ORCA dalam system/debug ditulis dengan penanda SPDX MIT dan antarmuka Linux standar. Ia tidak menyediakan shell atau layanan ADB. Sumber driver serta referensi firmware tetap memiliki ketentuan masing-masing.

## Layanan perangkat Topaz

Port MDT64, adaptor radio, adaptor GPR serta descriptor ADSP memakai GPL-2.0-only. Validator radio-mdt-validate pada profil native memakai lisensi yang sama. Resep mencatat lisensinya dan menyertakan teks GPL versi 2 serta sumber validator dan header MDT64 dalam inventaris legal. Lisensi umum userspace ORCA tetap belum ditetapkan. [Manifes kernel](../build/kernel/linux.json) mencatat revisi, hash referensi dan hash hasil patch. Header indeks domain audio menyediakan pilihan GPL-2.0-only atau BSD-2-Clause. Firmware modem tetap berasal dari partisi perangkat baca saja dan tidak dimasukkan ke repositori maupun artefak CI.

Paket grafis dari sistem transisi telah dikeluarkan dari main. Asal, lisensi dan bukti distribusi sebelumnya tetap disimpan pada revisi yang menghasilkan artefak tersebut.

[Monitor BQ2589x](../device/xiaomi/redmi-note-12-4g/kernel/drivers/power/supply/topaz_bq2589x.c) memakai GPL-2.0-only. Definisi bidang register mengacu pada `drivers/power/supply/bq25890_charger.c` dalam [revisi Linux yang dikunci](../build/kernel/linux.json).

## Port GPU dan PHY Khaje

Patch katalog A6xx mempertahankan lisensi GPL-2.0-only Linux. ID chip dan speedbin memakai referensi GPU SM6225 dari repositori devicetree dan modul yang dikunci pada manifes kernel. Port RPM menggunakan resource PM6125 yang dicatat dalam sumber tersebut. Header indeks power domain tersedia dengan pilihan GPL-2.0-only atau BSD-2-Clause.

Port PHY memakai alur driver Femto upstream dan referensi Xiaomi berlisensi GPL-2.0-only. Dekoder tuning hanya menerima tuple register yang dibatasi dan tidak menyertakan firmware atau data kalibrasi unit.

Profil grafis mengambil `qcom/a630_sqe.fw` tanpa modifikasi dari revisi linux-firmware yang dikunci dalam [manifes firmware](../build/firmware/topaz.json). Berkas berukuran 34.188 byte tersebut memakai ketentuan [LICENSE.qcom](../LICENSES/qcom-firmware-license.txt). [NOTICE.qcom](../LICENSES/qcom-firmware-notice.txt) menyertai salinannya di `/usr/share/licenses/orca-firmware`. Ketentuan membatasi penggunaan pada chipset Qualcomm dan mengharuskan pemberitahuan tetap disertakan. Build memeriksa checksum firmware serta kedua pemberitahuan sebelum perakitan dan setelah transfer ext4.

Shader ZAP tidak didistribusikan. [Layanan firmware perangkat](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/system/userdebug/device-firmware.sh) mencari shader pada partisi modem FAT atau vendor Android yang sudah ada. Seluruh pemasangan memakai mode baca saja. Pemetaan vendor memakai dm-linear baca saja dari metadata super yang diperiksa liblp. Mount ext4 menonaktifkan pemulihan jurnal. Layanan tidak menyalin isi partisi, tidak mengekspor biner melalui USB dan tidak mengubah firmware. Autentikasi shader oleh firmware aman tetap berlaku. Firmware OEM atau board lain tidak dipakai sebagai pengganti.

Profil native membangun dmsetup dari sumber dan memakai parser metadata vendor terbatas untuk pemetaan baca saja. Penemuan ZAP dan worker modem hanya mengekspos berkas milik perangkat melalui mount baca saja. Alat lpdump tidak disertakan. Firmware modem OEM serta ZAP tidak disertakan dalam rootfs native. Header, driver serta referensi berlisensi GPL tetap dipertahankan.

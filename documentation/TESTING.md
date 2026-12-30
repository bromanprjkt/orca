# Pengujian dan kriteria penerimaan

Setiap hasil menyebutkan target, revisi sumber, versi alat, konfigurasi dan jenis uji. [Laporan integrasi](INTEGRATION.md) memisahkan hasil kompilasi, emulasi dan observasi perangkat.

## Status

Laporkan satu status implementasi dan satu status verifikasi untuk setiap fungsi. Gunakan `NOT_STARTED` saat pekerjaan belum dimulai, `IN_PROGRESS` selama pengembangan, `IMPLEMENTED` saat lingkup kode terpenuhi, atau `BLOCKED` bila suatu prasyarat menghalangi pekerjaan.

| Verifikasi | Bukti minimum |
|---|---|
| `NOT_TESTED` | Belum ada uji yang berlaku untuk target tersebut. |
| `COMPILED` | Kompilasi target berhasil dan keluaran sesuai format. |
| `UNIT_TESTED` | Uji fungsi atau modul terisolasi lulus. |
| `INTEGRATION_TESTED` | Interaksi antarkomponen memenuhi kontrak yang diuji. |
| `EMULATOR_TESTED` | Fungsi berjalan di lingkungan emulasi yang disebutkan. Bedakan QEMU user dan QEMU system. |
| `PHYSICAL_DEVICE_TESTED` | Uji dilakukan pada unit fisik yang teridentifikasi. Sertakan hasil lulus atau gagal. |
| `VERIFIED` | Seluruh kriteria penerimaan untuk fungsi dan target itu terpenuhi. |

Untuk riset perangkat, tandai sumber tertulis sebagai `VERIFIED_SOURCE`, pembacaan unit sebagai `OBSERVED_ON_DEVICE`, dan build dengan log serta artefak yang diperiksa sebagai `BUILD_VERIFIED`. Gunakan `PHYSICAL_DEVICE_VERIFIED` setelah uji fungsi fisik lulus. Bedakan dugaan `HYPOTHESIS`, kekurangan data `UNKNOWN` dan hambatan `BLOCKED`.

## Pemeriksaan dasar

```sh
python3 -B -m unittest discover -v -s tests/unit
actionlint .github/workflows/*.yml
shellcheck tests/boot/*.sh system/hardware/inventory.sh system/userland/*.sh
shellcheck -s sh scripts/validation/topaz_boot.sh
git diff --check
```

[Uji dokumentasi](../tests/unit/test_docs.py) memeriksa tujuan tautan relatif, judul bagian dan pasangan pagar blok kode. [Panduan build](BUILD.md) memuat pemeriksaan ELF dan rootfs. Verifikasi arsip asli sebelum menilai hasil uji negatif. Pertahankan log kegagalan saat ada perbedaan checksum atau konfigurasi.

## Antarmuka dan kegagalan boot

Siapkan [paket QEMU](QEMU.md#merakit-pratinjau). Gunakan direktori baru untuk tiap pengujian. Pemeriksaan `--verify` membaca hasil yang sudah ada.

```sh
python3 -B tests/integration/qemu_preview_test.py out/qemu-orca out/preview-test --gtk
python3 -B tests/integration/qemu_preview_test.py out/qemu-orca out/preview-test --gtk --verify
python3 -B tests/integration/qemu_preview_test.py out/qemu-orca out/preview-network --network
python3 -B tests/integration/qemu_preview_test.py out/qemu-orca out/preview-network --network --verify
python3 -B tests/integration/qemu_boot_failure.py out/qemu-orca out/failure-test
```

[Uji gestur](../tests/integration/qemu_preview_test.py) mengirim input melalui QMP privat dan memeriksa log serta delapan tangkapan layar. Opsi `--network` menambah tiga tangkapan layar saat Ethernet dinonaktifkan, tersambung lewat DHCP dan dinonaktifkan kembali. Log serial harus membuktikan urutan dan penerimaan lease. [Uji kegagalan](../tests/integration/qemu_boot_failure.py) memakai media Qt sementara yang kosong dan baca saja. Konsol serta layar harus menunjukkan kegagalan pemasangan SquashFS. Pemeriksa boot normal harus menolak log tersebut. Kode keluar yang teramati pada kedua paket adalah 255.

## Interval frame antarmuka

Halaman Tentang ponsel membaca CPU online dari sysfs dan API rendering dari Qt. Setelah navigasi, gestur tepi dan scroll, periksa jumlah sampel, median, P95 serta jumlah interval melebihi 16,67 ms. Pengumpul menyimpan maksimal 240 interval `frameSwapped` dan 240 durasi fase render Qt. Scroll yang masih bergerak sesudah jari dilepas tetap diukur. Jeda antargerakan tidak masuk ke sampel. Data hilang ketika shell berakhir.

Durasi render memakai sinyal `beforeRendering` sampai `afterRendering`. Pemakaian CPU proses membandingkan waktu CPU dengan waktu nyata selama pengumpulan. Nilai 100% berarti pemakaian satu inti penuh dan dapat melebihi 100% bila beberapa thread berjalan. Waktu salin framebuffer, scanout panel, frekuensi CPU dan suhu perlu dinilai melalui bukti tersendiri.

Sesi Topaz mengaktifkan `--performance-cores`. Pemilihan membaca `cpu_capacity` untuk setiap CPU dalam affinity yang diizinkan scheduler. Hanya CPU berkapasitas tertinggi yang dipilih ketika seluruh nilai tersedia dan heterogen. Data hilang, kapasitas seragam atau penolakan scheduler mempertahankan affinity semula. Bandingkan sesi dengan dan tanpa opsi ini pada image yang sama sebelum menyimpulkan perbaikan. Tidak ada perubahan governor, frekuensi atau tegangan oleh opsi tersebut.

`frameTiming` pada Qt Test memeriksa statistik, penerimaan sinyal frame dan penghentian pengumpulan. `previewWithoutTerminal` memeriksa ukuran sumber wallpaper dalam koordinat logis, termasuk ketika pengujian memakai skala 3. `navigationSample` menjalankan sepuluh siklus buka-tutup dan melaporkan RSS serta interval. Hasil offscreen berlaku pada target dan backend pengujian.

Penerimaan 60 Hz memerlukan pengukuran fisik yang berulang pada Topaz, termasuk animasi, scrolling, latensi sentuhan, kondisi suhu dan beban aplikasi. `frameSwapped` tidak mengukur waktu scanout, latensi sentuhan hingga piksel atau tearing. Nilai refresh yang dilaporkan Qt saja tidak cukup untuk menyatakan 60 Hz stabil.

## Log USB sesi RAM Topaz

Profil pengembangan menyediakan CDC ACM untuk konsol kernel dan snapshot berkala. Layanan ini hanya mengirim log. ADB dan shell USB belum disediakan. Sebelum uji fisik, pemeriksaan host memakai pseudo-terminal dan fixture sysfs. Pemeriksaan tersebut tidak membuktikan enumerasi USB di ponsel.

Jalankan perekam sebelum perangkat memulai image diagnostik. Pilih nama berkas keluaran baru. Perintah ini tidak mengirim instruksi ke perangkat, mengubah slot atau menghapus data.

```sh
python3 -B scripts/validation/topaz_usb_log.py --wait 180 --seconds 60 --output out/topaz-usb-test.log
```

Perekam memilih satu terminal CDC ACM dengan ID pengembangan `0525:a4a7` milik `g_serial`. Gunakan `--device /dev/ttyACM0` bila terdapat lebih dari satu kandidat. Batas data 8 MiB dan durasi maksimal satu jam. Berkas dibuat dengan mode `0600` tanpa menimpa hasil sebelumnya. Baris disaring untuk escape terminal, MAC serta nilai serial, IMEI, token dan password yang dikenali. Tinjau hasil penyaringan sebelum menerbitkan log.

Keberhasilan memerlukan enumerasi USB fisik, penanda `ORCA_USB_LOG_BEGIN` atau pesan kernel ORCA, lalu keluaran tanpa error transfer. `ORCA_KERNEL_LOG_BEGIN` dan `ORCA_KERNEL_LOG_END` menandai snapshot dmesg. Keberhasilan capture tidak membuktikan driver lain berfungsi. Untuk sentuhan, cocokkan probe FTS, kenaikan penghitung IRQ dan laporan sah, gestur, koordinat tepi serta multitouch pada layar.

Snapshot mencakup CPU online, kebijakan frekuensi yang tersedia, geometri framebuffer, driver DRM, node render, penghitung FTS serta baris diagnostik Qt terpilih. `/run/orca/device-status` berisi ringkasan startup untuk Tentang ponsel. `/run/orca/session/shell.log` menyimpan keluaran Qt di RAM. Setelah UI dimulai, keluaran konsol kernel dibatasi agar teks log tidak menimpa framebuffer. Log awal tetap terlihat dan ring buffer kernel tetap tersedia.

## Verifikasi akselerasi GPU Topaz

Port clock `gpucc-khaje` diuji sebagai objek pada profil kompilasi Topaz. Profil RAM belum mengaktifkan DRM MSM atau GPUCC. Pengujian GPU berikutnya memerlukan rangkaian bukti berikut.

1. Cocokkan GPUCC Zonda/Lucid, clock GCC, domain CX/GX, rail CX/MX, interconnect, IOMMU serta speedbin dengan Khaje. Pertahankan konfigurasi panel IPS pengganti selama jalur panel belum dikenal.
2. Verifikasi asal, checksum dan lisensi firmware SQE serta ZAP sebelum menambahkannya ke payload. Periksa kembali anggaran pemuatan ABL sesudah setiap perubahan runtime.
3. Pastikan driver `msm` menyediakan node render dan dapat mengirim pekerjaan GPU melalui Mesa Freedreno. Rekam nama renderer, hasil rendering dan penyelesaian pekerjaan GPU. Keberadaan node saja belum membuktikan pekerjaan berhasil.
4. Jalankan shell memakai jalur EGL/GLES yang telah diuji. Log `ORCA graphics` mencatat API Qt serta string vendor, renderer dan versi dari implementasi GLES aktif bila tersedia. Renderer `llvmpipe`, `softpipe` atau software perlu dilaporkan sebagai rendering CPU.
5. Ukur interval frame, presentasi panel, latensi input, suhu dan daya pada gerakan berulang. Nilai pengujian render dan pengujian panel secara terpisah.

Hasil kompilasi GPUCC berstatus `COMPILED`. Akselerasi GPU dan 60 Hz stabil memerlukan pengujian fisik yang lengkap.

## Identitas perangkat

Pemeriksaan ini opsional untuk pengembangan di QEMU. Gunakan hanya pada satu perangkat USB yang sudah mengizinkan ADB dan memiliki persetujuan pemeriksaan. [Pemeriksa Topaz](../scripts/validation/topaz_unit.py) membaca properti terpilih, fitur NFC, ikatan driver dan konfigurasi yang tersedia dengan `adb -d`.

```sh
python3 -B scripts/validation/topaz_unit.py --adb
```

Tambahkan `--comparison out/topaz-variants/comparison.json` jika tersedia [hasil pembandingan](TOPAZ.md), atau `--reference DIR` untuk sumber [Zepharo R10](../device/xiaomi/redmi-note-12-4g/kernel/zepharo-r10.json) yang sesuai. Kode 0 berarti profil cocok. Kode 1 menunjukkan galat baca. Kode 2 berarti data tidak lengkap atau profil berbeda. Pertahankan `UNKNOWN` untuk data yang tidak dapat diakses.

Opsi `--boot` menjalankan [inventaris tambahan](../scripts/validation/topaz_boot.sh) dengan koneksi yang sama. Periksa status kunci dan verifikasi dari properti Android, indeks DTB dan DTBO, geometri `fb0` serta ringkasan RAM, reservasi dan framebuffer dari properti DT terpilih. Nilai `UNKNOWN` menunjukkan properti yang tidak dapat disimpulkan. Pemeriksa tidak mengambil `bootargs`, nomor seri, isi partisi atau data event. Alamat mentah tidak masuk ke laporan. Keadaan framebuffer Android tidak membuktikan tampilan saat boot ORCA.

```sh
python3 -B scripts/validation/topaz_unit.py --adb --boot --comparison out/topaz-variants/comparison.json
python3 -B scripts/validation/topaz_dtb.py "$DTB"
```

[Pemeriksa luring](../scripts/validation/topaz_dtb.py) menerima satu DTB hingga 2 MiB setelah overlay. Gunakan binding Python `libfdt` dari dtc, diuji dengan 1.8.1. Pemeriksaan meliputi ID, ST21, PSCI, GIC, RAM 64-bit tanpa tumpang tindih, area cadangan, framebuffer `reg` atau `memory-region`, GENI dan driver sentuh. Kode 0 menandakan pemeriksaan statis lulus, kode 1 menandakan input rusak atau dependensi hilang, dan kode 2 menandakan prasyarat belum lengkap. Skrip tidak mengubah DTB atau menyetujui boot fisik.

Cocokkan model, SKU, properti boot, jalur pengendali dan ikatan ST21. Nama pada partisi vendor saja tidak cukup untuk menentukan varian. Laporkan hasil Android dalam [matriks perangkat](HARDWARE.md). Prosedur ini tidak memerlukan pembacaan isi partisi, pergantian slot atau reboot.

## Penerimaan perangkat fisik

Uji boot fisik memerlukan validasi [format boot dan pemulihan](BOOT.md) serta persetujuan tersendiri. Log harus mencakup kernel, initramfs, rootfs Alpine, PID 1, OpenRC dan layanan dasar. Nilai reboot, shutdown, tampilan, input, renderer, suhu, daya dan resume secara terpisah. Hentikan uji jika identitas tidak cocok, suhu atau daya tidak aman, atau jalur log dan pemulihan hilang.

Rekam waktu, model dan SKU, versi OS, hash DTB dan artefak, build ID, langkah, ekspektasi, hasil serta keterbatasan. Hapus pengenal unik dan informasi sensitif sebelum membagikan bukti. Ikuti [aturan keamanan](SECURITY.md).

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
shellcheck tests/boot/*.sh system/hardware/inventory.sh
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

## Identitas perangkat

Pemeriksaan ini opsional untuk pengembangan di QEMU. Gunakan hanya pada satu perangkat USB yang sudah mengizinkan ADB dan memiliki persetujuan pemeriksaan. [Pemeriksa Topaz](../scripts/validation/topaz_unit.py) membaca properti terpilih, fitur NFC, ikatan driver dan konfigurasi yang tersedia dengan `adb -d`.

```sh
python3 -B scripts/validation/topaz_unit.py --adb
```

Tambahkan `--comparison out/topaz-variants/comparison.json` jika tersedia [hasil pembandingan](TOPAZ.md), atau `--reference DIR` untuk sumber [Zepharo R10](../device/xiaomi/redmi-note-12-4g/kernel/zepharo-r10.json) yang sesuai. Kode 0 berarti profil cocok. Kode 1 menunjukkan galat baca. Kode 2 berarti data tidak lengkap atau profil berbeda. Pertahankan `UNKNOWN` untuk data yang tidak dapat diakses.

Cocokkan model, SKU, properti boot, jalur pengendali dan ikatan ST21. Nama pada partisi vendor saja tidak cukup untuk menentukan varian. Laporkan hasil Android dalam [matriks perangkat](HARDWARE.md). Prosedur ini tidak memerlukan pembacaan isi partisi, pergantian slot atau reboot.

## Penerimaan perangkat fisik

Uji boot fisik memerlukan validasi [format boot dan pemulihan](BOOT.md) serta persetujuan tersendiri. Log harus mencakup kernel, initramfs, rootfs Alpine, PID 1, OpenRC dan layanan dasar. Nilai reboot, shutdown, tampilan, input, renderer, suhu, daya dan resume secara terpisah. Hentikan uji jika identitas tidak cocok, suhu atau daya tidak aman, atau jalur log dan pemulihan hilang.

Rekam waktu, model dan SKU, versi OS, hash DTB dan artefak, build ID, langkah, ekspektasi, hasil serta keterbatasan. Hapus pengenal unik dan informasi sensitif sebelum membagikan bukti. Ikuti [aturan keamanan](SECURITY.md).

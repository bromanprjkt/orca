# Pemulihan dan rilis

ORCA tersedia sebagai pratinjau untuk [QEMU](QEMU.md). Rilis perangkat berstatus `BLOCKED` dan pemulihan fisik berstatus `NOT_TESTED`. Belum ada image instalasi Redmi atau saluran pembaruan produksi.

## Prasyarat uji fisik

1. Cocokkan [identitas perangkat](TESTING.md#identitas-perangkat), SKU, revisi board, panel dan NFC. Pastikan format boot, lokasi DT dan ramdisk, kapasitas partisi, status slot, snapshot, AVB serta batas rollback berdasarkan data yang sesuai dengan build unit.
2. Verifikasi [rantai boot](BOOT.md), konfigurasi kernel, ABI modul, header, batas ukuran, konsol awal dan akses ke data suhu serta daya. Tentukan lokasi rootfs dan cara mengaksesnya saat boot.
3. Buktikan bahwa jalur pemulihan tetap dapat diakses saat tampilan, USB normal atau kernel uji gagal. Periksa kesesuaian sumber pemulihan resmi, otorisasi perangkat dan prosedur pemulihan data.
4. Tinjau risiko dan dapatkan persetujuan eksplisit untuk rencana uji. Hentikan kegiatan bila jalur pemulihan atau log hilang, identitas berbeda, suhu abnormal atau catu daya tidak aman.

## Bukti untuk penerbitan

| Area | Syarat penerimaan |
|---|---|
| Sumber dan lisensi | Revisi dan toolchain terkunci. [Hak distribusi](NOTICE.md), atribusi dan kewajiban penyediaan sumber terpenuhi. |
| Integritas | CI lulus pada revisi rilis. Manifes dan checksum cocok setelah transfer. Arsip disimpan di lokasi yang dikelola untuk jangka panjang. |
| Perangkat | Boot mandiri, layanan dasar, layar, sentuhan, daya, suhu, reboot, shutdown dan pemulihan lulus pada varian sasaran. Fitur yang belum teruji tercantum dalam catatan rilis. |
| Kepercayaan | Metadata dan komponen tercakup oleh tanda tangan. Kunci uji terpisah dari kunci produksi. Ada prosedur rotasi, pencabutan dan penetapan pihak yang berwenang. |
| Persetujuan | Peninjau memeriksa bukti dan risiko. Pengelola menyetujui publikasi untuk kanal dan perangkat yang disebutkan. |

## Pembaruan sistem

Implementasi OTA berstatus `NOT_STARTED`. [Uji metadata](SECURITY.md#verifikasi-metadata) baru mencakup satu rootfs laboratorium. Metadata produksi perlu memuat revisi perangkat, kanal, versi minimum, urutan monoton, masa berlaku, daftar komponen, ukuran dan digest.

Verifikasi seluruh komponen sebelum aktivasi. Simpan status transaksi dan versi tepercaya melewati reboot. Tandai versi sehat setelah uji pascaboot lulus. Uji penolakan kunci dicabut, metadata kedaluwarsa, target salah, paket rusak, ruang habis dan gangguan pada tiap tahap. Pemulihan harus tetap mematuhi kebijakan rollback perangkat.

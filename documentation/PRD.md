# Persyaratan produk

ORCA dikembangkan sebagai sistem operasi seluler independen berbasis Linux untuk Redmi Note 12 4G NFC. Produk memiliki ORCA Kernel, ORCA Core, ORCA Framework, ORCA UI System, ORCA Runtime dan ORCA Applications. [Arsitektur](ARCHITECTURE.md) menetapkan tanggung jawabnya dan [rencana migrasi](PLATFORM_MIGRATION.md) mencatat transisi dari paket Alpine serta Qt yang masih digunakan. Sasaran rilis pertama adalah menjalankan sistem secara mandiri, mengoperasikan layar sentuh dan menyediakan jalur pemulihan yang teruji. [Status implementasi](ROADMAP.md) mencatat bagian yang sudah dapat digunakan.

## Batas rilis pertama

Target awal adalah varian `topaz`. Dukungan untuk `tapas` memerlukan identifikasi board dan pengujian tersendiri. Aplikasi native menargetkan API ORCA Framework dan ORCA UI Toolkit. Kompatibilitas aplikasi Linux memakai Wayland/XWayland opsional. Aplikasi Android memakai lingkungan Android Runtime + Framework yang terisolasi. Keduanya perlu dapat dinonaktifkan tanpa menghalangi boot dan aplikasi native. Userspace main dibangun dari sumber dengan musl, BusyBox dan OpenRC upstream melalui resep ORCA.

| Kebutuhan | Kriteria penerimaan pada perangkat |
|---|---|
| Boot mandiri | Bootloader memuat kernel dan device tree yang cocok. Linux mencapai OpenRC `default` tanpa menjalankan userspace Android sebagai host. |
| Tampilan dan navigasi | Pengguna dapat membuka Beranda, meluncurkan aplikasi, kembali dan mengganti halaman dengan sentuhan. Orientasi dan posisi sentuh sesuai tampilan. |
| Kendali perangkat | Status baterai dan pengisian berasal dari perangkat. Tombol daya, shutdown dan reboot bekerja berulang kali dalam batas suhu yang aman. |
| Diagnostik | Penguji dapat membedakan kegagalan kernel, init, layanan dan shell lewat log tanpa pengenal unik. |
| Pemulihan | Jalur kembali ke kondisi yang diizinkan tetap berfungsi saat layar atau kernel uji gagal. |
| Ketertelusuran | Setiap hasil menyertakan revisi, profil, manifes, checksum dan log uji. |

Kriteria ini berlaku pada [perangkat fisik](HARDWARE.md). Hasil QEMU digunakan untuk menguji perubahan sebelum tahap itu.

## Tahapan MVP

| Tahap | Sasaran |
|---|---|
| A | Identifikasi perangkat, strategi kernel dan boot, kompilasi silang ARM64 serta rootfs tervalidasi. |
| B | Boot Linux mandiri di Topaz, OpenRC, layar, sentuhan, shutdown dan reboot. |
| C | Jaringan, pelaporan daya dan pengisian, manajemen daya dasar, evaluasi audio dan Wayland. |
| D | Shell, peluncur, pengaturan dan kerangka aplikasi native. |
| E | Evaluasi runtime Android serta uji bertahap pemasangan dan eksekusi APK. |

Penerimaan MVP awal memerlukan bukti tahap A dan B pada target masing-masing, konfigurasi kernel dan perangkat yang terdokumentasi, serta log build dan uji. Setiap fitur memerlukan implementasi, build yang lulus, uji relevan, pemeriksaan integrasi dan dokumentasi batas pemakaian.

## Interaksi

Bilah status, Pusat Kontrol, Notifikasi dan Setelan memberi akses ke fungsi yang tersedia. Wi-Fi, Bluetooth, mode pesawat, senter, kecerahan, volume, penghemat baterai, kunci rotasi dan Jangan Ganggu memerlukan dukungan sistem yang dapat dibaca kembali. Tampilkan keadaan tidak tersedia saat dukungan belum ada. Bedakan efek visual pada jendela dari perubahan perangkat keras.

Layar kunci, navigasi aplikasi terbaru dan menu daya perlu mempertahankan batas akses pengguna. Ukuran teks, kontras dan opsi pengurangan gerakan harus tetap berfungsi dalam kondisi memori terbatas. Ukur latensi input, waktu antarbingkai dan konsumsi daya pada perangkat sasaran.

## Aplikasi

| Prioritas | Lingkup |
|---|---|
| P0 | Setelan, Berkas dan pengelola aplikasi native. Cakupan akhir meliputi informasi aplikasi, peluncuran, izin, pemasangan dan penghapusan. |
| P1 | Terminal dengan batas hak akses dan siklus proses yang jelas. |
| P2 | Peramban, kalkulator, jam, galeri dan pemutar musik. |
| P3 | Kamera, telepon, pesan dan kalender setelah subsistem terkait lulus uji. |

Pengelola aplikasi harus membedakan bundle aplikasi ORCA dari APK Android. [Pengujian Android](ANDROID.md) menilai pemasangan, eksekusi, integrasi layanan dan dukungan perangkat secara terpisah. Kompatibilitas universal, layanan Google, DRM dan aplikasi yang memerlukan atestasi berada di luar jaminan rilis pertama.

## Privasi dan distribusi

Gunakan hak akses minimum, isolasi layanan dan izin eksplisit untuk aplikasi. Batasi akses runtime Android ke layanan native. Hindari telemetri tanpa persetujuan dan layanan debug aktif pada rilis. Distribusi memerlukan lisensi komponen yang jelas, verifikasi sumber, tanda tangan dan [prosedur pemulihan](RELEASE.md). Pembaruan OTA memerlukan pengujian lanjutan setelah mekanisme pemulihan tersedia.

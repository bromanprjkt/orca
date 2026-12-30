# Keamanan

Artefak di `out/` ditujukan untuk pengembangan. Jalankan alat build dan pengujian dengan akun biasa. Periksa asal, revisi, ABI, lisensi, tanda tangan serta SHA-256 setiap dependensi. Tinjau perubahan manifes secara terpisah dari unduhan yang hendak diperiksa. Pihak yang dapat mengganti seluruh direktori artefak juga dapat mengganti `SHA256SUMS` di dalamnya.

## Batas akses

- [Pemeriksa rootfs](../scripts/build/rootfs_check.py) membaca arsip tanpa mengekstrak atau menjalankan isinya. Gunakan paket dari sumber yang sudah diverifikasi. QEMU user dapat mengakses berkas sesuai hak proses host.
- Rootfs Alpine mengunci akun root. [Inittab](../system/init/inittab) tidak membuka sesi login atau shell debug. Runlevel dasar tidak menyediakan layanan akses jarak jauh. Daftar repositori jaringan apk kosong.
- [Pratinjau grafis](QEMU.md) memakai mesin virtual tanpa NIC secara default. `--network` menambah satu NIC virtio dengan DHCP terisolasi tanpa rute atau penerusan port. Uji layanan tetap memakai hub internal. Pisahkan data pengujian dari berkas pribadi. Pembatasan folder pada Berkas hanya berlaku untuk navigasi.
- [Pengendali Ethernet](../tests/boot/preview_network.sh) berjalan sebagai root di guest `virt` saat diminta. Shell tetap berjalan sebagai `nobody`. FIFO menerima satu byte untuk sambung atau putus pada `eth0`. Nama antarmuka, perintah dan alamat IP tidak diterima dari UI.
- Simpan token, kunci privat, data biometrik, pengenal unit, dump mentah dan firmware terbatas di luar Git, artefak serta log CI. Tinjau pesan galat dan tangkapan layar sebelum dibagikan.

## Kunci layar

Sesi selalu dimulai di layar kunci. Tanpa PIN, usapan ke atas membuka Beranda tanpa autentikasi. Buka **Setelan → Keamanan → PIN layar**, masukkan 6–12 digit dan konfirmasikan. Setelah aktivasi, **Kunci sekarang** tersedia di Setelan dan Pusat Kontrol. Shell mengunci setelah tiga menit tanpa masukan, saat aplikasi disembunyikan atau ditangguhkan, serta saat dibuka lagi dengan profil yang sama. Data pratinjau QEMU berada di RAM dan hilang saat mesin dimatikan. Gunakan PIN uji yang berbeda dari PIN perangkat lain. Perubahan dan pemulihan PIN belum tersedia.

[ScreenLock](../ui/shell/ScreenLock.h) memakai OpenSSL 3 dari paket `libcrypto3`. Verifikasi scrypt memakai salt acak 16 byte, `N=32768`, `r=8`, `p=3` dan hasil 32 byte. Operasi berjalan di thread terpisah. Perbandingan menggunakan `CRYPTO_memcmp`. Direktori profil `security` memerlukan mode `0700` dan berkas `pin` memerlukan mode `0600`. Penulisan atomik mencatat percobaan sebelum verifikasi dengan jeda bertingkat 1–300 detik. Hanya satu sesi dapat menulis profil. Berkas rusak atau izin yang tidak sesuai menyebabkan layar tetap terkunci.

[Klien sidik jari](../ui/shell/Fingerprint.h) menggunakan koneksi privat ke bus sistem dan memeriksa identitas unik `fprintd`, jalur sensor, jenis sinyal dan hasil final. Pendaftaran dan penghapusan memerlukan PIN yang diterima dalam 60 detik terakhir. Sesudah mulai ulang, PIN wajib digunakan lebih dulu. Tiga kegagalan verifikasi sidik jari, percobaan PIN yang gagal atau penundaan aktif mengharuskan penggunaan PIN. Templat dikelola oleh layanan sensor. IRQ GPIO tidak dapat membuka layar. Dukungan sensor fisik masih [terblokir](TOPAZ.md#sidik-jari).

Batas perlindungan mencakup jendela ORCA. Aplikasi Wayland lain termasuk Firefox, konsol, isi penyimpanan dan proses dengan UID sama berada di luar cakupan. Penghapusan profil, manipulasi jam dan serangan terhadap salinan data belum ditangani oleh penyimpanan tepercaya. Penguncian seluruh sesi memerlukan dukungan compositor, enkripsi penyimpanan, perlindungan percobaan di perangkat keras dan kebijakan pemulihan yang teruji.

Saat menerima peristiwa tombol daya, shell Topaz mengunci sesi dan menampilkan bidang hitam. Pada [uji fisik Topaz](INTEGRATION.md#diagnostik-usb-fisik-topaz), tombol belum terdaftar. Gunakan **Kunci sekarang** untuk mengunci sesi secara manual. Jika tersedia, penekanan tombol berikutnya membuka halaman penguncian. Ketika PIN belum diatur, tersedia tombol buka layar tanpa autentikasi. PIN yang sudah diatur tetap wajib sesudah siklus tersebut. Bidang hitam belum mematikan backlight IPS atau menjalankan suspend. Pada profil `userdebug`, berkas dan konfigurasi PIN berada di `/home/orca` pada ext4. Data ini dirancang untuk bertahan setelah reboot dan hilang ketika image ditulis ulang. Penyimpanan belum terenkripsi. Label GPT, label ext4 dan penanda build tidak mengautentikasi sistem berkas. Kontainer boot pengembangan belum ditandatangani.

## Profil kernel ponsel

[Konfigurasi Khaje](../build/kernel/khaje.config) memilih proteksi stack, inisialisasi stack nol, KASLR, pemeriksaan salinan userspace, FORTIFY, seccomp dan Yama. Opsi tersebut memungkinkan penerapan kebijakan proses. Uji perangkat masih harus memeriksa sumber entropi awal, daftar LSM aktif, kebijakan `ptrace`, filter seccomp serta isolasi user namespace sebelum mengizinkan aplikasi yang tidak dipercaya.

## Terminal

[Terminal native](SHELL.md#terminal) memerlukan `--terminal` dan menolak eksekusi sebagai root. Perintah mewarisi direktori kerja, lingkungan dan izin pengguna, termasuk akses jaringan serta izin mengubah berkas. Opsi `--files` dan `--database` tidak membatasi perintah. Gunakan hanya masukan tepercaya. Pembatalan dan batas waktu menjangkau kelompok proses aktif. Perubahan yang sudah terjadi tetap berlaku.

## Verifikasi metadata

[Pemeriksa artefak](../scripts/validation/signed_artifact.py) memakai OpenSSL 3 untuk memeriksa tanda tangan Ed25519 terpisah. [Uji integrasi](../tests/unit/test_signatures.py) membuat kunci sementara di memori dan meneruskan materi privat melalui stdin. Uji membutuhkan [tar rootfs](BUILD.md#rootfs-alpine) yang sesuai.

```sh
python3 -B tests/unit/test_signatures.py out/rootfs/orca-aarch64.tar
```

Skema 1 memakai JSON kanonis UTF-8 satu baris, kunci terurut dan LF penutup. Metadata mengikat proyek ORCA, kanal `lab`, target `virt-aarch64`, jenis `rootfs`, nama tetap `orca-aarch64.tar`, nomor urut positif, ukuran dan SHA-256. Batas uji adalah 20 MB untuk data, 4 KiB untuk metadata dan 64 byte untuk tanda tangan.

Kunci publik, sidik jari SHA-256 atas byte PEM dan nomor urut tepercaya harus berasal dari luar direktori artefak. Pemeriksa memverifikasi tanda tangan sebelum menerima isi metadata. Uji menolak kunci berbeda, metadata yang berubah, urutan lama atau sama, target keliru dan tar yang tidak cocok. Penyimpanan nomor urut secara permanen masih menjadi syarat [rilis](RELEASE.md).

## Pelaporan masalah

Gunakan saluran privat yang disepakati dengan pengelola untuk masalah yang memuat informasi sensitif. Cantumkan versi, target, dampak dan bukti minimal yang sudah disamarkan. Hindari menyertakan kunci, arsip lengkap perangkat atau informasi autentikasi.

## Diagnostik USB pengembangan

`ORCA_DEBUG/1` membatasi akses ke lima snapshot teknis melalui daemon C. Proses melepas root, menolak nama berkas dari transport, memakai `O_NOFOLLOW` dan membatasi ukuran serta waktu balasan. Penyaring menghapus baris yang dikenali mengandung identitas atau rahasia. Pembatasan tersebut belum setara dengan audit keamanan lengkap.

Protokol belum memakai autentikasi atau enkripsi. Komputer dengan akses fisik USB dapat membaca diagnostik yang tersedia. Layanan tidak menerima shell, input PIN, reboot atau penulisan partisi. Matikan layanan atau rancang persetujuan akses yang diautentikasi sebelum memasukkannya ke image produksi. Konsol kernel USB dinonaktifkan untuk menjaga pemisahan data protokol dan keluaran boot.

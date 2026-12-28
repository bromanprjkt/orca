# Keamanan

Artefak di `out/` ditujukan untuk pengembangan. Jalankan alat build dan pengujian dengan akun biasa. Periksa asal, revisi, ABI, lisensi, tanda tangan serta SHA-256 setiap dependensi. Tinjau perubahan manifes secara terpisah dari unduhan yang hendak diperiksa. Pihak yang dapat mengganti seluruh direktori artefak juga dapat mengganti `SHA256SUMS` di dalamnya.

## Batas akses

- [Pemeriksa rootfs](../scripts/build/rootfs_check.py) membaca arsip tanpa mengekstrak atau menjalankan isinya. Gunakan paket dari sumber yang sudah diverifikasi. QEMU user dapat mengakses berkas sesuai hak proses host.
- Profil RAM mengunci akun root. [Inittab](../system/init/inittab) tidak membuka sesi login atau shell debug. Runlevel dasar tidak menyediakan layanan akses jarak jauh. Daftar repositori jaringan apk kosong.
- [Pratinjau grafis](QEMU.md) memakai mesin virtual tanpa NIC secara default. `--network` menambah satu NIC virtio dengan DHCP terisolasi tanpa rute atau penerusan port. Uji layanan tetap memakai hub internal. Pisahkan data pengujian dari berkas pribadi. Pembatasan folder pada Berkas hanya berlaku untuk navigasi.
- [Pengendali Ethernet](../tests/boot/preview_network.sh) berjalan sebagai root di guest `virt` saat diminta. Shell tetap berjalan sebagai `nobody`. FIFO menerima satu byte untuk sambung atau putus pada `eth0`. Nama antarmuka, perintah dan alamat IP tidak diterima dari UI.
- Simpan token, kunci privat, data biometrik, pengenal unit, dump mentah dan firmware terbatas di luar Git, artefak serta log CI. Tinjau pesan galat dan tangkapan layar sebelum dibagikan.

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

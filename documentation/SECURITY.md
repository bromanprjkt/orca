# Keamanan

Artefak di `out/` ditujukan untuk pengembangan. Jalankan alat build dan pengujian dengan akun biasa. Periksa asal, revisi, ABI, lisensi, tanda tangan serta SHA-256 setiap dependensi. Tinjau perubahan manifes secara terpisah dari unduhan yang hendak diperiksa. Pihak yang dapat mengganti seluruh direktori artefak juga dapat mengganti `SHA256SUMS` di dalamnya.

## Batas akses

Rootfs native memakai akun root terkunci, tanpa getty, login jarak jauh atau resolver paket jaringan. Pemeriksa arsip menilai ABI, dependensi, symlink, pemilik dan mode sebelum keluaran dipakai. Pemeriksa tidak mengeksekusi ELF target pada host.

Runtime membatasi lingkungan, descriptor dan sumber daya serta memakai no_new_privs. UID/GID, hak akses berkas dan jaringan masih milik pemanggil. Proses turunan belum seluruhnya dikendalikan. Aplikasi root hanya tersedia melalui flag VM laboratorium eksplisit. Ini belum merupakan sandbox produksi.

## Kunci layar

Layar pembuka native belum memiliki autentikasi, PIN atau biometrik. Compositor mengendalikan fokus dan menyembunyikan aplikasi ketika terkunci. Kegagalan System UI menghasilkan layar hitam. Proses sesama UID masih berada di luar model perlindungan produksi. Jangan menyimpan data pribadi pada profil laboratorium.

## Profil kernel ponsel

Konfigurasi Khaje mempertahankan hardening kernel, seccomp dan namespace. Ketersediaan Kconfig belum membuktikan kebijakan aplikasi yang terisolasi. Proteksi pengisian, suhu, sumber entropi dan pemulihan harus diuji pada perangkat.

## Terminal

Terminal native belum tersedia. Sistem tidak mengekspor shell melalui protokol diagnostik USB.

## Verifikasi metadata

[Pemeriksa artefak](../scripts/validation/signed_artifact.py) memakai ML-DSA-87 dari provider OpenSSL resmi yang mendukung algoritme tersebut, mulai OpenSSL 3.5. Pemeriksa tidak mengimplementasikan algoritme kriptografi sendiri. Kebijakan ini mengikuti [FIPS 204](https://csrc.nist.gov/pubs/fips/204/final), [antarmuka ML-DSA OpenSSL](https://docs.openssl.org/3.5/man7/EVP_PKEY-ML-DSA/) serta pengkodean kunci publik [RFC 9881](https://www.rfc-editor.org/rfc/rfc9881.html). Hasil verifikasi tidak menyatakan sertifikasi FIPS atau kepatuhan CNSA seluruh sistem.

Skema 2 memakai JSON kanonis UTF-8 satu baris, kunci terurut dan LF penutup. Metadata mengikat proyek ORCA, kanal `lab`, target `virt-aarch64`, jenis `rootfs`, nama tetap `orca-aarch64.tar`, algoritme tetap `ML-DSA-87`, nomor urut positif, ukuran dan SHA-256. Konteks tanda tangan ditetapkan sebagai `ORCA-lab-rootfs-v2`. Algoritme serta konteks berasal dari kebijakan pemeriksa dan tidak dipilih oleh metadata yang diterima.

Pemeriksa memeriksa sidik jari SHA-256 atas byte PEM, lalu memeriksa SubjectPublicKeyInfo dengan OID ML-DSA-87, tanpa parameter dan dengan panjang kunci yang tetap. Tanda tangan harus tepat 4.627 byte. Batas lainnya adalah 20 MB untuk artefak serta 4 KiB untuk metadata dan kunci publik. OpenSSL yang tidak menyediakan ML-DSA-87 menyebabkan verifikasi gagal. Kunci Ed25519, parameter ML-DSA lain, skema lama, metadata yang berubah, konteks berbeda, urutan lama atau sama serta tar yang tidak cocok ditolak.

[Uji integrasi](../tests/unit/test_signatures.py) membuat kunci sementara di memori dan meneruskan materi privat melalui stdin. Tidak ada kunci produksi yang dibuat atau disimpan oleh pengujian. Untuk Linux x86_64, [penyiap alat](../scripts/validation/prepare_openssl.py) membangun OpenSSL resmi dari sumber upstream yang dikunci pada [resep alat host](../build/native/host-tools.json). Buildroot mengikat sumber dan patch dependensinya. Executable dan pustaka privat diperiksa dengan inventaris hash, mode serta versi. Tidak ada pemasangan global atau paket ponsel.

```sh
python3 -B scripts/validation/prepare_openssl.py /var/tmp/orca-signature-tools
export ORCA_OPENSSL=/var/tmp/orca-signature-tools/bin/openssl
python3 -B tests/unit/test_signatures.py out/lab/orca-aarch64.tar
```

Gunakan direktori keluaran baru untuk setiap penyiapan. Variabel `ORCA_OPENSSL` menunjuk satu executable yang dipilih operator. Tanpa variabel tersebut, pemeriksa memakai `openssl` pada PATH dan tetap memeriksa dukungan ML-DSA-87. Alat serta konfigurasi lingkungan harus berasal dari komputer tepercaya.

Kunci publik, sidik jari dan nomor urut tepercaya harus berasal dari luar direktori artefak. Migrasi memerlukan kunci tepercaya ML-DSA-87 baru dan penerbitan ulang metadata serta tanda tangan. Pemeriksa tidak menerima tanda tangan Ed25519 sebagai jalur cadangan. Penyimpanan nomor urut secara permanen masih menjadi syarat [rilis](RELEASE.md).

Pemeriksa ini hanya memvalidasi metadata lab untuk rootfs `virt-aarch64`. Alat tersebut tidak memasang pembaruan, menandatangani boot Topaz, mengenkripsi penyimpanan atau mengautentikasi USB debug. Kontainer boot pengembangan tetap belum ditandatangani.

## Pelaporan masalah

Gunakan saluran privat yang disepakati dengan pengelola untuk masalah yang memuat informasi sensitif. Cantumkan versi, target, dampak dan bukti minimal yang sudah disamarkan. Hindari menyertakan kunci, arsip lengkap perangkat atau informasi autentikasi.

## Diagnostik USB pengembangan

`ORCA_DEBUG/1` membatasi akses ke lima snapshot teknis melalui daemon C. Proses melepas root, menolak nama berkas dari transport, memakai `O_NOFOLLOW` dan membatasi ukuran serta waktu balasan. Penyaring menghapus baris yang dikenali mengandung identitas atau rahasia. Pembatasan tersebut belum setara dengan audit keamanan lengkap.

Protokol belum memakai autentikasi atau enkripsi. Komputer dengan akses fisik USB dapat membaca diagnostik yang tersedia. Layanan tidak menerima shell, input PIN, reboot atau penulisan partisi. Matikan layanan atau rancang persetujuan akses yang diautentikasi sebelum memasukkannya ke image produksi. Konsol kernel USB dinonaktifkan untuk menjaga pemisahan data protokol dan keluaran boot.

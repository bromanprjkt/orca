# Lingkungan pengembangan

Gunakan Linux x86_64 sebagai pengguna biasa. Target ORCA adalah ARM64. Pengujian unit tidak memerlukan ponsel atau paket UI desktop.

| Pekerjaan | Alat |
|---|---|
| Core, Graphics, runtime dan UI host | GCC C11, G++ C++20, Rust terkunci, make, Python 3.12 atau lebih baru dan readelf. |
| Konfigurasi sistem dasar | Buildroot terkunci, make, GCC, ncurses dan alat host standar. |
| Kompilasi sumber penuh | Runner GitHub Actions standar, bc, bison, cpio, file, flex, gawk, make, patch, rsync, unzip dan wget. |
| Kernel | [Compiler terkunci](../build/toolchain/arm64.json), arsip Linux dan referensi perangkat dalam manifes. |
| Tanda tangan lab | OpenSSL resmi dengan ML-DSA-87. CI membangunnya dari sumber terkunci. |
| Emulasi ARM64 | QEMU privat yang dibangun dari sumber dengan [resep alat host](../build/native/host-tools.json). |

Tidak ada pemasangan apk, sysroot paket distribusi atau runtime Qt dalam jalur main. musl, BusyBox, OpenRC dan Buildroot tetap merupakan komponen upstream dengan lisensi masing-masing.

## Compiler Rust privat

[Resep compiler](../build/toolchain/rust.json) mengunci Rust resmi untuk host Linux x86_64 dan standard library ARM64 musl. Versi serta digest dicocokkan dengan arsip Buildroot yang sudah diautentikasi. Instalasi memakai direktori privat baru. Sistem host tidak diubah dan tidak ada crate Cargo eksternal yang diunduh.

~~~sh
python3 -B scripts/build/rust_toolchain.py /var/tmp/orca-rust
export PATH="/var/tmp/orca-rust/install/bin:$PATH"
python3 -B scripts/build/rust_toolchain.py /var/tmp/orca-rust --verify
~~~

Alat ini memakai compiler biner resmi sebagai bootstrap. Ia tidak mengompilasi ulang Rust. Interpreter Python dipakai pada host untuk perakitan, pemeriksaan dan pengujian. Rootfs native menjalankan program ARM64 serta skrip init shell.

## Perintah harian

~~~sh
git status --short --branch
python3 -B -m unittest discover -s tests/unit
make -C core BUILD_DIR=/var/tmp/orca-core
make -C graphics BUILD_DIR=/var/tmp/orca-graphics
git diff --check
~~~

Gunakan direktori keluaran baru. Simpan hasil build di out atau direktori sementara. Jangan masukkan arsip, log mentah, kunci, token, identitas unit atau data kalibrasi ke Git. Folder rombak-ui tetap bahan lokal dan tidak ditambahkan ke gitignore maupun commit.

Untuk uji tanda tangan, OpenSSL dari PATH dapat dipakai jika menyediakan ML-DSA-87 beserta context-string. ORCA_OPENSSL dapat menunjuk executable privat yang sudah disiapkan. Bila backend tidak tersedia, tes harus gagal dengan pesan dependensi. Jangan melemahkan pemeriksa atau melewatkan tes keamanan.

## CI

[Pipeline native](../.github/workflows/native-platform.yml) memisahkan userspace, alat host, kernel dan emulasi. [Validasi umum](../.github/workflows/validate.yml) membangun OpenSSL privat lalu menjalankan lint dan uji unit. Kompilasi penuh serta emulasi berat dilakukan di CI. Retensi artefak satu hari dan tidak ada layanan berbayar yang ditambahkan.

Run native terbaru pada cabang yang sama membatalkan run sebelumnya yang masih
berjalan. Perilaku ini menghindari kompilasi penuh atas revisi yang sudah
digantikan dan menghemat kuota runner.

[Build](BUILD.md) menjelaskan keluaran serta cara memeriksanya. [Pengujian](TESTING.md) membedakan hasil host, kompilasi ARM64, emulasi dan perangkat fisik.

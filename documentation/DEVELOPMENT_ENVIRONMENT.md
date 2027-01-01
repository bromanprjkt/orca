# Lingkungan pengembangan

Jalankan perintah dari akar repositori sebagai pengguna biasa pada Linux x86_64. Target program ORCA adalah ARM64. Pengujian unit dan perakitan rootfs tidak memerlukan ponsel.

Untuk fondasi `main`, uji Core dan Graphics memakai GCC, G++, make, Python dan readelf tanpa Qt. Kompilasi silang sistem sumber dijalankan pada workflow native. Buildroot serta paket targetnya dikunci dalam [resep sumber](../build/native/source-base.json). Hasil awal merupakan konsol ARM64. Instruksi Qt dan paket Alpine di bawah tetap digunakan untuk regresi jalur transisi `alpine`.

## Pilih alat sesuai pekerjaan

| Pekerjaan | Dependensi |
|---|---|
| Validasi dasar | Git, Python 3.12 atau lebih baru, OpenSSL dengan ML-DSA-87 atau bundel privat terkunci, GNU readelf, XZ Utils minimal 5.4 untuk fixture ARM64 dan shell POSIX. Gunakan [actionlint 1.7.12](https://github.com/rhysd/actionlint/tree/914e7df21a07ef503a81201c76d2b11c789d3fca) dan ShellCheck untuk lint tambahan. |
| Rootfs | Akses HTTPS atau cache paket yang cocok dengan [manifes Alpine](../build/rootfs/alpine.json). Perakit memverifikasi apk statis dan QEMU user sebelum digunakan. |
| Kompilasi silang | Clang dan LLD sesuai [manifes toolchain](../build/toolchain/arm64-musl.json). CI memakai 18.1.3, klien ARM64 lokal memakai 23.1.7. |
| Shell native | Kompilator C++17, make, qmake6, qmllint, Qt 6.12.1 dengan Quick Controls, Test, SVG dan dukungan Wayland. Uji Wayland memakai Weston 16.0.93. |
| Shell ARM64 | GNU tar, bubblewrap, Weston dan alat `moc` serta `rcc` di `/usr/lib/qt6` dengan hash sesuai [manifes Qt](../build/qt/alpine.json). |
| QEMU grafis | bsdtar, pustaka GTK dan sesi desktop. Perakit menyiapkan executable dari paket host yang dikunci di `build/qt/`. |
| Pembandingan Topaz | Git, bubblewrap, GCC, make, flex, bison dan LLVM sesuai manifes. ADB hanya diperlukan untuk inventaris perangkat yang diizinkan. |
| Initramfs Topaz | GNU ar dan tar untuk mengekstrak encoder AMD64 serta liblzma dari paket Ubuntu terkunci. Perakit menjalankan XZ 5.4.5 dari direktori sementara. Alat build tersebut tidak dipasang ke host atau payload ponsel. |

Pemeriksa membandingkan hash executable yang dikunci. Dua paket dengan nomor versi sama dapat menghasilkan byte berbeda. Tinjau revisi dan asal paket jika pemeriksaan gagal.

Untuk uji tanda tangan, siapkan bundel native privat dengan `python3 -B scripts/validation/prepare_openssl.py /var/tmp/orca-signature-tools`, lalu tetapkan `ORCA_OPENSSL=/var/tmp/orca-signature-tools/bin/openssl` pada lingkungan pengujian. Bundel memakai OpenSSL 3.5.10 serta loader musl sendiri tanpa memasang paket global. Pilih direktori keluaran baru. OpenSSL dari PATH dapat digunakan jika menyediakan ML-DSA-87. [Panduan keamanan](SECURITY.md#verifikasi-metadata) menjelaskan batas dan migrasi metadata.

## Direktori kerja

Fondasi native [Core dan Framework](ARCHITECTURE.md#core-dan-api-native-pertama) dapat diuji dengan GCC C11 dan G++ C++17 tanpa Qt atau paket target Alpine. `make -C core BUILD_DIR=/var/tmp/orca-core-build` menghasilkan pustaka statis serta alat telemetri host. Perakitan shell di bawah masih memakai SDK Qt dan sysroot transisi.

Gunakan sistem berkas Linux yang mendukung izin Unix, symlink dan eksekusi program untuk direktori sementara. Arahkan `TMPDIR` ke volume dengan ruang cukup saat merakit Qt. Simpan rootfs sebagai tar agar metadata tetap utuh saat dipindahkan.

```sh
python3 -B -m unittest discover -s tests/unit
actionlint .github/workflows/*.yml
shellcheck tests/boot/*.sh system/hardware/inventory.sh
```

Direktori `out/` menampung keluaran lokal. Setiap contoh build memakai direktori tujuan baru. Untuk memeriksa hasil yang sudah tersedia, gunakan perintah verifikasi pada [panduan build](BUILD.md). Paket grafis memerlukan build klien ARM64 yang sudah lulus uji terhadap rootfs yang sama.

## Eksekusi CI

Jalankan build kernel penuh di runner standar melalui [workflow kernel](../.github/workflows/build-kernel.yml). Periksa izin dan kuota sebelum memulai pekerjaan berat. Gunakan batas waktu dan retensi dari workflow. Pisahkan uji ringan dari build yang mengunduh toolchain, komponen kernel atau dependensi grafis.

Catat nama workflow, arsitektur target, revisi, status akhir, nama artefak, checksum, hasil validasi dan masalah yang diketahui. Jika menggunakan cache, pisahkan isinya menurut arsitektur, revisi, toolchain dan hash manifes. Pastikan build bersih tetap berjalan tanpa cache.

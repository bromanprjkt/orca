# Kontribusi untuk ORCA

Mulai dari [lingkungan pengembangan](documentation/DEVELOPMENT_ENVIRONMENT.md). Pengujian dasar berjalan tanpa perangkat USB. Gunakan [QEMU](documentation/QEMU.md) untuk menguji perubahan pada sistem ARM64.

## Alur perubahan

1. Periksa `git status --short --branch` dan baca [keputusan arsitektur](documentation/DECISIONS.md) yang terkait. Pisahkan perubahan yang sudah ada di direktori kerja.
2. Batasi satu usulan pada satu masalah yang dapat diuji. Sertakan uji regresi untuk perbaikan bug dan jelaskan perubahan perilaku yang terlihat oleh pengguna.
3. Jalankan pemeriksaan dasar dari akar repositori, lalu pilih [uji komponen](documentation/TESTING.md) yang sesuai.

```sh
python3 -B -m unittest discover -v -s tests/unit
git diff --check
```

4. Periksa daftar berkas sebelum mengajukan perubahan. Keluarkan hasil build, arsip unduhan, log mentah, data perangkat dan materi berlisensi terbatas.

## Menentukan cakupan uji

| Perubahan | Bukti yang disertakan |
|---|---|
| Dokumentasi | Tautan dan contoh perintah yang dapat diperiksa dari checkout bersih. |
| Toolchain atau paket | Asal, versi, revisi, lisensi, tanda tangan yang tersedia dan SHA-256. Sertakan hasil dua build bersih untuk artefak yang harus identik. |
| Kernel atau device tree | Profil, konfigurasi efektif, daftar objek dan diagnostik kompilasi. Pisahkan hasil pada `virt` dan `topaz`. |
| Qt Quick | Backend, ukuran layar, langkah interaksi, hasil uji dan tangkapan layar tanpa identitas pribadi. |
| Boot atau layanan | Versi kernel, hash rootfs dan log ringkas yang mencakup kedua boot hingga shutdown. |

Gunakan nama berkas dan direktori berbahasa Inggris. Ikuti konvensi proyek asal untuk C, C++, QML, shell dan sistem build. Pertahankan lisensi dan atribusi saat menyertakan kode pihak ketiga.

## Melaporkan masalah

Cantumkan revisi, target, langkah reproduksi, hasil yang diharapkan dan gejala pertama. Untuk kegagalan boot, sertakan baris log sebelum kegagalan. Hapus pengenal unik, jalur pribadi dan kredensial. Untuk laporan yang menyangkut akses atau data sensitif, ikuti [panduan keamanan](documentation/SECURITY.md).

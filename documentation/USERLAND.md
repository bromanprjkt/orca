# Uji ORCA di UserLAnd

Cabang `userland` menjalankan antarmuka ORCA ARM64 dalam satu jendela X11 di Android. Aplikasi [UserLAnd](https://github.com/CypherpunkArmory/UserLAnd) menyediakan sesi Linux. Android tetap menjalankan kernel, driver, radio dan layar kunci. Peluncur ORCA tidak memulai layanan VNC, meminta root, memasang sistem, mengubah bootloader atau menulis partisi.

## Persiapan Topaz

1. Buat [sesi UserLAnd](https://github.com/CypherpunkArmory/UserLAnd/wiki/Getting-Started-in-UserLAnd) Debian atau Ubuntu ARM64 dengan desktop VNC lokal. Lindungi sesi dengan kata sandi. Gunakan akun Linux biasa dan terminal dalam desktop tersebut. Tidak diperlukan ADB.
2. Gunakan berkas `out/userland/orca-userland-arm64.tar.gz` dari [hasil perakitan](#merakit-paket). Sediakan sekitar 650 MiB untuk transfer, salinan privat dan ekstraksi di luar kebutuhan desktop. Salin arsip ke **UserLAnd INTERNAL** lewat pemilih dokumen Android sesuai [panduan transfer](https://github.com/CypherpunkArmory/UserLAnd/wiki/Importing-and-exporting-files-in-UserLAnd). Terminal sesi mengaksesnya sebagai `/storage/internal/orca-userland-arm64.tar.gz`.
3. Periksa `uname -m` dan `printf '%s\n' "$DISPLAY"`. Arsitektur yang diterima adalah `aarch64` atau `arm64`. Gunakan display lokal milik sesi, misalnya `:1`. Jika kosong, buka terminal di dalam desktop grafis.

## Menjalankan paket

Perintah berikut memeriksa arsip uji tanggal 29 Desember 2026, klien `qt-arm64-4cedde106598`. Untuk rakitan lain, ganti nilai `expected` dengan SHA-256 dari komputer perakit yang dipercaya. Checksum membantu mendeteksi kesalahan transfer. Asal berkas tetap perlu diperiksa.

```sh
(
  set -eu
  umask 077
  cd "$HOME"
  archive=/storage/internal/orca-userland-arm64.tar.gz
  expected=c1fa31a42cf3cb17ca431622fc13d855a92cf00155a5122eb677baa84d30f0d1
  dir=$(mktemp -d "$HOME/orca-test.XXXXXXXX")
  cp "$archive" "$dir/client.tar.gz"
  cd "$dir"
  printf '%s  client.tar.gz\n' "$expected" | sha256sum -c -
  tar -xzf client.tar.gz
  cd orca-userland
  printf 'Jalankan lagi dengan %s/run\n' "$PWD"
  ./run --check
  ./run
)
```

Catat jalur yang dicetak agar ekstraksi cukup dilakukan sekali. Jika jendela terpotong, jalankan berkas `run` yang sama dengan argumen `--compact` untuk skala 75%. Untuk keluar, tutup jendela ORCA dari desktop. Hentikan sesi lewat UserLAnd sesudah selesai.

## Cakupan pengujian

| Pengujian | Hasil yang dicari |
|---|---|
| `./run --check` | Checksum berkas, loader ARM64 dan koneksi Qt ke X11 lulus. Lanjutkan dengan uji Beranda. |
| [Navigasi](SHELL.md#navigasi) | Buka Setelan, Pusat Kontrol dan Notifikasi. Uji gestur dalam jendela atau klik ikon di bagian atas. |
| Berkas | Buat folder uji, tutup aplikasi dan buka lagi. Folder tetap ada di `~/.orca-userland/files`. |
| PIN | Pakai PIN khusus uji. Periksa kunci, buka kembali dan ulangi setelah memulai ulang klien. PIN hanya melindungi shell ORCA. |
| Kembali ke Android | Tutup jendela lalu hentikan sesi Linux. Pastikan aplikasi Android dapat dipakai kembali. |

Gunakan sesi khusus dengan data uji. Setelan, PIN, cache dan berkas berada di `~/.orca-userland` dan dipakai bersama oleh peluncuran berikutnya pada akun yang sama. Proses lain di akun itu dapat mengaksesnya. Peluncur menolak folder sesi berupa symlink atau dengan izin di luar `0700`. Bila pemeriksaan gagal, periksa lokasi dan izin direktori privat. Jangan memberikan izin global atau menjalankan aplikasi sebagai root.

Renderer Qt Quick memakai perangkat lunak. X11, VNC dan penjadwalan Android memengaruhi latensi. Data perangkat di Setelan berasal dari lingkungan yang dapat dibaca proses. Baterai, radio atau model dapat tidak tersedia. Profil ini tidak menyertakan layanan kamera, Firefox, terminal, kendali Ethernet QEMU, pemasang APK maupun Waydroid. Tampilan Kamera dapat melaporkan perangkat tidak tersedia.

Catat ID build, versi UserLAnd, distribusi, resolusi, hasil tiap skenario dan pesan kesalahan tanpa identitas unit atau PIN. Hasil sesi ini hanya menilai aplikasi. Boot kernel ORCA, akses penyimpanan, pengisian, suhu, GPU, kestabilan 60 Hz dan jalur pemulihan tetap mengikuti [kriteria uji fisik](RELEASE.md#prasyarat-uji-fisik). Keberhasilan sesi tidak memberi persetujuan penggantian Android.

## Hasil lokal 29 Desember 2026

Status implementasi `IN_PROGRESS`. Verifikasi klien `EMULATOR_TESTED`. Sesi UserLAnd pada Topaz `NOT_TESTED`.

Arsip berukuran 115.636.970 byte berisi 214 berkas biasa. Pemeriksaan SHA-256 dan kecocokan sumber lulus. Pengujian menjalankan loader musl dan klien melalui QEMU user ARM64 dengan Qt 6.12.1, XCB dan Xvnc 1.16.2 pada display privat. Adapter uji menjalankan program ARM64 dengan QEMU, sehingga penerjemahan jalur dan izin proses oleh UserLAnd di Android belum tercakup. Mode ringkas menampilkan Beranda, Berkas dan Pusat Kontrol. Pembuatan folder melalui papan ketik layar menghasilkan direktori berizin `0700`.

Pada uji Qt X11, proses pertama terhenti sebelum selesai. Uji ulang meluluskan pratinjau, operasi berkas, PIN dan halaman jaringan. Kasus gestur juga membuka inventaris pengembang dan gagal dengan basis data kosong. Setelah memakai inventaris 22 paket dari rootfs tervalidasi, pengujian gestur lulus tanpa perubahan kode. Profil pengguna tetap menonaktifkan pengelolaan paket. Dalam mode ringkas label tombol pembuatan folder dapat terbungkus menjadi dua baris.

## Merakit paket

Gunakan hasil [profil aplikasi ARM64](SHELL.md#profil-aplikasi-arm64) yang sesuai dengan sumber saat ini. Opsi `--waydroid-tools` boleh dihilangkan. Perakit menerima kedua profil dan hanya mengambil dependensi klien X11. Pilih direktori keluaran baru.

```sh
TMPDIR=/var/tmp python3 -B scripts/build/userland.py out/userland --shell out/phone
(cd out/userland && sha256sum -c SHA256SUMS)
```

[Perakit](../scripts/build/userland.py) memeriksa manifes, hash sumber, checksum dan dependensi ELF. Paket membawa loader musl, pustaka Alpine ARM64, plugin XCB, impor QML, data ICU dan font. [Peluncur](../system/userland/run.sh) menjalankan loader dengan jalur pustaka privat tanpa mengubah direktori sistem distribusi. Periksa [lisensi](NOTICE.md) sebelum mendistribusikan hasil rakitan. Git menyimpan sumber dan pengujian. Artefak lokal tetap di `out/`.

# Shell dan aplikasi

[Shell Qt Quick](../ui/shell/Main.qml) menyediakan Beranda, Berkas, Setelan dan Kamera. Firefox tersedia pada profil aplikasi dengan Wayland. [Pratinjau QEMU](QEMU.md) menjalankan klien ARM64 melalui linuxfb. Uji native menggunakan Qt offscreen atau Wayland dengan Weston.

## Navigasi

Gunakan sentuhan atau seret dengan tombol kiri tetikus. [Pengenal gestur](../ui/shell/Edges.qml) bekerja di dalam jendela shell.

| Gerakan | Hasil | Pintasan |
|---|---|---|
| Usap dari bawah ke atas | Tutup panel atau kembali ke Beranda. | `Esc` sesuai konteks |
| Usap dari bawah dan tahan 270 ms setelah melewati ambang | Buka daftar halaman terbaru. | `Alt+Up` |
| Geser mendatar pada bilah bawah | Berpindah di antara halaman yang pernah dibuka. | |
| Usap ke kanan dari tepi kiri | Naik satu folder atau kembali ke Beranda. | `Esc` |
| Tarik dari kiri atas | Buka [Notifikasi](../ui/shell/Notifications.qml). | `Alt+N` |
| Tarik dari kanan atas | Buka [Pusat Kontrol](../ui/shell/ControlCenter.qml). | `Alt+Down` |

Ketuk kartu untuk kembali ke halaman. Usap kartu ke atas untuk menghapusnya dari riwayat. Riwayat menyimpan nama halaman tanpa gambar layar atau isi Terminal. Menutup kartu tidak menghentikan proses Terminal yang masih berjalan.

## Status dan pengaturan

[Layar kunci](../ui/shell/LockScreen.qml) muncul sesudah log boot dan sebelum Beranda. Usap ke atas atau ketuk petunjuk di bagian bawah. Jika PIN sudah aktif, layar menampilkan papan angka. [Bilah status](../ui/shell/StatusStrip.qml) menampilkan jam, jaringan seluler, Wi-Fi dan baterai. Titik kecil menandai notifikasi baru saat layar terbuka. Ketuk atau tarik sudut kiri atas untuk Notifikasi dan kanan atas untuk Pusat Kontrol.

**Setelan → Zona waktu** menyediakan pencarian kota dan ID IANA, pilihan zona sistem serta offset tetap seperti `UTC+05:45` atau `GMT-0330`. Zona bernama mengikuti perubahan waktu musiman. Offset tetap tidak berubah. Format 12 atau 24 jam berlaku di layar kunci, Beranda dan riwayat notifikasi.

[Telemetri baterai](../ui/shell/Battery.h) membaca `power_supply` di luar thread tampilan setiap sepuluh detik. Tanda tanya berarti kapasitas tidak tersedia atau sumbernya ambigu. Indikator pengisian memerlukan status `Charging`. Ketuk **Baterai dan pengisian** untuk tegangan dan jumlah siklus bila tersedia.

Shell menyimpan 20 notifikasi terbaru di memori. Notifikasi baterai muncul pada 20% atau kurang di luar pengisian. Peringatan aktif kembali setelah daya melewati 25%. Usap ke kiri untuk menghapus satu notifikasi. **Jangan Ganggu** menyembunyikan banner dan mempertahankan daftar.

Pusat Kontrol memuat Jaringan, Jangan Ganggu dan pintasan Pengaturan. Tombol untuk mengunci muncul setelah [PIN layar](SECURITY.md#kunci-layar) diaktifkan. [Setelan](../ui/shell/Preferences.qml) menyediakan pencarian, pengaturan keamanan, tema, format jam, ukuran teks, pengurangan gerakan dan transparansi serta panduan gestur.

### Jaringan

[Halaman Jaringan](../ui/shell/NetworkSettings.qml) dapat dibuka dari Pusat Kontrol atau Setelan. Pada [QEMU dengan Ethernet virtual](QEMU.md#ethernet-virtual), tombol **Sambungkan** dan **Putuskan** mengontrol antarmuka virtio. Alamat IPv4 hanya ditampilkan setelah guest menerima dan memasang lease DHCP.

[Pembaca konektivitas](../ui/shell/Connectivity.h) memeriksa antarmuka Wi-Fi, HCI Bluetooth dan blokir `rfkill`. Ikon seluler membutuhkan status modem terdaftar serta sampel kualitas sinyal yang valid dan baru. Halaman Jaringan membedakan SIM belum terbaca, terkunci, bermasalah, mencari jaringan atau terdaftar.

Pada [Topaz grafis](USERDEBUG.md#layanan-profil-grafis), [klien D-Bus](../ui/shell/MobileRadio.h) menampilkan kontrol setelah layanan menemukan adaptor. Pilih jaringan untuk menyambung atau memutus Wi-Fi. Untuk data seluler, tunggu registrasi SIM lalu biarkan APN kosong untuk konfigurasi otomatis atau isi APN operator. Pencarian Bluetooth berlangsung hingga 18 detik. Cocokkan kode pada kedua perangkat sebelum menerima pemasangan. Keluar dari halaman atau mengunci layar membatalkan konfirmasi yang masih terbuka.

### Tentang ponsel

[Informasi sistem](../ui/shell/SystemInfo.h) membaca kernel dan arsitektur melalui `uname`, sistem dasar dari `os-release`, serta model dan board dari device tree, DMI atau properti produk yang tersedia. Nama `bengal` memerlukan bukti sistem seperti `ro.board.platform=bengal`. QEMU melaporkan `linux,dummy-virt`. Kolom tanpa data ditandai atau disembunyikan.

Perakit menulis identitas pratinjau ke `/etc/orca-release`. [Animasi boot](../ui/shell/BootScreen.qml) membaca `/run/orca/boot.log` dan menampilkan versi kernel selama 2,6 detik atau 0,8 detik dengan pengurangan gerakan. [Tentang ponsel](../ui/shell/AboutPhone.qml) menyimpan akses ke ringkasan sesi. Lihat [log serial](QEMU.md#diagnosis-boot) jika shell belum berjalan.

## Berkas dan Kamera

[Berkas](../ui/shell/Inventory.h) membuka direktori unduhan atau direktori `--files`. Gunakan pencarian untuk menyaring nama dalam folder saat ini. Filter diterapkan sebelum pembagian halaman berisi maksimal 64 entri. Halaman menempatkan folder lebih dahulu. Ketuk **+ Folder** untuk membuat direktori privat. Berkas biasa menampilkan ukuran dan waktu perubahan. Symlink dilewati. Untuk berkas `.apk`, lihat [alur pemasangan Android](ANDROID.md#pemasangan-dari-berkas).

[Kamera](../ui/shell/CameraPage.qml) memuat [Qt Multimedia](../ui/shell/CameraCapture.qml) saat halaman dibuka. Akses kamera memerlukan tindakan **Buka kamera**. Hasil foto disimpan di folder awal Berkas memakai nama unik. Pindah halaman, membuka panel atau mengunci layar melepaskan sesi kamera. Jika modul atau perangkat video tidak tersedia, aplikasi memberi keterangan. Sensor, ISP dan pengambilan foto pada ponsel belum teruji.

## Profil aplikasi ARM64

Paket [ponsel](../build/qt/phone.json) menambahkan Firefox, Qt Multimedia, ModemManager dan backend DRM Weston pada sysroot klien ARM64. [Alat Waydroid](../build/qt/waydroid.json) bersifat opsional. Paket dasar 22 komponen dan pratinjau grafis ringkas tetap terpisah. Perakit memeriksa SHA-256, tanda tangan Alpine, dependensi dan inventaris. Jalankan dengan [alat kompilasi](DEVELOPMENT_ENVIRONMENT.md) yang sesuai dan direktori sementara di disk dengan ruang beberapa GiB.

```sh
TMPDIR=/var/tmp python3 -B scripts/build/shell_arm64.py out/phone --fetch --phone-apps --waydroid-tools --test-rootfs out/rootfs --compositor host
(cd out/phone && sha256sum -c SHA256SUMS)
```

Tanpa `--waydroid-tools`, profil tetap menyertakan Firefox, Kamera dan layanan modem. Untuk build luring ganti `--fetch` dengan `--packages DIR --base-inputs DIR` sesuai [cache paket](QEMU.md#merakit-pratinjau). Artefak `orca-phone-runtime.tar` berisi lingkungan uji ARM64 dengan klien `usr/bin/orca-shell`. Hook paket dan layanan latar tidak dijalankan. Arsip tidak menyediakan image boot, akun pengguna siap pakai atau sesi Android.

[Peluncur](../ui/shell/AppServices.h) menampilkan Firefox bila berjalan sebagai pengguna biasa pada Wayland dan menemukan `/usr/bin/firefox`. Pengelolaan jendela dan pembatasan akses browser bergantung pada sesi Wayland dan sandbox sistem. Uji versi program belum memverifikasi navigasi web atau keamanan browser.

## Pengembangan native

Gunakan [rootfs tervalidasi](BUILD.md#rootfs-alpine) dan [alat Qt](DEVELOPMENT_ENVIRONMENT.md) yang sesuai. Opsi `--weston` menambahkan pengujian Wayland headless dengan Pixman pada soket sementara.

```sh
python3 -B scripts/build/shell_host.py out/rootfs out/shell --weston
python3 -B scripts/validation/check_build.py out/rootfs --shell out/shell
out/shell/orca-shell
```

Pengelola Paket Alpine disembunyikan dari Beranda standar. Opsi pengembangan `--package-root` menyediakan inventaris dan transaksi pada salinan Alpine terpisah. Gunakan `ORCA_QML_IMPORTS` untuk menunjuk direktori impor Qt tambahan yang memuat `QtMultimedia/qmldir` jika SDK multimedia berada di luar lokasi Qt bawaan.

### Transaksi paket

[Peluncur uji](../tests/integration/package_shell.py) menyiapkan salinan Alpine sementara, paket jq dan oniguruma serta indeks bertanda tangan. Cache memerlukan paket dasar dan tambahan, serta `APKINDEX.tar.gz` dengan SHA-256 `1929289d35876080211d46da104843cbbf095e8bd9af84b9764e3f9e190b1da5`.

```sh
python3 -B tests/integration/package_shell.py out/rootfs out/shell --offline out/package-cache --index out/package-cache/APKINDEX.tar.gz --check
```

Hilangkan `--check` untuk membuka jendela dan menguji **Pasang** serta **Hapus**. [PackageOps](../ui/shell/PackageOps.h) menjalankan satu transaksi apk tanpa jaringan, skrip atau commit hook. Batas operasi 60 detik dengan keluaran 16 KiB. Mode `--package-root` menolak pengguna root, target `/` dan kombinasi dengan `--database`. Perubahan salinan hilang saat sesi berakhir.

### Terminal

Opsi `--terminal` mengaktifkan [Terminal](../ui/shell/Terminal.h) pada host. Setiap perintah memakai proses `/bin/sh -c` baru dengan hak akses pengguna yang menjalankan shell. Baca [batas keamanan](SECURITY.md#terminal) sebelum mengaktifkannya. Terminal membatasi satu proses aktif, 1.024 karakter masukan, 16 KiB keluaran, 10 detik eksekusi dan 32 entri riwayat. Sesi tidak menyediakan PTY interaktif.

## Memori dan waktu antarbingkai

[Inventaris](../ui/shell/Inventory.h) memuat paling banyak 64 entri per halaman pada pekerja latar. Daftar dilepas saat halaman ditutup atau jendela disembunyikan. Pembaca memeriksa seluruh basis data apk hingga 8 MiB dengan batas baris 16 KiB.

[Pemantau memori](../ui/shell/Memory.h) membaca `MemAvailable`, `MemTotal` dan `VmRSS` setiap 30 detik saat jendela terlihat. Di bawah ambang terkecil antara 10% RAM dan 256 MiB, shell membatasi animasi, memakai panel pekat dan melepas latar yang tertutup. Efek kembali sesuai preferensi pada 125% ambang. Pusat Kontrol tidak menampilkan penggunaan RAM.

Pada 28 Desember 2026, [uji Qt](../tests/ui/shell_test.cpp) membuka dan menutup Paket sepuluh kali setelah pemanasan. Tabel mencatat selang [frameSwapped](https://doc.qt.io/qt-6/qquickwindow.html#frameSwapped) selama transisi dengan rendering perangkat lunak pada 390 × 760 piksel.

| Backend | Sampel | Median | Persentil ke-95 | RSS awal ke akhir |
|---|---:|---:|---:|---:|
| Qt offscreen | 293 | 15,86 ms | 29,75 ms | 73 ke 73 MiB |
| Weston headless | 249 | 17,56 ms | 33,47 ms | 78 ke 79 MiB |
| QEMU user ARM64 dan Weston | 46 | 126,21 ms | 490,87 ms | 205 ke 206 MiB |

Hasil ARM64 mencakup biaya emulasi. Pengukuran ini belum membuktikan 60 FPS yang konsisten, latensi sentuhan pada panel fisik atau konsumsi daya perangkat.

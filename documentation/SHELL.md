# Shell dan aplikasi

[Shell Qt Quick](../ui/shell/Main.qml) menyediakan Beranda, Berkas, Paket Alpine dan Setelan. [Pratinjau QEMU](QEMU.md) menjalankan klien ARM64 melalui linuxfb. Uji native menggunakan Qt offscreen atau Wayland dengan Weston.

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

[Bilah status](../ui/shell/StatusStrip.qml) menampilkan jam, jumlah notifikasi yang belum dibaca dan persentase baterai jika tersedia. [Pembaca baterai](../ui/shell/Battery.h) memeriksa `/sys/class/power_supply` setiap 60 detik saat jendela terlihat. Hanya satu baterai sistem dengan nilai valid 0 sampai 100 yang dapat ditampilkan. Status mengisi memerlukan `Charging`.

Shell menyimpan 20 notifikasi terbaru di memori. Notifikasi baterai muncul pada 20% atau kurang di luar pengisian. Peringatan aktif kembali setelah pengisian dimulai atau daya melewati 25%. Usap ke kiri untuk menghapus satu notifikasi. **Jangan Ganggu** menyembunyikan banner dan mempertahankan daftar.

Pusat Kontrol menyediakan tema gelap, pengurangan gerakan dan transparansi, serta pintasan. **Redupkan tampilan** memberi lapisan gelap hingga 45% pada jendela. Kecerahan fisik panel tetap sama. [Setelan](../ui/shell/Preferences.qml) juga menyediakan pencarian, format jam, ukuran teks dan panduan gestur.

### Jaringan

[Halaman Jaringan](../ui/shell/NetworkSettings.qml) dapat dibuka dari Pusat Kontrol atau Setelan. Pada [QEMU dengan Ethernet virtual](QEMU.md#ethernet-virtual), tombol **Sambungkan** dan **Putuskan** mengontrol antarmuka virtio. Alamat IPv4 hanya ditampilkan setelah guest menerima dan memasang lease DHCP.

[Pembaca konektivitas](../ui/shell/Connectivity.h) mendeteksi antarmuka Wi-Fi, HCI Bluetooth dan status blokir `rfkill` dari sysfs. Informasi diperbarui saat halaman terlihat. Pemindaian SSID, autentikasi Wi-Fi, pairing Bluetooth dan koneksi internet belum tersedia.

### Tentang ponsel

[Informasi sistem](../ui/shell/SystemInfo.h) membaca kernel dan arsitektur melalui `uname`, sistem dasar dari `os-release`, serta model dan board dari device tree, DMI atau properti produk yang tersedia. Nama `bengal` memerlukan bukti sistem seperti `ro.board.platform=bengal`. QEMU melaporkan `linux,dummy-virt`. Kolom tanpa data ditandai atau disembunyikan.

Perakit menulis identitas pratinjau ke `/etc/orca-release`. [Animasi boot](../ui/shell/BootScreen.qml) membaca `/run/orca/boot.log` dan menampilkan versi kernel selama 2,6 detik atau 0,8 detik dengan pengurangan gerakan. [Tentang ponsel](../ui/shell/AboutPhone.qml) menyimpan akses ke ringkasan sesi. Lihat [log serial](QEMU.md#diagnosis-boot) jika shell belum berjalan.

## Pengembangan native

Gunakan [rootfs tervalidasi](BUILD.md#rootfs-alpine) dan [alat Qt](DEVELOPMENT_ENVIRONMENT.md) yang sesuai. Opsi `--weston` menambahkan pengujian Wayland headless dengan Pixman pada soket sementara.

```sh
python3 -B scripts/build/shell_host.py out/rootfs out/shell --weston
python3 -B scripts/validation/check_build.py out/rootfs --shell out/shell
out/shell/orca-shell --database out/shell/installed --files documentation
```

Berkas menampilkan metadata dan isi direktori di bawah `--files`. Pembaca melewati symlink dan membatasi navigasi ke direktori awal. Paket Alpine membaca inventaris apk dari `--database` untuk menampilkan nama, deskripsi, arsitektur dan lisensi. Daftar juga mencakup pustaka dan alat sistem.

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

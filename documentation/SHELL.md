# Shell dan aplikasi

[Shell Qt Quick](../ui/shell/Main.qml) menyediakan Beranda, Berkas, Setelan dan Kamera. Firefox tersedia pada profil aplikasi dengan Wayland. [Pratinjau QEMU](QEMU.md) menjalankan klien ARM64 melalui linuxfb. Uji native menggunakan Qt offscreen atau Wayland dengan Weston.

## Jendela aplikasi

Sesi memakai compositor Wayland ORCA sesuai [D4](DECISIONS.md#d4-grafis). Firefox berjalan dalam proses terpisah dan menempati seluruh area di antara status sistem serta gestur bawah. Toolbar ORCA untuk judul Firefox, kembali, teks perantara, Enter dan Hapus dihapus agar hanya antarmuka aplikasi yang mengisi area tersebut. Gestur bawah membuka Beranda dan aplikasi terbaru. Permintaan dekorasi server mencegah bingkai desktop tambahan pada klien yang mendukung protokol itu.

Saat klien mengaktifkan text-input-v3, papan ketik ORCA membuka ruang di bawah jendela dan mengirim karakter langsung ke kolom aktif. Tidak ada kolom teks kedua untuk menyalin masukan. Beranda, panel sistem serta penguncian mencabut fokus klien. Mengunci layar tetap memutus klien sesuai batas sesi pengembangan.

Jendela mengikuti ukuran area kerja. Jika aplikasi desktop meminta ukuran minimum yang lebih besar, compositor mempertahankan rasio serta memetakan seluruh jendela agar kendali tidak terpotong. Antarmuka desktop Firefox tetap mempunyai batas penggunaan pada layar kecil. Kesiapan browser ARM64 serta kelancaran fisik mengikuti [hasil integrasi](INTEGRATION.md), terpisah dari pengujian compositor native.

## Tampilan

Beranda memakai grid empat kolom, atau tiga kolom pada jendela sempit, serta dock untuk aplikasi yang tersedia. Pencarian hanya menampilkan aplikasi yang terdaftar. Terminal dan pengelola paket memerlukan opsi pengembangan. Tidak ada ikon untuk aplikasi yang belum diimplementasikan.

Tema baru memakai permukaan arang dan pengelompokan baris di Setelan. Tema terang tetap tersedia. Preferensi yang telah tersimpan dipertahankan. Warna aksen menandai navigasi, kendali aktif dan fokus papan ketik. Enam ikon aplikasi memakai konstruksi SVG yang seragam, dengan bidang membulat, gradien dan pantulan pada simbol. Latar pesisir juga merupakan aset SVG ORCA. Font mengikuti paket sistem agar pratinjau dan rootfs memakai sumber yang dapat diverifikasi.

Layar kunci dan Notifikasi berbagi komponen jam dengan format 12 atau 24 jam. Layar PIN memakai tombol angka melingkar dan indikator digit. PIN tetap sepanjang 6–12 digit. Pintasan Kamera pada layar kunci meminta pembukaan kunci sebelum membuka aplikasi. Tidak ada panggilan darurat atau senter yang ditampilkan tanpa backend.

Panel kontrol dan keypad memakai salinan latar beresolusi rendah. Shell tidak menambahkan blur layar langsung. Animasi jendela mempertahankan perpindahan piksel utuh pada renderer perangkat lunak. Penskalaan jendela hanya digunakan pada backend grafis yang mendukungnya. Perubahan tampilan belum membuktikan akselerasi GPU atau kestabilan 60 Hz pada Topaz.

### Material kaca

[Material kaca](../ui/shell/GlassSurface.qml) diterapkan pada dock, pencarian Beranda, Pusat Kontrol, notifikasi, tombol layar kunci, latar aplikasi serta kelompok Setelan dan halaman rinciannya. Warna material mengikuti tema terang atau gelap. Latar aplikasi memakai tint lebih pekat tanpa kilau tepi agar teks tetap terbaca. Susunan serta area sentuh dipertahankan. Ikon dan teks Cari dipusatkan sebagai satu kelompok di dalam kapsul.

Pada scene graph perangkat keras, [shader ORCA](../ui/shell/shaders/glass.frag) membiaskan latar pesisir, menyaring lima sampel tekstur dan menghitung pantulan pada tepi membulat. Tekstur mengikuti posisi kendali pada jendela. Efek hanya mengambil latar SVG yang diketahui dan tidak merekam halaman aplikasi, PIN atau isi jendela lain. Tidak ada animasi material yang terus berjalan saat antarmuka diam.

Renderer perangkat lunak memakai permukaan transparan, gradien dan garis pantulan. Opsi **Kurangi transparansi** dan tekanan memori menggantinya dengan permukaan pekat serta melepas shader. Efek perangkat keras baru aktif bila renderer dapat memakainya. Status GPU fisik mengikuti [hasil integrasi](INTEGRATION.md#material-kaca-dan-perataan-pencarian).

[Manifes shader](../build/qt/glass.json) mencatat sumber, bundel QSB, versi pembuat dan checksum paket alat. Bundel berada dalam resource Qt dan tidak memerlukan compiler shader tambahan saat boot. Pembuatan ulang memakai `qsb` sesuai versi manifes.

```sh
qsb --glsl '100 es,120,150' --qsbversion 64 -o ui/shell/shaders/glass.frag.qsb ui/shell/shaders/glass.frag
python3 -B scripts/build/glass_shader.py
```

Jika sumber berubah, perbarui bundel dan kedua checksum dalam manifes. Perakit klien memeriksa pasangan sumber serta bundel sebelum kompilasi. Tiga uji unit memeriksa integritas, berkas yang hilang dan penolakan jalur di luar direktori shader.

### Gerak antarmuka

Profil gerak pada [shell](../ui/shell/Main.qml) mengatur durasi dan kurva perlambatan untuk perpindahan utama. Pada renderer perangkat keras, aplikasi berkembang dari bidang ikon yang diketuk dan kembali ke posisi ikon saat ditutup. Membuka kartu terbaru memakai bidang pratinjau sebagai titik awal. Navigasi rincian Setelan memakai perpindahan pendek dan perubahan opasitas.

| Interaksi | Durasi acuan | Perilaku |
|---|---|---|
| Buka dan tutup aplikasi | 380 dan 300 ms | Ekspansi dari ikon pada renderer perangkat keras. |
| Panel sistem | 320 ms | Perpindahan, perlambatan dan perubahan skala ringan. |
| Papan ketik | 260 ms | Masuk dari bawah dan dilepas setelah transisi keluar selesai. |
| Rincian halaman | 240 ms | Pergeseran pendek dan perubahan opasitas. |
| Banner masuk | 280 ms | Masuk dari atas dan ditutup ke arah yang sama. |
| Indikator volume | 220 ms masuk, 180 ms keluar | Kapsul vertikal berubah menjadi ramping dalam 300 ms saat tombol ditahan. |

Kartu terbaru dan notifikasi menggeser tetangganya setelah penghapusan. Gestur yang dibatalkan kembali ke posisi semula. Respons tekanan pada ikon, tombol kaca, tombol papan ketik, indikator PIN dan sakelar memakai perubahan kecil yang berhenti sesudah interaksi. Peralihan jam layar kunci ke papan PIN memakai perpindahan dan perubahan opasitas.

Opsi **Kurangi gerakan** menonaktifkan transisi utama dan respons skala. Tekanan memori serta backend perangkat lunak menonaktifkan transformasi spasial. Jalur CPU memakai posisi piksel utuh untuk perpindahan aplikasi. Durasi animasi tidak membuktikan kecepatan presentasi panel. Pengujian Topaz tetap diperlukan untuk menilai interval frame, sentuhan dan daya.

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

Ketuk kartu untuk kembali ke halaman. Usap kartu ke atas, atau tekan Delete saat kartu mendapat fokus, untuk menghapusnya dari riwayat. Kartu besar disusun bertumpuk mendatar dengan ikon dan nama aplikasi di atasnya. Geseran ke samping berhenti pada posisi kartu. Pengurangan gerakan menonaktifkan perubahan skala kartu. Menutup kartu tidak menghentikan proses Terminal yang masih berjalan.

Beranda tidak menyediakan tombol khusus aplikasi terbaru. Gunakan gestur bawah atau pintasan `Alt+Up`.
Tombol kembali pada bilah aplikasi hanya menampilkan chevron. Nama tindakannya tetap tersedia untuk pembaca layar.

[Pratinjau aplikasi terbaru](../ui/shell/RecentApps.qml) menyimpan paling banyak empat tangkapan halaman berukuran maksimal 400 × 860 piksel di memori. Rasio halaman dipertahankan dan Canvas memotong sudut gambar mengikuti kartu. Tidak ada berkas gambar yang ditulis. Isi Terminal dan halaman pengaturan PIN tidak direkam. Penguncian layar atau tekanan memori menghapus semua pratinjau. Jika tangkapan belum tersedia, kartu menampilkan ikon aplikasi dan tindakan membuka kembali.

## Status dan pengaturan

[Layar kunci](../ui/shell/LockScreen.qml) muncul sesudah log boot dan sebelum Beranda. Usap ke atas atau ketuk petunjuk di bagian bawah. Jika PIN sudah aktif, layar menampilkan papan angka. [Bilah status](../ui/shell/StatusStrip.qml) menampilkan jam, jaringan seluler, Wi-Fi dan baterai. Titik kecil menandai notifikasi baru saat layar terbuka. Ketuk atau tarik sudut kiri atas untuk Notifikasi dan kanan atas untuk Pusat Kontrol.

**Setelan → Zona waktu** menyediakan pencarian kota dan ID IANA, pilihan zona sistem serta offset tetap seperti `UTC+05:45` atau `GMT-0330`. Zona bernama mengikuti perubahan waktu musiman. Offset tetap tidak berubah. Format 12 atau 24 jam berlaku di layar kunci, Beranda dan riwayat notifikasi.

[Telemetri baterai](../ui/shell/Battery.h) membaca `power_supply` di luar thread tampilan setiap sepuluh detik. Tanda tanya berarti kapasitas tidak tersedia atau sumbernya ambigu. Indikator pengisian memerlukan status `Charging`. Ketuk **Baterai dan pengisian** untuk tegangan dan jumlah siklus bila tersedia.

Shell menyimpan 20 notifikasi terbaru di memori. Banner masuk menampilkan ikon aplikasi, asal dan ringkasan pada kartu kaca. Ketuk untuk membuka tujuan atau usap ke atas untuk menyembunyikannya. Notifikasi baterai muncul pada 20% atau kurang di luar pengisian. Peringatan aktif kembali setelah daya melewati 25%. Usap ke kiri untuk menghapus satu notifikasi, atau pilih **Bersihkan** untuk mengosongkan daftar. **Jangan Ganggu** menyembunyikan banner dan mempertahankan daftar. Tombol pengiriman notifikasi uji hanya tersedia di Setelan.

Pusat Kontrol dan Notifikasi ditutup melalui gestur bawah, ketukan pada latar atau `Esc`. Keduanya tidak memakai tombol X.

Pusat Kontrol menempatkan Wi-Fi dan seluler pada baris atas. Dua slider vertikal untuk kecerahan dan volume berada berdampingan di kanan Bluetooth serta Jangan Ganggu. Tema, penguncian dan Pengaturan berada di bawahnya. Ketuk nama radio untuk membuka rincian. Ikon radio dapat mengirim perubahan hanya saat backend tersedia. Statusnya tetap berasal dari laporan layanan. Tombol untuk mengunci muncul saat layanan [kunci layar](SECURITY.md#kunci-layar) siap, termasuk sebelum PIN diaktifkan.

[Kecerahan](../ui/shell/DisplayBrightness.h) memakai `brightness` dan `max_brightness` pada `/sys/class/backlight`. Pembacaan ulang memeriksa hasil penulisan. [Volume](../ui/shell/DeviceKeys.h) memakai kontrol playback ALSA `Master`, `Speaker` atau `PCM` pada kartu `hw:0` melalui pekerja latar. Nilai yang ditampilkan berasal dari pembacaan pengendali. Kedua slider dinonaktifkan dan diberi keterangan bila pengendali tidak tersedia. Pratinjau desktop tidak mengubah kecerahan atau mixer komputer. Pemutar media belum disediakan.

Pada rootfs grafis Topaz, [aturan udev](../system/userdebug/99-orca-controls.rules) memberikan akun `orca` akses ke atribut `brightness` dan node mixer `controlC0` dengan mode `0600`. Atribut pengendali lain serta node PCM tetap mengikuti izin sistem. Aturan berlaku saat perangkat ditambahkan atau berubah. Shell tetap berjalan tanpa hak root. Isi serta mode aturan diperiksa di dalam ext4 sebelum image dinyatakan valid.

[Indikator volume](../ui/shell/VolumeOverlay.qml) muncul di sisi kiri sesudah tombol volume diterima. Material kaca memuat level yang sudah dibaca. Menahan tombol selama 520 ms atau menekan tiga kali dalam rangkaian cepat merampingkan kapsul. Indikator menghilang setelah 1,6 detik tanpa penekanan dan tidak menutupi Pusat Kontrol. Saat ALSA belum tersedia, indikator menampilkan keterangan tanpa level buatan. Opsi pengurangan gerakan tetap berlaku.

[Setelan](../ui/shell/Preferences.qml) menyediakan pencarian, pengaturan keamanan, tema, format jam, ukuran teks, pengurangan gerakan dan transparansi, Jangan Ganggu serta panduan gestur. Wi-Fi, Bluetooth dan seluler mempunyai halaman rincian masing-masing. Informasi perangkat membuka model, board dan versi yang dibaca sistem.

### Jaringan

[Halaman Jaringan](../ui/shell/NetworkSettings.qml) dapat dibuka dari Pusat Kontrol atau Setelan. Pada [QEMU dengan Ethernet virtual](QEMU.md#ethernet-virtual), tombol **Sambungkan** dan **Putuskan** mengontrol antarmuka virtio. Alamat IPv4 hanya ditampilkan setelah guest menerima dan memasang lease DHCP.

[Pembaca konektivitas](../ui/shell/Connectivity.h) memeriksa antarmuka Wi-Fi, HCI Bluetooth dan blokir `rfkill`. Ikon seluler membutuhkan status modem terdaftar serta sampel kualitas sinyal yang valid dan baru. Halaman Jaringan membedakan SIM belum terbaca, terkunci, bermasalah, mencari jaringan atau terdaftar.

Pada [Topaz grafis](USERDEBUG.md#layanan-profil-grafis), [klien D-Bus](../ui/shell/MobileRadio.h) menampilkan kontrol setelah layanan menemukan adaptor. Pilih jaringan untuk menyambung atau memutus Wi-Fi. Untuk data seluler, tunggu registrasi SIM lalu biarkan APN kosong untuk konfigurasi otomatis atau isi APN operator. Pencarian Bluetooth berlangsung hingga 18 detik. Cocokkan kode pada kedua perangkat sebelum menerima pemasangan. Keluar dari halaman atau mengunci layar membatalkan konfirmasi yang masih terbuka.

### Tentang ponsel

[Informasi sistem](../ui/shell/SystemInfo.h) membaca kernel dan arsitektur melalui `uname`, sistem dasar dari `os-release`, serta model dan board dari device tree, DMI atau properti produk yang tersedia. Nama `bengal` memerlukan bukti sistem seperti `ro.board.platform=bengal`. QEMU melaporkan `linux,dummy-virt`. Kolom tanpa data ditandai atau disembunyikan.

Perakit menulis identitas pratinjau ke `/etc/orca-release`. [Animasi boot](../ui/shell/BootScreen.qml) membaca `/run/orca/boot.log` dan menampilkan versi kernel selama 2,6 detik atau 0,8 detik dengan pengurangan gerakan. [Tentang ponsel](../ui/shell/AboutPhone.qml) menyimpan akses ke ringkasan sesi. Lihat [log serial](QEMU.md#diagnosis-boot) jika shell belum berjalan.

## Berkas dan Kamera

[Berkas](../ui/shell/Inventory.h) membuka direktori unduhan atau direktori `--files`. Gunakan pencarian untuk menyaring nama dalam folder saat ini. Filter diterapkan sebelum pembagian halaman berisi maksimal 64 entri. Halaman menempatkan folder lebih dahulu. Ketuk **+ Folder** untuk membuat direktori privat. Berkas biasa menampilkan ukuran dan waktu perubahan. Symlink dilewati. Untuk berkas `.apk`, lihat [alur pemasangan Android](ANDROID.md#pemasangan-dari-berkas).

### Papan ketik sentuh

[Papan ketik](../ui/shell/SearchKeys.qml) dipakai bersama oleh Berkas, pencarian aplikasi, Setelan, zona waktu dan formulir jaringan. Susunan QWERTY menyediakan huruf, Shift satu karakter, angka, simbol, spasi dan hapus berulang saat ditahan. Tombol tidak mengambil fokus dari kolom masukan. Penggantian teks terpilih mempertahankan posisi kursor dan batas panjang kolom. Penghapusan tidak memisahkan pasangan surrogate UTF-16.

[Wadah papan ketik](../ui/shell/KeyboardPanel.qml) mengatur kemunculan dari bawah, ruang halaman dan pelepasan komponen setelah transisi selesai. Pengumpulan interval frame tetap aktif selama perpindahan.

Tinggi normal 244 piksel memuat baris **Pilih semua**, **Tempel** dan tombol sembunyikan. Pada ruang terbatas, baris tersebut disembunyikan dan empat baris tombol tetap mempunyai tinggi sentuh minimal 44 piksel. Tombol karakter menyesuaikan lebar layar. Kontrol Tempel mengikuti ketersediaan clipboard sesi. Papan ketik dilepas saat ditutup dan tidak menjalankan animasi berulang saat diam. Prediksi kata serta kamus belum tersedia.

Di Berkas, daftar hasil tetap terlihat di atas papan ketik bila ruang mencukupi. Pada jendela pendek, bilah folder dan daftar disembunyikan sementara agar kolom masukan tetap terlihat. **Cari** menerapkan filter segera dan menutup papan ketik. **Buat** menjalankan pembuatan folder dan tetap terbuka jika operasi gagal. Tombol sembunyikan dan `Esc` menutup papan ketik tanpa membuat folder. Membatalkan pembuatan folder mengembalikan filter pencarian sebelumnya.

### Kamera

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

Opsi `--terminal` mengaktifkan [Terminal](../ui/shell/Terminal.h). Sesi pengembangan Topaz memilih opsi ini pada akun `orca` dengan `no-new-privs`. Setiap perintah memakai proses `/bin/sh -c` baru dengan hak akses pengguna yang menjalankan shell. Baca [batas keamanan](SECURITY.md#terminal) sebelum mengaktifkannya. Terminal membatasi satu proses aktif, 1.024 karakter masukan, 16 KiB keluaran, 10 detik eksekusi dan 32 entri riwayat. Sesi tidak menyediakan PTY interaktif.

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

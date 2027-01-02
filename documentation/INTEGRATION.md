# Hasil integrasi ARM64

## Regresi boot sebelum rootfs dan UART Bluetooth, 2 Januari 2027

Run 53303771607 pada revisi 0ed76fd103a2282e9eb494d512809e61a77bbbc4
meluluskan tujuh job native. Uji fisik penguji gagal. Foto dan video 16,83 detik
berakhir pada registrasi pm8941_resin sekitar detik kernel 11,8. Rekaman
tidak mencapai penanda init atau rootfs dan tidak memperlihatkan panic.
Penguji melaporkan reset berulang dalam 5 sampai 30 detik sampai bootloader.
Penyebab reset perangkat belum terkonfirmasi. Baris registrasi input yang
terakhir terlihat belum membuktikan kerusakan driver tombol.

Koreksi phandle pada run tersebut memungkinkan UART Bluetooth terikat untuk
pertama kalinya pada profil native. Audit sumber menemukan bahwa adaptor
input menghapus IOMMU wrapper QUP untuk transfer FIFO, sedangkan compatible
qcom,geni-uart memilih GENI_SE_DMA. Penghapusan properti dmas hanya menghapus
deskripsi GPI dan tidak mengubah mode DMA internal serial engine. HCI serdev
membuka UART saat probe, sehingga jalur tersebut dapat berjalan sebelum
rootfs tersedia. Ketidakcocokan DMA dengan wrapper ini adalah cacat integrasi
yang dibuktikan dari sumber. Hubungannya dengan reset fisik masih HYPOTHESIS.

Overlay kini memilih compatible Topaz tersendiri dengan GENI_SE_FIFO,
operasi TX/RX FIFO dan tanpa alokasi maupun pemetaan DMA. Port tetap ttyHS
non-console dengan flow control. Descriptor UART upstream lain tetap DMA.
Penerima FIFO tersedia saat CONFIG_SERIAL_QCOM_GENI_CONSOLE dinonaktifkan.
Break dan SysRq konsol tidak menafsirkan byte biner pada port non-console.
Penanda UART power, setup, rx dan ready serta probe Bluetooth resources,
uart-open dan registered memberi titik pemeriksaan sebelum rootfs.
Tidak ada MAC, isi firmware atau identitas unit dalam penanda tersebut.

Patch menerapkan sumber Linux terkunci dan memeriksa digest input serta output.
Fixture host mengeksekusi fungsi RX produksi tanpa konsol serial, mencakup
FIFO kosong, penuh, kata parsial, byte NUL, 0xff dan pembuangan data error.
Pemilihan operasi FIFO dibandingkan dengan dua descriptor DMA upstream.
Tes dijalankan lagi terhadap pohon sumber yang sudah dipatch dalam build
kernel Topaz. Objek UART ikut dicatat dalam manifes kernel native.
Suite gabungan lokal menjalankan 480 tes dalam 503,351 detik, dengan hasil
OK dan satu tes dilewati. Fixture PAS, SNOC dan UART memakai sumber produksi
yang sudah dipatch. Semua port diterapkan ulang dari input upstream dengan
digest yang cocok dan tanpa fuzz.

Koreksi ini mempertahankan backend Adreno, fallback CPU, worker modem dan
batas DMA audio yang sudah ada. Keberhasilan boot, frame GPU dan fungsi
Bluetooth, modem serta audio tetap memerlukan pengujian fisik. Peringatan
OF tentang memory leak jika overlay dilepas tetap dicatat dan belum
menjadi bukti penyebab reset.

## Startup sesi dan pemasok radio native, 2 Januari 2027

Run 53290198865 pada revisi 738908893efe375e97b62493bed5c9fd3cd60631
meluluskan tujuh job native. Checksum artefak unduhan, kontainer boot, 745 entri
ext4, lima screenshot UI serta dua cold boot konsol diperiksa ulang pada host.
Laporan fisik penguji mengonfirmasi ORCA_NATIVE_TOPAZ_ROOT_CHECKED dan root
ext4 rw. Penolakan identity terdahulu sudah dilewati. Sesi native belum
menghasilkan penanda proses atau frame. Modem masih ditolak pada pemasok RPM,
Bluetooth pada L9 bersama dan ADSP pada reservasi. Wi-Fi belum memiliki
antarmuka ieee80211 dan ALSA belum memiliki kartu suara.

Pemeriksa sesi mewajibkan atribut resource di direktori sysfs perangkat
platform. Linux yang dikunci tidak mengekspor atribut tersebut. Fixture yang
meniru ABI sysfs asli mereproduksi penolakan display-or-input. Pemeriksa kini
mencocokkan binding simple-framebuffer, geometri dan rentang memori di
/proc/iomem dengan pemilik platform atau simpledrm. Duplikat, pemilik lain,
alamat tersembunyi serta rentang yang berubah tetap ditolak. Kegagalan
preflight disimpan sebelum start-stop-daemon berjalan dan diteruskan melalui
USB. Penolakan akses perangkat, direktori runtime, konsol serta exec kini
memiliki alasan tetap.

Overlay storage yang dikompilasi tanpa opsi simbol DTC tidak memiliki phandle
untuk clock-controller dan L9 yang belum direferensikan secara internal.
Tes lama memakai -@ sehingga tidak mereproduksi keluaran produksi. Phandle
lokal eksplisit kini direlokasi oleh OF, dan tes overlay memakai mode produksi.
Modem, Bluetooth dan ADSP dapat merujuk pemasok yang sama tanpa membuat
duplikat atau mengubah batas tegangan L9 panel.

Pemeriksa ADSP mengikuti extent reservasi ABL yang bernilai positif, sejajar
halaman, no-map dan tanpa reusable atau tumpang tindih. Ukuran tidak lagi
dipatok 30 MiB. Extent tetap harus cocok dengan reservasi Linux dan memblock
no-map. Loader upstream tetap membatasi segmen firmware ke extent tersebut
serta melakukan autentikasi PAS. Variasi ukuran fisik belum diketahui dari
laporan penguji. Penolakan baru membedakan referensi, atribut, extent dan
tumpang tindih agar penyebab berikutnya dapat dibaca. DMA audio tetap nonaktif.

Profil native kini memasang validator MDT64 dan worker modem yang sebelumnya
hanya tersedia pada sistem transisi. Worker berjalan terpisah dari startup UI,
dibatasi 45 detik dan hanya aktif pada opt-in Topaz. Firmware tetap berada
pada partisi perangkat yang dipasang baca saja. Nama symlink dibatasi ke
modem.mdt dan modem.b00 sampai modem.b99. Metadata, sumber UFS, opsi mount,
binding remoteproc dan keadaan offline diperiksa sebelum permintaan start.
Permintaan start tetap melalui kernel/PAS. Tidak ada firmware modem yang
diunduh atau didistribusikan. Status OpenRC, hasil penemuan ZAP dan tahap
modem kini tersedia di USB. Penolakan adaptor ikut dihitung dalam penghitung
kesalahan hardware.

Suite gabungan lokal menjalankan 478 tes dalam 513,093 detik dengan hasil
OK dan empat tes dilewati. Fixture C memakai libfdt dari sumber Linux terkunci.
Penerapan overlay storage tanpa -@ menerima phandle pemasok dan mempertahankan
IOMMU UFS/USB serta kepemilikan display. Fixture input, key, CPUFreq dan PMIC
juga lulus. Tes paket mengeksekusi makro build serta install sebenarnya memakai
compiler host. Validator, skrip, symlink firmware tetap dan layanan radio
ikut diperiksa. Hasil ini memiliki lingkup host dan fixture.

Perubahan ini masih memerlukan build ARM64 gabungan serta pengujian Topaz.
Keberhasilan fixture tidak membuktikan frame GPU native, koneksi SIM, Wi-Fi,
Bluetooth atau audio. Peringatan OF tentang memory leak saat overlay dilepas
tetap dicatat. Log fisik melewati peringatan itu sampai root rw. Pengikatan
cooling CPU0 juga masih gagal karena state 7 pada peta vendor melampaui
max_state 6 yang dilaporkan perangkat. Batas termal tidak diubah.

## Init native Topaz dan dependensi firmware, 2 Januari 2027

Run 53281242535 pada revisi 332e67a83febbf49aa50a240ec5658149abfad35
meluluskan tujuh job native. Arsip Topaz memiliki SHA-256
16e7d7b2bef26623f41151c76ae01885498565f0e5186b167eb0713a9c4b05c4.
Pemeriksaan lokal menerima checksum, pasangan Image dengan boot-v4, serta
isi dan metadata seluruh 743 entri ext4. Lima screenshot dan transisi UI
QEMU cocok dengan manifest. Hasil emulasi tersebut memakai raster CPU.

Laporan fisik penguji setelah pemasangan mencatat handshake serta balasan
USB debug, root ext4 baca saja, baterai dan status Charging. Adreno,
GPUCC dan GPU SMMU terikat. card1 dan renderD128 tersedia. Init mengulang
ORCA_NATIVE_TOPAZ_INIT_FAILED stage=identity. OpenRC, layanan penemuan
firmware dan compositor belum dimulai. Status boot fisik native adalah
PHYSICAL_DEVICE_TESTED dengan hasil gagal. Keberadaan render node belum
membuktikan presentasi frame atau akselerasi UI native.

Audit menemukan pembatas major root harus 8 dalam helper. Sumber Linux
7.3.11 pada block/partitions/core.c mengalokasikan BLOCK_EXT_MAJOR untuk
partisi di luar rentang minor disk. drivers/scsi/sd.c memakai 16 minor
per disk dan include/uapi/linux/major.h mendefinisikan major ekstensi 259.
Fixture lama memasangkan sda21 dengan 8:21 dan melewatkan kasus tersebut.
Dua regresi baru gagal pada pemeriksa lama. Koreksi menerima penomoran
dinamis dan tetap mencocokkan mountinfo, sysfs, stat root, binding UFS,
DEVTYPE, PARTNAME serta PARTN. Fixture utama kini memakai 259:0. Nomor
perangkat root fisik tidak disertakan dalam laporan USB sehingga penyebab
fisik ini tetap HYPOTHESIS sampai pengujian koreksi.

Init juga mempertahankan alasan tetap dari helper dalam log konsol serta
ring kernel. Pesan asing dari loader atau isi properti tidak diteruskan.
Sebanyak 25 tes helper dan init lulus, termasuk penomoran legacy, penomoran
dinamis, penolakan driver/partisi salah dan penyaringan pesan kegagalan.

Audit read-only atas BusyBox dalam ext4 yang diverifikasi menemukan 284
applet tanpa stat dan timeout. Path keduanya juga tidak ada. Layanan
firmware memakai stat -c dan /bin/busybox timeout, sehingga penemuan ZAP
akan terhambat sesudah init pulih. Konfigurasi mengaktifkan STAT,
FEATURE_STAT_FORMAT dan TIMEOUT. Pemeriksa arsip mewajibkan kedua path
menuju BusyBox yang sama. Layanan pemeriksaan Core menguji stat dan
timeout, termasuk penghentian proses, sebelum menandai kesiapan. Uji
ARM64 serta uji fisik setelah perubahan ini masih menunggu build baru.

SQE, symlink ZAP ke direktori runtime, helper metadata vendor, dmsetup,
libcrypto dan pustaka Mesa tersedia pada image sebelumnya. Perintah
shell lain dalam jalur startup native tersedia. Penolakan modem pada
RPM suppliers, Bluetooth pada batas L9 bersama dan ADSP pada reservasi
memori merupakan kegagalan adaptor kernel terpisah. Wi-Fi terikat tetapi
belum menghasilkan antarmuka ieee80211. Audio, modem, Bluetooth, kamera
dan layanan sensor lengkap belum dinyatakan aktif. Tidak ada operasi USB
atau penulisan perangkat dari proses audit dan koreksi ini.

## Integrasi boot dan backend Adreno native, 2 Januari 2027

Perubahan berikutnya menggabungkan koreksi pemeriksa board dan diagnosis init
sebelum OpenRC dengan backend GPU C++20. Helper mengidentifikasi render node
Adreno 610 serta kartu simpledrm, memberi izin sementara kepada akun orca,
lalu memulihkannya setelah sesi berakhir. Compositor memakai GLES2 dan DMA-BUF
untuk komposisi snapshot CPU. Kegagalan init atau presentasi mencoba memulihkan
framebuffer sebelum mengulang frame yang sama pada backend CPU. Penantian fence
serta event flip dibatasi satu detik. Kegagalan pemulihan framebuffer dilaporkan
sebagai ORCA_NATIVE_GPU_FALLBACK_FAILED. Panggilan driver dan teardown masih dapat
tertahan sehingga fallback terhadap seluruh kondisi hang belum terbukti.

Penemuan ZAP perangkat memakai mount baca saja, parser liblp terbatas serta
dmsetup readonly. Layanan dimulai sesudah debug dan memiliki tenggat 20 detik.
Kegagalan firmware tetap mengizinkan UI CPU. ZAP perangkat tidak dibundel.
SQE bersama sepanjang 34.188 byte diverifikasi dari sumber resmi sesuai digest
1c21b527d9183487cc550dabbb3f43e555df5a977a461934fc61f0635a9aa90c.
Autentikasi PAS dipertahankan. [Kontrak GPU](NATIVE_GPU.md) mencatat versi,
lisensi, batas parser dan jalur frame.

Enam uji GPU host lulus, kemudian keenamnya lulus ASan/UBSan. Shader produksi
mempertahankan alpha serta orientasi pada fixture software EGL, termasuk tekstur
setinggi 2.400 baris. Fallback menulis frame yang sama pada berkas CPU, sedangkan
kegagalan pemulihan tidak menulis frame CPU yang belum dapat ditampilkan.
Delapan belas regresi compositor lulus. Enam belas uji firmware lulus dan tujuh
uji parser juga lulus ASan/UBSan. Fixture tidak membuka node DRM, memasang
filesystem atau membuat pemetaan perangkat host.

Suite gabungan pada checkout HDD menjalankan 462 tes dalam 536,567 detik,
dengan 458 lulus, empat dilewati, nol kegagalan dan nol error. Satu kasus
memerlukan UID root dan tiga kasus kernel memerlukan sumber eksternal hasil
patch. Audit sumber Mesa 26.2.8 sesudah putaran tersebut memperbaiki verifier
agar memeriksa libgallium-26.2.8.so sesuai target EGL/GBM versi terkunci.
Empat tes image diulang dan lulus setelah koreksi. Diagnosis USB juga menerima
penanda ORCA_NATIVE_RENDERER sehingga mode yang dipilih tersedia lewat frames.
Pengulangan terarah USB meluluskan 21 tes.

Arsip Mesa cocok dengan SHA-256 58878dbad3a4bf7ec29639f5db8e2905631a52169729282a2f2614adf3cecbcf.
Konfigurasi Buildroot bersih dari checkout HDD menerima Freedreno, EGL, GLES,
GBM serta perangkat mapper tanpa LLVM, Vulkan, X11 atau Wayland target.
Compiler Kconfig host mencatat satu warning const dari sumber Buildroot upstream.
Lint workflow, sintaks shell dan pemeriksaan diff lulus. Pengulangan terarah
Core sempat gagal karena shell tidak memakai PATH compiler Rust terkunci.
Kegagalan tersebut dipertahankan dan pengulangan memakai lingkungan compiler
yang sama dengan suite gabungan meluluskan seluruh 31 tes Core/pengemasan. Tiga tes kontrak resep GPU juga lulus.

Raster aplikasi dan salinan scanout simpledrm tetap memakai CPU. Pengujian host
ini belum membuktikan boot native Topaz pulih, akses ZAP perangkat berhasil,
komposisi Adreno bekerja atau latensi membaik. Build ARM64 serta uji fisik paket
berikutnya tetap diperlukan. Wi-Fi, Bluetooth, modem, audio, kamera dan
kompatibilitas aplikasi belum diaktifkan pada profil native oleh perubahan ini.

Audit terakhir pada b68fa8c menemukan request BLKGETSIZE64 masih memakai
konversi implisit ke parameter int ioctl musl. Regresi prototipe musl
mereproduksi satu error overflow sebelum koreksi. Cast eksplisit dengan
pemeriksaan lebar int 32 bit kemudian meluluskan 17 tes firmware dan delapan
uji parser ASan/UBSan. Run native berikutnya menggantikan run revisi sebelumnya
pada cabang yang sama agar kompilasi penuh yang sudah kedaluwarsa dibatalkan.
Kegagalan awal serta log pengulangan dipertahankan pada bukti lokal.

## Boot native Topaz tertahan, 2 Januari 2027

Percobaan fisik paket run 53263282219 menampilkan konsol kernel dengan pesan sync_state() pending. UI native belum tampil. Pengguna melaporkan endpoint CDC ACM 0525:a4a7 terdeteksi, tetapi permintaan logs, status dan report kehabisan tenggat. Pemeriksaan HELLO baca saja dari host dengan tenggat tiga detik juga gagal. Hasil boot fisik profil native ini PHYSICAL_DEVICE_TESTED dengan hasil gagal. Foto tidak memperlihatkan baris init yang lebih awal sehingga belum memastikan tahap terakhirnya.

Pemeriksaan bootstrap menemukan batas pemindaian board hanya 256 entri. Device tree referensi Khaje yang telah digabung memuat 266 node langsung di /soc, sebelum properti sysfs dan overlay ORCA. Pemeriksaan terus memindai sesudah menemukan ST21 untuk menolak duplikat, sehingga batas kecil tersebut dapat menolak board yang benar dan menghentikan PID 1 sebelum OpenRC. Fixture 300 periferal mereproduksi penolakan board-or-root pada kode lama. Batas sekarang 1.024 entri, dengan penghentian langsung ketika anggaran habis. Pemeriksaan Khaje 518, board NFC, ST21 pada alamat 8, UFS userdata dan root ext4 awal baca saja tetap berlaku.

Init sekarang menulis tahap ke konsol serta ring kernel. Pada kegagalan, PID 1 mempertahankan root baca saja, menyiapkan direktori diagnosis pada tmpfs /run dan mencoba menjalankan protokol baca saja dengan opt-in lab yang sama. Penanda tahap diulang setiap sepuluh detik agar tidak tertutup pesan probe tertunda. Jalur normal dan gagal memulai daemon protokol sebelum pekerja snapshot membaca sysfs. Fixture memakai FIFO terblokir untuk memeriksa HELLO tetap merespons sementara SNAPSHOT belum tersedia. Jalur ini tidak menyediakan shell USB atau perintah tulis. Jika proc, sysfs, executable atau transport tidak tersedia, diagnosis USB tetap dapat gagal.

Koreksi ini diuji pada fixture host. Penolakan sebelum koreksi dan log uji disimpan di luar Git. Belum ada pengujian fisik sesudah koreksi. Hubungan batas pemindaian dengan macetnya unit perlu dikonfirmasi pada percobaan Topaz berikutnya. Kelulusan QEMU sebelumnya tetap berlaku untuk mesin virt dan tidak membuktikan kontrak board Topaz.

## Penemuan sumbu input native, 2 Januari 2027

Run 53257401878 pada revisi 736c8f7 meluluskan Core, sistem sumber ARM64, alat host, kernel virt, kernel Topaz dan perakitan image Topaz. Dua cold boot konsol mencapai OpenRC default. Uji grafis melewati pemeriksaan screenshot locked.ppm lalu kehabisan tenggat saat menunggu frame=home sesudah tap unlock. Arsip UI dengan SHA-256 2837d07af20d4c2a2d02c33f38ce29e757a033a062f0a1acd5ab98fcb419c5d0 cocok dengan metadata Actions. Screenshot lock berukuran 720 × 1600 memiliki SHA-256 fedda0cef180bd1fee3d8c5f4faa7241e1f63caf8048b3da97bb27c5ba8f0003 dan lulus pemeriksaan piksel halaman. Kegagalan terbaru terjadi sesudah presentasi layar kunci.

Pemeriksaan drivers/input/evdev.c dari arsip Linux terkunci mengonfirmasi EVIOCGABS dapat mengembalikan sukses dengan struktur nol untuk sumbu yang tidak didukung ketika perangkat memiliki tabel absinfo. Compositor sebelumnya mencoba sumbu multitouch lebih dahulu dan menerima hasil nol tersebut pada tablet absolut biasa. Rentang menjadi 0 sampai 0 sehingga koordinat positif terjepit ke tepi canvas. Fixture baru mereproduksi pemilihan sumbu yang keliru pada kode lama dan menyimpan kegagalan sebelum koreksi.

Compositor sekarang membaca bitmap kemampuan EVIOCGBIT sebelum memilih pasangan sumbu multitouch atau ABS_X dan ABS_Y. Kedua rentang harus naik. Penolakan metadata atau pasangan yang tidak lengkap menutup descriptor dan menghentikan pembukaan perangkat. Pointer relatif serta papan ketik tetap dapat memakai bitmap absolut kosong. Sebelas skenario fixture menguji tablet biasa, multitouch, kedua pasangan, rentang ber-offset, perangkat relatif, metadata gagal, rentang nol/terbalik dan pasangan tidak lengkap. Input melewati pembukaan produksi, translasi evdev serta pengiriman event ke channel surface nyata. Fixture tidak membuka perangkat keras.

Delapan belas tes compositor dan lima belas tes harness lulus pada host Linux x86_64. Fixture pembukaan input juga lulus dengan AddressSanitizer serta UndefinedBehaviorSanitizer. Suite gabungan menjalankan 423 tes dalam 430,215 detik, dengan 419 lulus, empat dilewati, nol kegagalan dan nol error. Satu kasus khusus root tidak berlaku pada host non-root dan tiga kasus kernel memerlukan pohon sumber eksternal yang sudah dipatch. Lint workflow serta pemeriksaan whitespace lulus. Harness mempertahankan tenggat 300 detik dan melaporkan penanda yang sedang ditunggu ketika tenggat habis. Pemeriksaan piksel, perbedaan halaman serta hasil Kalkulator tetap berlaku. Build dan pengulangan guest ARM64 setelah koreksi belum selesai pada pencatatan ini. Belum ada pengujian fisik atau akselerasi GPU native pada perubahan ini.

Pengulangan run 53263282219 pada revisi f94f8593e9eca091214bf33c72168f81ed27ab98 kemudian meluluskan ketujuh job pada 2 Januari 2027. Validasi umum run 53263282243 juga lulus. Sistem sumber C++20/Rust ARM64, alat host, kernel virt, kernel Topaz dan image Topaz berhasil dirakit. Dua cold boot konsol mencapai BusyBox PID 1, Core dan OpenRC default. Uji grafis menampilkan lock, menerima unlock ke Home, meluncurkan proses Kalkulator terpisah, menghasilkan 1 + 2 = 3, kembali ke Home dan membuka Setelan.

Setelah unduhan, kedua ZIP hasil boot dan UI cocok dengan ukuran serta SHA-256 metadata Actions. Digest ZIP boot adalah e65a2d0242c853d380411cdddd4dbfc7ef820b7442299709711e845dcf850ffa dan ZIP UI adalah 9e212c5b3db786c7b8106bb952d9b19703ea1706ac3611f757287265919670cc. Checksum internal, keterikatan revisi/sumber harness, resep QEMU, lima screenshot 720 × 1600, piksel masing-masing halaman, perubahan frame dan glyph hasil digit 3 lulus pemeriksaan ulang lokal. Status alur UI ini EMULATOR_TESTED pada QEMU ARM64 dengan raster CPU, tanpa disk atau jaringan. Boot fisik Topaz, GPU native dan keamanan produksi tetap NOT_TESTED.

## Sinkronisasi screenshot UI native, 2 Januari 2027

Run 53174331929 pada revisi ecf73fd meluluskan Core, sistem dasar C++20/Rust ARM64, alat host, kedua kernel dan perakitan image Topaz. Dua cold boot konsol mencapai OpenRC default. Boot grafis mengenali QEMU Virtio Tablet serta virtio_gpudrmfb, mencapai ORCA_NATIVE_UI_START, penanda frame pertama compositor dan ORCA_NATIVE_SYSTEM_UI frame=locked. Pemeriksaan screenshot kemudian gagal. Arsip UI dengan SHA-256 cce87933da09f0086d952f75dc72956870edb912e11ec364ae16b27264e3e4a5 diperiksa ulang terhadap metadata Actions. Semua 1.152.000 piksel locked.ppm berwarna hitam. Penanda log belum membuktikan frame sudah tampak pada scanout.

Harness sebelumnya memanggil pump dengan batas 150 ms sekali lalu mengambil satu gambar. Pembacaan serial dapat mengakhiri pump lebih awal. Sumber kernel terkunci menunda pelaporan halaman mmap fbdev melalui deferred I/O sebelum transfer VirtIO GPU. Koreksi menunggu screenshot yang memenuhi pemeriksaan piksel halaman dengan batas sepuluh detik dan tetap mengikuti tenggat VM. Geometri, ukuran, symlink, kesalahan QMP serta kegagalan guest langsung ditolak. Tampilan hitam atau gambar salah yang menetap tetap gagal dan screenshot terakhir disimpan.

Diagnosis ARM64 terpisah dengan kernel serta initramfs yang sama memperlihatkan frame parsial lalu gambar UI penuh. Screenshot berikutnya kembali memiliki persegi hitam 8 × 16 piksel di sudut kiri atas yang berkedip, sesuai kursor fbcon. Pengujian diagnosis memakai QEMU sumber historis yang inventarisnya diverifikasi terhadap revisi asal, dengan instruction counting untuk memisahkan waktu guest dari host yang lambat. Pengujian ini tidak diberi status integrasi produksi. Percobaan waktu host sebelumnya gagal mencapai penanda frame dalam tenggat dan tetap disimpan sebagai bukti.

Sesi lab sekarang meminta mode KD_GRAPHICS melalui opsi --tty /dev/tty0. Compositor hanya menerima konsol karakter dengan identitas Linux tty0 yang tepat setelah output fbdev berhasil dipetakan. Descriptor memakai O_NOFOLLOW, O_NOCTTY dan O_CLOEXEC. Mode asal dipertahankan dan dikembalikan saat cleanup. Kegagalan pengambilalihan menghentikan startup. Opsi tersebut ditolak untuk output headless. Helper Topaz yang sudah mengatur mode konsol tetap mempertahankan jalurnya sendiri. Tes syscall terisolasi memeriksa mode teks maupun grafis awal, pemulihan, penutupan descriptor dan kegagalan open, stat serta ioctl tanpa menyentuh konsol host.

Pemeriksaan posisi kontrol membedakan layar pembuka, Beranda dan Setelan yang mempunyai warna latar sama. Capture hasil Kalkulator juga menunggu piksel glyph 3 yang sudah diperiksa oleh verifikator. Tes host menjalankan compositor, System UI, runtime serta aplikasi nyata lalu mengonversi output RGBA menjadi PPM untuk memeriksa kesesuaian kontrak piksel dengan harness. Fixture penundaan menguji gambar hitam sebelum frame, data serial yang segera terbaca, halaman lama, hasil lama, tenggat dan kegagalan guest. Fixture tersebut tidak menyatakan boot VM berhasil.

Suite gabungan awal dihentikan setelah diagnosis menemukan konflik kursor agar perbaikan mode konsol turut diuji. Suite final menjalankan 421 tes dalam 374,569 detik dengan 417 lulus, empat dilewati, nol kegagalan dan nol error. Empat belas tes harness dan 17 tes compositor termasuk di dalamnya. Uji proses UI host mencakup lima pemeriksaan halaman serta hasil Kalkulator. Pemeriksaan sintaks Python, shell, lint workflow dan diff juga lulus. Uji ARM64 pada konfigurasi CI masih menunggu hasil. Tidak ada pengujian atau penulisan perangkat fisik dalam perubahan ini.

## Diagnosis boot UI native, 2 Januari 2027

Run 53168526925 untuk revisi 706a5bf meluluskan Core, userspace ARM64 C++20/Rust, alat host, kedua profil kernel dan image Topaz. Artefak konsol mencatat dua cold boot ARM64 sampai BusyBox PID 1 serta OpenRC default. Job boot kemudian gagal pada pengujian UI. Log grafis mencapai ORCA_NATIVE_DEFAULT_READY dan berhenti dengan ORCA_NATIVE_UI_FAILED sebelum penanda ORCA_NATIVE_UI_START. Belum ada frame System UI pada run tersebut.

SHA-256 arsip artefak UI adalah 2d9e6c811fa21c6a03b745db36e750142f4d891f2d103cce878d7cd33e639c61. Pemeriksaan artefak kernel, Image, konfigurasi tertanam, sumber serta inventaris objek lulus. Konfigurasi efektif menonaktifkan PCI dan menyediakan VIRTIO_MMIO, DRM_VIRTIO_GPU, VIRTIO_INPUT serta INPUT_EVDEV sebagai built-in. Harness grafis sebelumnya meminta virtio-gpu-pci dan virtio-tablet-pci. Akibatnya transport perangkat yang diminta tidak tersedia pada guest.

Koreksi harness memakai virtio-gpu-device dan virtio-tablet-device agar QEMU menghubungkannya ke transport MMIO yang dideskripsikan device tree. Opsi virtio-mmio.force-legacy=false memilih protokol modern yang diwajibkan driver virtio-input. Sumber QEMU 11.0.0 yang hash-nya cocok dengan resep masih mengaktifkan force-legacy secara bawaan. Profil tetap diskless, tanpa NIC, dengan geometri 720 × 1600. Tidak ada penghapusan pemeriksaan kegagalan atau perubahan batas keamanan aplikasi. Entri UI lab kini mencatat tahap tetap untuk pemeriksaan board, framebuffer, geometri, input, direktori runtime dan exec compositor. Harness mempertahankan penanda kegagalan serta tahap yang dibatasi dalam pesan error.

Regresi sebelum perbaikan mereproduksi pemilihan PCI yang keliru dan hilangnya tahap kegagalan. Setelah koreksi, delapan tes harness grafis lulus. Fixture shell menjalankan pemeriksaan awal produksi pada berkas uji tanpa akses perangkat. Fixture pipe menguji jalur penangkapan log dan memastikan teks lain serta escape terminal tidak disalin ke pesan error. Suite gabungan lokal menjalankan 413 tes dalam 430,330 detik dengan 409 lulus, empat dilewati, nol kegagalan dan nol error. Delapan tes harness diulang sesudah opsi modern difinalkan dan lulus. Empat belas tes konsol, lint workflow, sintaks Python/shell serta whitespace juga lulus. Pemeriksaan realisasi model QEMU dengan dumpdtb menerima kedua perangkat MMIO dan properti modern. Pemeriksaan tersebut berhenti sebelum CPU guest dijalankan dan tidak membuktikan frame grafis. Pengulangan grafis ARM64 setelah koreksi masih memerlukan hasil CI berikutnya. Tidak ada flash atau klaim akselerasi GPU fisik pada pekerjaan ini.

## Migrasi implementasi C++20 dan Rust, 1 Januari 2027

UI Toolkit, System UI, compositor dan raster dimigrasikan ke C++20. Kepemilikan descriptor, mapping, buffer serta worker memakai RAII. Core daya dan supervisor aplikasi dimigrasikan ke Rust. Header Framework serta C ABI tetap dipertahankan. Aplikasi C menjadi konsumen lintas bahasa yang ditautkan dan dijalankan oleh tes. Shim C kecil menangani layout libc/Linux dan jalur child sesudah fork menuju exec. Implementasi awal memakai panic=abort pada Rust serta tanpa exceptions/RTTI pada C++.

Uji diferensial host membandingkan 804 fixture daya serta 4.964 input metadata dengan implementasi C asal tanpa perbedaan. Pengujian arsip Core dan runtime bersama lulus dalam kedua urutan link. Regresi C++ mencakup enum tidak valid dari konsumen C, kebocoran descriptor, pemindahan kepemilikan serta batas buffer. Uji compositor terarah ASan/UBSan meluluskan 15 kasus. Bukti ini berlaku untuk Linux x86_64 dan belum memverifikasi ARM64 atau perangkat fisik.

Putaran suite gabungan awal menjalankan 387 tes dalam 681,838 detik dan mencatat satu kegagalan, dua error serta empat kasus dilewati. Kegagalan berasal dari tautan dokumentasi yang masih menuju sumber C yang telah dipindah. Kedua error adalah TimeoutExpired pada tenggat kompilasi host 30 detik. Tenggat build fixture menjadi 120 detik dan kegagalan menampilkan keluaran compiler yang dibatasi. Tenggat operasi aplikasi tetap sama. Log awal dipertahankan di luar Git.

Buildroot menerima konfigurasi compiler C++ dan bootstrap Rust pada pemeriksaan lokal yang bersih. Versi serta hash arsip host, standard library ARM64 musl dan sumber compiler cocok dengan resep rust/rust-bin dari Buildroot terkunci. Instalasi compiler host resmi beserta inventarisnya diverifikasi ulang. Profil ini memakai compiler Rust dan standard library target biner resmi. Kode ORCA dikompilasi dari sumber, tanpa crate eksternal. Tidak ada klaim bahwa compiler atau standard library Rust sudah dibangun ulang dari sumber.

Pengulangan suite gabungan menjalankan 411 tes dalam 548,040 detik dengan 407 lulus, empat dilewati, nol kegagalan dan nol error. Satu kasus khusus root tidak berlaku pada host non-root. Tiga kasus kernel memerlukan pohon sumber PAS/SNOC hasil patch yang tidak disediakan pada putaran ini. Semua tes migrasi Core, runtime, C ABI, compositor, UI, Terminal dan paket gabungan berjalan. Lint seluruh workflow, pemeriksaan konfigurasi bersih serta checksum keluarannya lulus. Status integrasi migrasi bahasa adalah INTEGRATION_TESTED pada host Linux x86_64. Kompilasi dan eksekusi ARM64 tetap memerlukan CI.

### Pengemasan alat host

Run 53161879794 pada revisi 952406d meluluskan Core, sistem sumber, alat host, kernel virt, kernel Topaz serta perakitan image Topaz. Job boot berhenti sebelum menjalankan QEMU karena inventaris alat host berubah setelah ekstraksi, walaupun checksum arsip lulus. Pemeriksaan arsip terdahulu menemukan normalisasi teks symlink bin/qemu-system dari ./qemu-system-aarch64 menjadi qemu-system-aarch64 oleh filter tar Python. Fixture kecil mereproduksi kegagalan inventaris sebelum perbaikan.

Ekstraksi kini mempertahankan teks symlink internal dan mode berkas sesudah pemeriksaan data_filter serta validasi containment target asli. Hash, inventaris, pemeriksaan revisi dan penolakan tar hardlink tetap berlaku. Lima belas tes pengemasan lulus, termasuk roundtrip mode baca saja, target symlink leksikal, penolakan tautan keluar dan mode berkas tidak aman. Audit arsip asli run 53161879794 kemudian meluluskan inventaris penuh 5.910 entri, terdiri dari 5.818 berkas dan 92 symlink, serta pemeriksaan versi QEMU 11.0.0 dan provider OpenSSL 3.5.10. SHA-256 host-tools.tar.gz adalah 0b65ec2e37e178b0394cf1287e7c4417501396c9d9dde64580ba7fc0002ad1b0. Harness memakai pemeriksa revisi historis yang dinyatakan eksplisit, sesudah mencocokkan kelima berkas sumber asli dengan digest dalam manifest. Kode produksi dan manifest payload tetap utuh. Hasil ini memverifikasi koreksi ekstraksi untuk payload terdahulu. Pengujian boot QEMU sesudah koreksi serta kompilasi ARM64 migrasi bahasa masih memerlukan hasil CI berikutnya. Tidak ada flash atau akses perangkat pada pekerjaan ini.

## Pemisahan dependensi main dan kegagalan pengemasan tar

Pada 1 Januari 2027, run 53149049888 untuk efed0df mengompilasi userspace ARM64 dan mengumpulkan legal-info. Pengemasan framework.tar gagal pada Python 3.12 karena TarInfo.replace melakukan deep copy atas pemilik arsip yang menyertakan BufferedWriter. Kernel serta validasi umum run 53149050119 lulus. Artefak rootfs parsial tidak dinyatakan sebagai build lengkap.

Perbaikan menormalisasi metadata dengan deep=False dan menambah uji yang menulis serta membaca arsip nyata. Log unduhan dipertahankan dengan SHA-256 arsip konsol 73e601c1d3bda88df58f2cae594c6316e1725498bf1a1541e9739d17bd14741d. Status koreksi lokal UNIT_TESTED. Build lengkap dan emulasi setelah koreksi masih memerlukan hasil run berikutnya.

Arahan untuk melepas basis distribusi mengeluarkan resolver APK, sysroot paket, shell Qt dan workflow rakitan lama dari main. Arsip sumber sebelum pemisahan dipertahankan di luar checkout dengan SHA-256 e8256c22e7dc89f824ac49b8c13daec7c34051701bc0b96735937bb1d2e63434 serta revisi Git de619145cc845f82a56502ae8b1727c87e7738fb. Pengujian khusus implementasi lama ikut dipensiunkan. Uji driver, protokol, batas keamanan, runtime, compositor dan UI native dipertahankan. Tautan bukti historis menunjuk revisi asalnya.

Alat QEMU dan OpenSSL host juga dialihkan ke sumber upstream terkunci melalui Buildroot. Inventaris setiap berkas, mode, symlink, versi serta resep diverifikasi sebelum eksekusi. Ini masih memerlukan build host penuh di CI. Tidak ada penulisan ponsel, pengujian GPU native atau klaim fitur radio/multimedia yang aktif dalam perubahan ini.

## Integrasi native dan build sumber pertama

Commit `fc16b6a` memulai run `53138125652` pada 1 Januari 2027. Uji Core serta kernel `virt` lulus. Build sistem dasar mengompilasi toolchain, musl, BusyBox, OpenRC, Core dan raster sampai finalisasi, lalu gagal ketika Buildroot mengeksekusi `post-build.sh` yang tercatat mode 0644. Kegagalan dipertahankan dalam artefak log. Mode Git diperbaiki menjadi 0755 dan uji post-build kini mengeksekusi skrip secara langsung. Hasil itu belum menjadi rootfs atau boot native yang lulus.

Implementasi berikutnya menambah supervisor aplikasi C, compositor lokal, toolkit C, System UI awal serta bundle Kalkulator. Uji host menjalankan compositor, System UI dan Kalkulator sebagai proses nyata. Frame, pointer, fokus, lock, Home, arithmetic dan lifecycle diperiksa. Full suite lokal final menghasilkan 450 tes dalam 198,342 detik, dengan 449 lulus dan satu skip khusus root pada host nonroot. Pemeriksaan mode Git hook, penampilan log kegagalan serta timeout build ikut lulus. Konfigurasi Buildroot terbaru, lint workflow, sintaks shell dan whitespace lulus. ASan/UBSan lulus pada 14 uji compositor dan stress UI 20.000 iterasi. Runtime sanitizer serta lima arsip AArch64 dari SDK cache juga lulus inspeksi. Kompilasi arsip menggunakan SDK transisi dan belum membuktikan build sumber independen.

Run `53143605256` pada revisi `5c32f01` meluluskan validasi umum, Core dan kernel ARM64. Artefak kernel cocok dengan manifes serta checksum setelah transfer. Sistem dasar berhenti ketika GCC musl menolak lima konversi implisit request ioctl evdev ke parameter int. Runtime C dan pustaka surface sudah dikompilasi pada run itu, tetapi System UI serta boot belum tercapai. Regresi host dengan prototipe ioctl musl mereproduksi kelima error tanpa menonaktifkan warning. Koreksi memberi konversi eksplisit dengan pemeriksaan lebar int 32 bit. Sebelas sumber C lulus pemeriksaan sintaks AArch64 memakai header musl cache. Pemeriksaan Clang terpisah pada transport tetap mencatat warning signedness dari macro CMSG_NXTHDR header cache, sedangkan kompilasi GCC musl di CI untuk sumber tersebut lulus. Pemeriksaan sintaks tersebut belum membuktikan link atau boot hasil koreksi. Full suite setelah koreksi menghasilkan 451 tes dalam 173,508 detik, dengan 450 lulus dan satu skip khusus root.

UI ini memakai raster CPU, teks ASCII dan lock tanpa autentikasi. Aplikasi mempertahankan UID/GID pemanggil. Sandbox, format paket produksi, renderer GPU native, aplikasi lain serta integrasi Topaz tetap belum lengkap. Tidak ada flash atau perubahan partisi pada pekerjaan ini.

Pengujian 28 Desember 2026 mencakup kompilasi silang, perakitan Alpine, boot kernel ORCA pada QEMU dan pemuatan shell. Hasil berlaku untuk input yang direkam dalam manifes setiap run. Gunakan [panduan pengujian](TESTING.md) untuk menilai revisi lain.

## Fondasi platform independen, 1 Januari 2027

Cabang remote `alpine` terkonfirmasi pada `a043f16076121aa2b01f9563ec28094a80a3af32`. Nama `userland` sudah tidak ada pada pemeriksaan remote tersebut. Tidak ada rename atau force push yang dilakukan dari sesi pengembangan ini. `main` memperoleh jalur sistem sumber, sementara workflow APK dibatasi ke `alpine`. Sumber transisi tetap dipertahankan untuk regresi.

Core daya C serta header Framework eksperimental menyediakan inventaris sysfs dengan validitas bidang eksplisit. Adaptor Qt memakai modul C yang sama. Dua belas uji daya dan konsumen C++ lulus. Alat `orca-power` serta `liborca-core.a` dapat dibangun tanpa Qt. Raster referensi C lulus 15 uji, 2.000 kasus geometri serta 65.536 pasangan pembulatan pada fixture ASan/UBSan. Hasil Graphics berlaku untuk raster CPU host dan belum mencakup compositor, toolkit atau akselerasi perangkat.

Resep Buildroot 2026.11 serta OpenRC 0.64.3 dikunci berdasarkan arsip upstream. Konfigurasi ARM64 sumber lulus pada host. Audit memperbaiki seri patch OpenRC yang tidak cocok, hook keymap, entri SysV menggantung, izin set-id BusyBox dan tabel izin profil. Verifier menolak ABI, loader, dependensi, akun, tautan runtime serta artefak yang berubah. ELF sintetis pada uji parser tidak dieksekusi sebagai program.

Putaran integrasi lokal terakhir meluluskan seluruh 386 uji Python tanpa kasus dilewati. Uji Qt transisi terakhir mencatat 62 hasil lulus tanpa kasus dilewati. Percobaan awal Qt gagal karena direktori capture belum tersedia, lalu pengulangan dengan direktori nyata lulus. Kegagalan awal tetap disimpan bersama bukti uji.

Kompilasi penuh sistem sumber dan uji dua cold boot disiapkan pada workflow native. Status konfigurasi tidak membuktikan boot ARM64. Fondasi baru belum menyediakan rootfs grafis atau kontainer boot Topaz dan belum menggantikan sistem fisik. Lisensi umum userspace ORCA belum dipilih. Inventaris mencatat `NOASSERTION` dan hasil laboratorium belum menyatakan kesiapan rilis.

## Presentasi GPU dan tindak lanjut radio, 1 Januari 2027

### Uji fisik build 53116858329

Run `53116858329`, percobaan pertama, pada revisi `c238534ce981102d4942146c944cd05c161e8e02` meluluskan keempat job Topaz. Verifikasi setelah unduhan menerima digest arsip, manifes, konfigurasi kernel, konsistensi ext4 serta pasangan kernel dan rootfs. Kontainer boot sepanjang 26.750.976 byte memiliki SHA-256 `8af503b8d33fc374c23ef622354a13cd113a17d34c0f051bb8d1c9851ff8533e`. Rootfs grafis 2.147.483.648 byte memiliki SHA-256 `a79bc063d59a27060b2012ef95c085f070ab1afbbf2202310ad5e755cf3b5026`. Log Kbuild tidak memuat warning, error atau section mismatch.

**`PHYSICAL_DEVICE_TESTED` dengan presentasi GPU berhasil dan performa gagal.** Laporan penguji serta pembacaan langsung protokol USB ORCA mengonfirmasi identitas `topaz-userdebug-f9ac94b54bd2-qt-arm64-d5a8103588c3`. OpenRC mencapai runlevel `default` dengan root ext4 baca-tulis.

| Subsistem | Hasil fisik | Batas |
|---|---|---|
| Adreno | Qt Quick memakai OpenGL ES 3.2, Mesa 26.3.2 dan Freedreno FD610. Dua buffer 1080 × 2400 memakai pitch 4352 byte. Penanda frame pertama melalui DMA-BUF dan simpledrm muncul, lalu statistik frame terus bertambah tanpa fallback linuxfb pada laporan ini. | Presentasi GPU bekerja. Median interval 99–108 ms, sekitar 9–10 frame per detik, dengan P95 sekitar 132–149 ms belum memenuhi sasaran 60 Hz. CPU proses sekitar 21–29 persen. simpledrm tetap menyalin ke framebuffer ABL. |
| Bluetooth | Pemeriksa mengisolasi penolakan ke `Bluetooth compatible`. Register, clock, IRQ dan pinctrl UART dilaporkan terpisah. | HCI belum tersedia. Nilai kesalahan Bluetooth nol tidak menyatakan adaptor bekerja. |
| Modem | Tahap probe clock gagal dengan errno `-2`. Start ditolak karena remoteproc belum tersedia. | WWAN, SIM dan data seluler belum aktif. |
| Daya dan input | Kapasitas 98 persen, tegangan sekitar 4.434.000 µV, 83 siklus serta status USB `Charging` terbaca. Laporan FTS tidak mencatat kesalahan dan event volume bawah diterima. | Arus pengisian, akurasi gauge serta fungsi setiap tombol tetap memerlukan pengujian tersendiri. |
| Termal dan periferal lain | Lima zona termal dan satu IIO tersedia. Pengikatan cooling CPU0 ke trip 0 gagal dengan errno `-22`. | Wi-Fi, audio dan remoteproc belum terdaftar. Keberadaan antarmuka termal/IIO belum membuktikan seluruh sensor bekerja. Firefox belum diuji ulang dalam laporan ini. |

Pada revisi ini, callback presenter terhubung sebelum pengumpul `afterRendering`. Akibatnya nilai render sekitar 93–107 ms turut mencakup penyerahan perintah GL, penantian GPU, ioctl presentasi dan penantian event. Data tersebut belum mengisolasi biaya shader atau rasterisasi Qt. Angka refresh 60 Hz yang dilaporkan Qt tidak mengukur frame per detik atau scanout panel.

### Koreksi bandwidth dan binding

OPP GPU 320 MHz sebelumnya tidak memiliki `opp-peak-kBps`. Kode OPP Linux yang dikunci tidak memasang jalur interconnect OPP bila properti itu tidak tersedia. Referensi Khaje menempatkan OPP 320 MHz di indeks DDR 2 pada ketiga speed bin. Terjemahan kini memakai peak 4.273.437 kB/s dari tabel tersebut dan average 1.068.000 kB/s mengikuti perhitungan default KGSL 25 persen. Frekuensi GPU, level tegangan, mode panel dan batas suhu dipertahankan. Dampak pada kelancaran serta konsumsi daya belum diuji secara fisik.

Pengukuran presenter dipisah menjadi penyerahan perintah GL, tunggu GPU, ioctl KMS dan tunggu event flip. `glFinish` tetap mendahului pembacaan buffer oleh simpledrm. Sampel hanya dikumpulkan saat navigasi atau scrolling aktif, maksimal 240 per tahap. Alokasi frame awal dikeluarkan. Durasi penyerahan GL mencakup eksekusi perintah Qt yang tertunda dalam `beginExternalCommands`. Tunggu GPU mencakup pekerjaan scene dan blit, sedangkan event flip bukan ukuran scanout panel. Snapshot USB juga membaca frekuensi devfreq dan status runtime Adreno tanpa mengubah kebijakannya.

Overlay Bluetooth Khaje terkunci mengganti compatible menjadi `qcom,wcn3990` dan memakai properti `qcom,bt-*`. Validator kini menerima varian tepat itu dengan pemeriksaan GPIO 87, empat suplai PM6125 dan konfigurasi tegangan. Jalur `qca,wcn3990` mempertahankan pemeriksaan semula.

Provider clock RPM baru dalam overlay UFS sebelumnya tidak diberi label sehingga tidak memiliki phandle awal. Overlay radio kemudian mencoba menambah phandle pada node yang sudah ada. Implementasi overlay Linux melewati penggantian properti phandle pada target yang sudah ada, berbeda dengan fixture libfdt. Provider sekarang diberi label saat pertama dibuat dan pemakai supplier wajib mendapatkan phandle nonzero. Audit kelima rail radio menemukan pola yang sama pada L9, sehingga label awal dan pemeriksaan phandle juga diterapkan pada rail tersebut. Rentang suplai, autentikasi PAS serta sumber clock dipertahankan. Pengikatan dan fungsi RF masih memerlukan build serta pengujian perangkat baru.

### Diagnosis termal

Referensi vendor PM6125 meminta cooling CPU0 pada state 7 untuk trip 95 °C. Kernel upstream menolak pengikatan bila batas itu melampaui max_state aktual. Nilai max_state perangkat belum tersedia pada laporan ini, sehingga penyebab tersebut masih memerlukan konfirmasi. Batas trip, cooling dan kebijakan CPUFreq dipertahankan. Snapshot berikutnya membaca tipe zona, suhu, trip, pemetaan dan state CPU0/CPU4 yang dibatasi. Tujuh fixture diagnosis lulus, termasuk keluaran maksimum 10.191 byte dengan anggaran keseluruhan 32 trip dan 32 pemetaan. Fixture FIFO tetap memakai tenggat lima detik. Kasus maksimum memerlukan tenggat 15 detik pada host uji setelah timeout awal dipertahankan sebagai bukti.

### Pengujian koreksi

Sembilan skenario presenter lulus pada native serta ASan/UBSan. Fixture overlay GPU memeriksa peak dan average bandwidth setelah penggabungan DTBO produksi, lalu lulus native serta ASan/UBSan. Regresi terisolasi pada sumber OPP sebelumnya menolak ketiadaan bandwidth. Pengujian helper supplier serta overlay UFS mereproduksi phandle nol pada RPMCC dan L9 sebelum koreksi, lalu lulus setelah koreksi. Validator Bluetooth menerima kedua varian yang dikenal serta menolak mutasi suplai, konfigurasi dan compatible. Kompilasi sanitizer radio dengan optimasi O2 sempat melewati tenggat 90 detik, sedangkan pengulangan O0 lulus. Seluruh 21 port diterapkan ulang tanpa fuzz dan seluruh hash keluaran yang dikunci cocok.

Seluruh 311 uji unit Python lulus tanpa kasus yang dilewati pada sumber final, termasuk pemeriksaan helper supplier L9. Pemeriksaan workflow, sintaks shell dan whitespace lulus. Satu ResourceWarning dari fixture HTTPError negatif pada Python 3.14 masih tercatat. ShellCheck tidak tersedia pada host ini. Hasil tersebut berlaku untuk verifikasi lokal dan belum membuktikan perbaikan performa atau radio pada ponsel.

Seluruh 61 hasil Qt native offscreen pada tahap pengukuran GPU lulus tanpa kasus yang dilewati. Pengulangan awal kehilangan variabel `ORCA_DATABASE` dan gagal pada dua pemeriksaan paket. Pengulangan dengan fixture 22 paket terkunci lulus tanpa mengubah ekspektasi. Catatan kegagalan awal dipertahankan.

### Aplikasi layar penuh dan runtime Firefox

Jendela XDG Shell kini memakai lebar area kerja penuh. Header ORCA, tombol kembali, toolbar masukan serta kolom teks perantara Firefox dihapus. Browser mempertahankan kendalinya sendiri dan memakai gestur bawah untuk Beranda serta aplikasi terbaru. Tepi kiri diteruskan ke aplikasi. Jendela desktop yang meminta ukuran minimum lebih besar dipetakan utuh dengan rasio tetap, sehingga UI desktop tetap dapat mempunyai ukuran kendali yang lebih kecil. Perubahan ini belum menjadi antarmuka Firefox khusus ponsel.

Audit sumber Qt 6.12.1 menemukan bahwa `QWaylandOutput` dasar tidak memasang callback frame Qt Quick secara otomatis. Output diganti ke `QWaylandQuickOutput`. Pengujian klien memerlukan beberapa frame berurutan agar tampilan pertama tidak dianggap cukup. Skala output mengikuti device pixel ratio jendela. Override skala privat compositor dihapus dari lingkungan klien untuk menghindari pengalian skala kedua.

Masukan dikirim ke `QWaylandQuickItem` melalui event input method. Status enabled pada control permukaan mengatur kemunculan papan ketik. Percobaan memakai kelas C++ text-input-v3 secara langsung gagal pada link karena simbol tersebut tidak diekspor oleh pustaka Qt. Implementasi final memakai properti serta sinyal QObject yang disediakan control permukaan dan event input method item. API privat Qt tidak ditautkan.

Driver Gallium sebelumnya hanya tersedia pada jalur privat shell. Lapisan aplikasi kini memasang APK `mesa-dri-gallium` yang sama pada jalur sistem, sehingga closure Firefox menjadi 214 paket. Compiler ARM64 terkunci menghasilkan cache schema GLib, modul input GTK dan GdkPixbuf dalam sandbox offline. Dua pengulangan cache menghasilkan byte identik. Modul input GTK diarahkan ke Wayland. Loader ELF AArch64 untuk Firefox, libxul dan libdril serta 13 berkas layout lulus pemeriksaan. Sandbox Firefox tetap aktif. Penyebab sinyal 11 sebelumnya belum direproduksi atau dipastikan. Peluncuran dan navigasi browser pada Topaz masih memerlukan pengujian ulang.

### Diagnosis WLAN dan tahap audio

Port ath10k SNOC kini mencatat tahap probe, errno, pendaftaran lookup QMI dan penerimaan `FW_READY` memakai pesan tetap. Snapshot USB membedakan binding WLAN serta UART Bluetooth dari jumlah adaptor yang sudah muncul. `observed` menunjukkan penanda pernah tercatat pada boot itu. `unknown` tidak menyatakan tahap pasti gagal. Referensi resource WLAN tetap cocok dengan Khaje yang dikunci. Pemetaan firmware WLAN/BDF serta firmware Bluetooth spesifik ROM belum terbukti, sehingga tidak ada berkas firmware baru yang diambil atau disalin ke host. Tes injeksi kegagalan, sanitizer dan penerapan patch tanpa fuzz lulus.

Audio sebelumnya hanya menerjemahkan layanan GPR. Adaptor tambahan memvalidasi resource PAS ADSP, clock, LPI, SMP2P, IRQ dan reservasi Linux no-map 30 MiB sebelum menyiapkan binding upstream. GPR tetap tersedia bila pemeriksaan ADSP gagal. Sembilan uji unit, 10.811 pemeriksaan FDT serta 24 kasus helper supplier lulus native dan ASan/UBSan. Objek produksi AArch64 lulus tanpa diagnostik dan checkpatch mencatat nol error serta warning.

Firmware ADSP belum dipilih atau dijalankan. DMA, backend DAI, codec dan machine-card tetap belum lengkap. Perubahan ini belum menghasilkan kartu suara, playback atau rekaman. Startup otomatis DSP serta penulisan clock, regulator dan MMIO tidak ditambahkan. Tahap tersebut tetap diperlukan sebelum audio dapat dinyatakan tersedia.

## Integrasi Wayland dan perluasan driver, 1 Januari 2027

### Uji fisik build 53108406709

Run `53108406709`, percobaan pertama, pada revisi `d78ee6abaa9d149e3947e3de251d36b7df1f445d` meluluskan rootfs, Qt ARM64, kernel dan kontainer boot. Verifikasi lokal menerima digest ketiga arsip, manifes, konfigurasi kernel, konsistensi ext4, sumber dan pasangan rootfs dengan boot. Image grafis berukuran 2.147.483.648 byte dengan SHA-256 `52000ff743c723139c9a74fa8c09ec9e9b2a23beec1f61e1ffa3b24b86b636cc`. Kontainer boot berukuran 26.750.976 byte dengan SHA-256 `0add4dc3752d7f085177fb59cfd21079ec247fe8da7f493ce7622e5ced24f79d`. Log kompilasi kernel tidak memuat warning, error atau section mismatch.

**`PHYSICAL_DEVICE_TESTED` melalui laporan USB yang dikirim penguji.** Identitas `topaz-userdebug-1481bf631faa-qt-arm64-f50819444bd1` cocok dengan artefak terverifikasi. Laporan menunjukkan OpenRC `default`, root ext4 baca-tulis, USB high-speed dan sentuhan tanpa kesalahan dekoder. Pembacaan USB langsung dari sesi pengembangan berikutnya tidak menemukan antarmuka sebelum tenggat 12 detik. Fakta di bawah berasal dari laporan penguji tersebut.

| Subsistem | Hasil yang dilaporkan | Batas hasil |
|---|---|---|
| Adreno | Driver terikat pada `5900000`, `card1` dan `renderD128` tersedia. Qt membuat konteks OpenGL ES 3.2 dengan Mesa 26.3.2, vendor Freedreno serta renderer FD610. | Presentasi gagal saat impor DMA-BUF dengan EGL `12291`. Sesi berpindah ke linuxfb dan rasterisasi CPU. Eksekusi serta presentasi berkelanjutan pada GPU belum diterima. |
| Baterai dan pengisian | Kapasitas 100 persen, tegangan 4.455.000 µV, siklus 83, USB online dan status `Charging` terbaca. | Akurasi kapasitas, arus aktual serta proteksi pengisian memerlukan pengukuran independen. Driver tetap hanya membaca. |
| Wayland dan Firefox | Sesi grafis mencapai pengumpulan frame. Compositor melaporkan ketiadaan ekstensi `EGL_WL_bind_wayland_display`. Firefox berhenti dengan sinyal 11. | Peluncuran browser grafis belum berhasil. Baris versi Firefox di QEMU sebelumnya tidak membuktikan keberhasilan GUI. |
| Bluetooth dan modem | Adaptor menolak resource UART Bluetooth. Firmware modem lokal tersedia dari mount baca saja, sementara start berakhir dengan kode 1. | HCI, WWAN dan remoteproc belum terdaftar. Dua kesalahan remoteproc belum memiliki tahap spesifik dalam laporan ini. |
| WLAN, audio dan sensor | Tidak ada antarmuka Wi-Fi atau sound card. Lima zona termal serta satu IIO terdaftar. | Konfigurasi built-in dan jumlah kesalahan nol belum membuktikan fungsi subsistem. |

Median interval frame setelah fallback berada sekitar 46–55 ms dengan P95 sekitar 88–96 ms pada sampel yang dikirim. Pemakaian CPU proses sekitar 110–118 persen menunjukkan lebih dari satu inti ekuivalen selama sebagian pengukuran. Angka tersebut belum memenuhi sasaran 60 Hz dan tidak mengukur scanout panel.

### Koreksi setelah uji fisik

Impor linear 32-bit pada `fdl6_layout_image()` Mesa 26.3.2 menolak pitch yang tidak sejajar 64 byte. Permintaan buffer 1080 piksel pada simpledrm menghasilkan pitch 4320 byte. Presenter kini meminta penyimpanan selebar 1088 piksel, sementara ukuran framebuffer KMS, gambar EGL dan mode panel tetap 1080 × 2400. Pitch aktual serta ukuran buffer hasil driver diperiksa sebelum impor. Pitch di luar jangkauan atribut EGL juga ditolak. Tidak ada pembacaan balik gambar melalui CPU yang ditambahkan. simpledrm tetap melakukan penyalinan scanout, sehingga perubahan ini belum menjadi jalur native DSI.

**`UNIT_TESTED` untuk batas presenter.** Tujuh kasus memakai `TopazDisplay.h` produksi dengan DRM, EGL serta GLES yang dimock. Kasus mencakup pitch 4352, padding driver tambahan, pitch tidak sejajar, pitch terlalu kecil, ukuran buffer kurang, jangkauan EGL dan kegagalan impor. Ketujuhnya lulus pada native serta ASan dan UBSan. Versi sebelum koreksi mereproduksi kegagalan pada tahap impor. Pengujian ini belum membuktikan keberhasilan DMA-BUF atau presentasi frame fisik.

Sesi GPU kini memilih plugin Qt `linux-dmabuf-v1` yang tersedia pada APK terkunci. Plugin memakai impor DMA-BUF tanpa memerlukan `EGL_WL_bind_wayland_display`. Pemilihan berada di subshell GPU, sehingga fallback linuxfb mempertahankan `wl_shm`. Pemeriksaan APK dan pemuatan dependensi ELF AArch64 melalui QEMU user lulus. Pengujian loader awal memakai runtime lama yang belum memuat libwayland-server dan gagal karena mengambil pustaka host. Pengulangan dengan runtime privat lengkap lulus. Tidak ada sumber atau paket yang diganti untuk melewati pemeriksaan tersebut.

Lingkungan Firefox tidak lagi mewarisi jalur GBM, DRI dan pilihan buffer compositor privat. Diagnostik proses menguras sisa stderr saat proses berakhir dan hanya menyimpan 16 KiB pertama untuk klasifikasi. Log hanya memuat kategori tetap, jumlah byte dan kode keluar. Penyebab crash ARM64 sebelumnya masih belum diketahui. Sandbox tetap aktif.

Diagnosis radio memisahkan syarat UART Bluetooth dan mencetak properti resource publik yang dibatasi. Permintaan start modem mengembalikan alasan tetap ketika validasi berhenti. Empat belas tahap probe PAS kini mempertahankan errno asli serta jalur cleanup sambil mencatat tahap dan errno numerik. Injeksi 28 kegagalan pada fungsi probe produksi lulus. Autentikasi PAS, resource board dan persyaratan firmware tetap berlaku. Seluruh 21 port diterapkan ulang tanpa fuzz, dengan hash intermediate MDT serta hasil akhir PAS diperbarui pada manifes. Perubahan diagnosis ini belum memperbaiki penyebab fisik radio yang belum terisolasi.

Seluruh 298 uji unit Python lulus tanpa kasus yang dilewati pada pohon hasil patch terbaru. Lima belas kasus diagnostik USB mencakup kategori kegagalan, errno, pembatasan pesan dan penolakan teks privat. Uji negatif HTTP masih mengeluarkan `ResourceWarning` pada Python 3.14 host. Log dipertahankan. Pemeriksaan workflow, sintaks shell dan whitespace lulus. Build ARM64 dan uji fisik revisi koreksi masih diperlukan.

**`INTEGRATION_TESTED` pada native x86_64 untuk revisi klien.** Seluruh 60 hasil Qt Test offscreen lulus tanpa kegagalan atau kasus yang dilewati. Pengujian terarah meluluskan 29 hasil, termasuk 25 baris kategori diagnostik serta siklus akhir stderr, batas 16 KiB dan reset saat proses dibuka kembali. Percobaan build fixture sempat kehilangan defines Qt akibat override flag kompilator. Perintah make standar memulihkan build tanpa perubahan sumber untuk melewati tes. Log awal dipertahankan. Hasil native ini belum mereproduksi atau membuktikan perbaikan crash Firefox 161.0.1 ARM64.

### Pemeriksaan sebelum build

Seluruh 283 uji unit Python pada revisi integrasi lulus tanpa kasus yang dilewati, menggunakan sumber kernel terkunci untuk fixture ADSP dan libfdt. Pemeriksaan workflow, sintaks shell dan whitespace lulus. Kedua DTB Topaz serta Tapas cocok dengan hash manifes. Uji negatif unduhan mengeluarkan satu `ResourceWarning` pembersihan objek HTTPError pada Python 3.14 host. Log tetap disimpan dan tidak memuat kegagalan kasus uji. Hasil build CI serta laporan fisik revisi integrasi tercantum di atas.

Profil grafis menambahkan server Qt Wayland Compositor pada proses shell dan paket Firefox ARM64 bertanda tangan. Resolver memeriksa tepat 213 paket gabungan dari sistem dasar, layanan mobile dan lapisan browser. Image grafis memakai ext4 2 GiB, sementara profil konsol tetap 512 MiB. Setiap profil memeriksa ukuran berkas serta superblock. Dua font DejaVu yang sudah terkunci dalam runtime Qt disediakan juga pada direktori font sistem. Lingkungan aplikasi eksternal dibersihkan dari jalur Qt privat dan pemilihan backend layar milik compositor. Konfigurasi sandbox bawaan Firefox tidak dinonaktifkan.

**`INTEGRATION_TESTED` pada x86_64 untuk sesi Wayland.** Seluruh 34 hasil Qt Test offscreen lulus tanpa kegagalan atau kasus yang dilewati. Enam hasil uji terarah dan 24 uji unit boot juga lulus. Fixture klien terpisah memeriksa fokus, pointer, sentuhan, pelepasan saat lock dan urutan tombol alamat dasar. Fallback teks memakai modul compose dengan `NoProtocol` yang diperiksa eksplisit. Pengiriman commit text-input-v3 ke Firefox riil belum diuji.

Pemasangan Firefox pada salinan rootfs terisolasi memverifikasi checksum, tanda tangan dan metadata seluruh 110 APK tambahan. Resolver offline menerima 213 paket. Pemeriksaan loader Firefox serta libxul lulus, dan QEMU user menjalankan Firefox ARM64 dengan hasil `Mozilla Firefox 161.0.1`. QEMU mencatat kegagalan `CanCreateUserNamespace` dengan `EINVAL`, meski proses versi keluar 0. Hasil ini belum membuktikan browser grafis atau fungsi sandbox pada Topaz. Batas unduhan 8 MiB yang semula menggagalkan APK Firefox berhasil direproduksi, lalu diganti transfer streaming terbatas 256 MiB dengan checksum serta publikasi atomik.

Runtime privat Qt menambahkan QtMultimedia dan plugin FFmpeg dari paket yang dikunci pada lapisan phone. Sebanyak 20 uji unit lulus. Dua APK Multimedia diverifikasi tanda tangan serta metadatanya dan delapan berkas runtime cocok byte per byte. Pemilihan produksi menghasilkan 286 berkas, termasuk pustaka PulseAudio privat. Pemeriksaan dependensi ELF serta impor QML QtQuick dan QtMultimedia lulus melalui QEMU user memakai payload terpilih. Shell ARM64 cache pada pemeriksaan tersebut mendahului perubahan sumber terbaru. Kompilasi silang final serta fungsi kamera, speaker dan mikrofon fisik belum tercakup.

Pemeriksaan clipboard independen mereproduksi transfer selection sesudah lock pada implementasi awal walaupun fokus keyboard sudah kosong. Implementasi baru mencabut fokus seat serta memutus semua klien saat lock. Uji ulang menerima putusnya koneksi, daftar klien kosong dan tidak adanya transfer. Konsekuensinya Firefox harus dibuka kembali setelah unlock. Uji ini belum menguji scanout fisik setelah compositor dihentikan mendadak. Shell dan aplikasi masih memakai UID yang sama dengan akses node layar serta input, sehingga isolasi aplikasi penuh belum dijamin.

Lima port tambahan meliputi MDT64, binding WLAN Khaje, adaptor radio, adaptor layanan GPR dan descriptor ADSP beserta power domain audio. Seluruh 21 port diterapkan melalui perakit produksi tanpa fuzz dengan pemeriksaan hash hasil setiap tahap. Konfigurasi efektif userdebug menerima adaptor radio, audio, namespace pengguna dan opsi GPU baru. SHA-256 konfigurasi adalah `872d9812460733da5b9189e36a649648007d473b29e2034d5105d8e4d59953c6`.

Fixture produksi menguji overlay framebuffer, input, UFS, GPU, radio serta GPR. Rangkaian akhir lulus, termasuk 4.360 pemeriksaan GPR. Percobaan radio awal melewati tenggat fixture host sepuluh detik. Rangkaian akhir memakai optimisasi host dan tenggat 120 detik untuk fixture radio serta audio. Tenggat driver dan layanan perangkat tidak dilonggarkan. Catatan kegagalan awal dipertahankan.

Pemuat MDT64 mempertahankan jalur ELF32 dan autentikasi PAS. Layanan runtime memeriksa partisi UFS, metadata, batas reservasi serta kelengkapan segmen firmware lokal sebelum meminta start modem. Pencarian dan start berjalan dengan tenggat terpisah di latar belakang. Status `running` belum membuktikan registrasi SIM atau fungsi RF. Bluetooth memakai baud 2 Mbps yang dapat dibagi tepat oleh clock GENI tersedia. Firmware Bluetooth serta board WLAN yang cocok dengan Topaz belum terverifikasi.

Adaptor GPR memeriksa domain ADSP, kanal `adsp_apps`, layanan APM dan PRM serta supplier IOMMU. Descriptor PAS ADSP dan domain daya audio tersedia, tetapi pemilihan berkas firmware ADSP serta start belum diadaptasi. DMA APM dan backend DAI tetap nonaktif. Sound card, speaker serta mikrofon belum dapat dinyatakan berfungsi. CAMSS upstream belum memiliki kecocokan Khaje TFE530 yang terbukti. Nama keluarga sensor dari Android belum menetapkan model, bus, alamat dan urutan dayanya, sehingga driver sensor yang diperkirakan tidak dipaksakan.

## Uji USB build 53091437145, 1 Januari 2027

Run `53091437145`, percobaan pertama, untuk revisi `cb8dcfe1b099b1dbff475ef7071a528ab028618f` meluluskan rootfs, Qt ARM64, kernel dan paket boot. Pemeriksaan lokal menerima digest arsip, sumber, manifes, konfigurasi kernel tertanam, konsistensi ext4 serta pasangan rootfs dan boot. Log kernel tidak memuat peringatan atau kesalahan. Kegagalan USB pada beberapa transfer awal dipertahankan sebagai bukti. Transkrip pemasangan berikutnya mengonfirmasi penghapusan `userdata`, pengiriman dan penulisan seluruh 45 bagian rootfs, penulisan `boot_a` serta reboot. Slot `b` dan pemilihan slot dipertahankan. Pembacaan balik seluruh partisi belum dilakukan.

| Artefak | Byte | SHA-256 |
|---|---:|---|
| `userdata.ext4` | 536.870.912 | `3c78100432252a32670a4de3b2c2f4afedd9ddbc097887aa38dd296cf868c7f6` |
| `boot.img` | 26.681.344 | `e21694a1e41c7a1bbc1e8ac3b09cbb44076017157e0c51b8be4184fc0fdf48fe` |

**`PHYSICAL_DEVICE_TESTED` untuk boot, USB serta pembacaan sebagian telemetri daya.** Pembacaan langsung protokol USB ORCA pada uptime sekitar 309 detik menghasilkan laporan lengkap dengan SHA-256 `5046afefb0c91c811a91090f43c36635abd59551bf14d6cf4ea1a29b7fde22b8`. Identitas `topaz-userdebug-ac348892381a-qt-arm64-4581ac5e62d7` cocok dengan rootfs terverifikasi. Root ext4 terpasang baca-tulis dan OpenRC mencapai runlevel `default`.

| Subsistem | Pengamatan langsung | Batas hasil |
|---|---|---|
| GPUCC dan SMMU GPU | GPUCC Khaje terikat. SMMU GPU terikat dengan empat stream group dan lima context bank. Adaptor menyatakan DT Adreno 610.1 siap pada OPP 320 MHz. | Pengikatan supplier belum membuktikan eksekusi GPU. |
| Adreno dan tampilan | Probe Adreno gagal dengan `-22`. Node render tidak tersedia dan Qt memakai linuxfb, DRM dumb buffer serta rasterisasi CPU. | Akselerasi perangkat keras belum berhasil. Median interval frame sekitar 46,71–59,95 ms dan P95 105–117 ms pada laporan langsung. |
| Firmware | Shader ZAP lokal ditemukan melalui vendor baca saja. | Autentikasi dan eksekusi shader melalui DRM MSM belum terverifikasi. |
| Daya | SM5602 dan monitor pengisian terikat. Tegangan terbaca 4.444.000 µV, jumlah siklus 83, USB online dan status `Charging`. | Kapasitas belum terbaca. Pengukuran arus, laju pengisian, kecocokan baterai serta proteksi suhu belum diuji. Driver ORCA tetap membaca register saja. |
| Input | FTS tidak melaporkan kesalahan I²C atau dekoder. Power, resin dan GPIO terdaftar. Penghitung kedua arah volume tersedia. | Efek volume pada keluaran audio belum diuji karena sound card belum terdaftar. |
| Radio dan multimedia | Sound card, Wi-Fi, Bluetooth, WWAN dan remoteproc belum terdaftar. | Jumlah kesalahan nol tidak membuktikan subsistem aktif. |

### Koreksi inisialisasi GPU dan pembacaan kapasitas

Pesan kegagalan registrasi GPU cooling muncul sebelum probe Adreno gagal. Pemeriksaan alur sumber menunjukkan bahwa `msm_devfreq_init()` tidak meneruskan kegagalan cooling sebagai hasil probe. Pesan tersebut belum menetapkan penyebab kegagalan fatal `-22`. Konfigurasi yang terpasang belum memilih `DEVFREQ_THERMAL`. Koreksi memilih driver tersebut dan menyediakan dua sel cooling pada node GPU, dengan OPP tetap 320 MHz. Ini belum memvalidasi proteksi termal perangkat.

Tabel mesin `qcom_ubwc_config_get_data()` pada Linux terkunci belum memuat Khaje atau SM6225. Ketidakcocokan tersebut menghasilkan `-EINVAL` dan diteruskan oleh inisialisasi A6xx. Referensi GPU Khaje mengunci UBWC 1.0 dan highest bank bit 14. Patch menambahkan kedua compatible ke konfigurasi upstream yang sesuai serta mempertahankan pembacaan SMEM dan penanganan kesalahannya. Dugaan hubungan dengan kegagalan fisik masih perlu dibuktikan setelah pemasangan. Log baru membedakan tahap address space, core Adreno, GMU dan UBWC. Filter USB juga mempertahankan pesan UBWC.

Harness yang memakai tabel serta fungsi UBWC produksi mereproduksi penolakan Khaje sebelum koreksi dan lulus setelah koreksi pada native, ASan serta UBSan. Kasus mencakup kegagalan SMEM, mesin tidak dikenal, override bank bit dan kegagalan alokasi. Fixture overlay GPU produksi dengan properti cooling lulus pada native serta kedua sanitizer. Objek `msm_gpu`, `a6xx_gpu`, `ubwc_config` dan `devfreq_cooling` lulus kompilasi AArch64 tanpa diagnostik dengan konfigurasi efektif userdebug. Pemeriksaan ELF mengonfirmasi objek relocatable AArch64. Patch diterapkan tanpa fuzz pada salinan sumber yang cocok dengan checksum upstream. Hasil ini belum mencakup link Image atau eksekusi GPU fisik revisi baru.

Dekoder SOC SM5602 kini mempertahankan nilai pecahan sign-magnitude dan menjepit nilai positif di atas 100 persen sesuai referensi Xiaomi. Nilai sentinel, tanda negatif dan kegagalan kesiapan tetap ditolak. Diagnostik membedakan kesalahan transaksi dari sampel yang ditolak tanpa mencetak register mentah. Uji batas yang sebelumnya gagal, pemeriksaan domain dekoder, ASan, UBSan serta kompilasi AArch64 lulus. Sampel fisik yang menyebabkan kapasitas tidak terbaca belum tersedia, sehingga penyebab pada unit belum dipastikan.

## Uji USB build 53013369215, 1 Januari 2027

Run `53013369215` untuk revisi `c59a975d79de` meluluskan tahap rootfs, Qt ARM64, kernel dan perakitan boot. Ketiga arsip yang diperlukan cocok dengan digest GitHub. Pemeriksaan lokal juga meluluskan manifes, sumber, konfigurasi tertanam, ext4 dan pasangan rootfs dengan kontainer boot. Log kompilasi kernel tidak memuat peringatan atau kesalahan. Transkrip Fastboot mengonfirmasi penghapusan `userdata`, penulisan seluruh 45 bagian rootfs, penulisan `boot_a` dan reboot. Perintah tersebut mempertahankan slot `b`. Pembacaan balik seluruh partisi belum dilakukan.

**`PHYSICAL_DEVICE_TESTED` untuk boot dan USB, GPU belum aktif.** Laporan lengkap diterima langsung melalui protokol ORCA pada uptime sekitar 113 detik. Identitas rootfs cocok dengan manifes build. SHA-256 laporan adalah `a733690675be0a2728383b5f9700b2d702616a8b0622ca38daaa6d1dd071d4c7`. Laporan berikutnya mengonfirmasi UDC `configured` pada high-speed. Koneksi sempat tidak terlihat sebelum antarmuka ditemukan kembali.

| Subsistem | Pengamatan | Batas hasil |
|---|---|---|
| UFS dan init | Root ext4 `rw`, OpenRC `default`, sesi Qt serta CPUFreq dua klaster tersedia. | Persistensi setelah reboot berulang belum diuji. |
| Firmware GPU | Pemetaan vendor baca saja berhasil dan ZAP lokal ditemukan. Pencarian firmware selesai sebelum sesi grafis. | Autentikasi dan eksekusi shader melalui driver ORCA belum terverifikasi. |
| GPU | Adaptor menolak `GPU SMMU`. Render node Adreno tidak tersedia dan Qt memakai perangkat lunak melalui linuxfb serta DRM dumb buffer. | Penyebab subkondisi SMMU belum dibedakan oleh log build ini. |
| Waktu frame | Median antarbingkai 38,32–55,92 ms dan P95 98,01–123,96 ms pada laporan langsung. | Nilai refresh 60 Hz yang dilaporkan backend belum membuktikan 60 FPS atau scanout fisik. |
| Baterai dan pengisian | Bus SE1 dan SM5602 terikat. Kapasitas, tegangan serta jumlah siklus tidak dapat dibaca. Monitor BQ belum terikat. | Persentase dan status pengisian tetap tidak tersedia. Tidak ada penulisan parameter baterai atau pengisi daya. |
| Termal dan IIO | ADC5, ADC TM5 serta alarm PMIC terikat. Terdapat lima entri termal dan satu perangkat IIO. | Suhu aktual, kalibrasi, proteksi suhu dan sensor lain belum diuji. |
| Input | FTS tidak melaporkan kesalahan dekoder atau I²C. Tiga perangkat tombol dan IRQ terkait tersedia. | Keluaran audio serta efek tombol volume belum terverifikasi. |
| Multimedia dan radio | Sound card, Wi-Fi, Bluetooth, WWAN dan remoteproc belum terdaftar. | Konfigurasi driver built-in belum cukup untuk mengoperasikan perangkat tersebut. |

Referensi device tree pada commit `dde629307b13e953b8a91391de4ab022fc32b869` memakai compatible tunggal `qcom,qsmmu-v500`. Referensi yang lebih baru menambahkan `qcom,adreno-smmu` dengan resource GPU SMMU yang sama. Keduanya dicatat beserta checksum pada manifes. Validator kini menerima tepat dua daftar tersebut, dengan pemeriksaan board, register, clock, IRQ, jumlah stream serta context bank dan reservasi ZAP tetap aktif. Properti `interrupts-extended` ditolak agar tidak menggantikan IRQ yang telah diperiksa. Daftar compatible lama merupakan kandidat penyebab penolakan pada perangkat. Log fisik sebelumnya belum menunjukkan subkondisi yang gagal.

Diagnosis SMMU kini membedakan node atau simbol, compatible, jumlah stream serta context bank, ukuran sel, IRQ global, parent IRQ, register, daftar IRQ dan clock. Penolakan mencatat resource publik melalui path yang sudah ditentukan, panjang properti dan penanda compatible yang dikenal. Kelanjutan daftar IRQ dibatasi per delapan sel. Laporan USB mempertahankan 64 baris binding awal dengan batas 200 karakter per baris. Pesan kesiapan gauge dan remote wakeup yang berulang diringkas agar kesalahan probe monitor BQ tetap terlihat. Tidak ada dump device tree penuh.

Fixture produksi menguji kedua daftar compatible, mutasi seluruh sel register, IRQ serta clock, parent IRQ yang diwariskan dan penolakan IRQ extended. Uji native, ASan dan UBSan lulus. Fixture awal gagal karena offset node belum diperbarui sesudah properti parent ditambahkan. Offset tersebut sudah diperbaiki dan bukti kegagalan tetap disimpan di luar repositori. Objek GPU dan input lulus kompilasi AArch64 tanpa diagnostik memakai konfigurasi lokal terarah. Percobaan awal memakai lokasi header dan direktori keluaran yang salah, lalu diulang dengan cache sumber serta header generated yang sesuai. Objek SM5602 serta monitor BQ juga lulus kompilasi AArch64 tanpa diagnostik. Seluruh 195 uji unit, pemeriksaan sintaks shell, actionlint dan pemeriksaan whitespace lulus. Kompilasi Image dengan konfigurasi produksi serta pengujian GPU fisik masih diperlukan.

Pemeriksaan telemetri SM5602 kini menerima versi parameter common minimal 6 dan baterai minimal 1, sesuai profil Topaz publik. Bit inisialisasi serta penolakan nilai sentinel tetap berlaku. Batas tersebut menentukan kelayakan pembacaan dan belum memvalidasi kecocokan parameter dengan baterai terpasang. Monitor BQ menambahkan identitas PN 1 untuk SY6970D dan PN 4 untuk SC89890H dari referensi Xiaomi yang dikunci. Dekoder produksi memeriksa semua 256 nilai byte identitas dan status serta meneruskan kesalahan SMBus. Kedua driver tetap memakai pembacaan saja, tanpa REG0C, penulisan register atau inisialisasi ulang gauge. Identitas IC, versi parameter aktual, kapasitas dan status pengisian masih memerlukan verifikasi pada perangkat.

### Pengulangan unduhan toolchain

Run 53088623861 pada revisi 618bce55acb5 meluluskan rootfs dan Qt ARM64, lalu gagal sebelum kompilasi kernel karena koneksi unduhan paket LLVM direset. Artefak log tahap kernel merekam kegagalan TLS tersebut. Belum ada penulisan ke perangkat dari run ini.

Pengunduh kernel kini mencoba ulang maksimal tiga kali untuk kegagalan jaringan sementara dan status HTTP 429, 500, 502, 503 atau 504. Unduhan disimpan pada berkas sementara dan baru diterbitkan setelah SHA-256 cocok. Berkas tujuan yang sudah ada dipertahankan. Unduhan paket Ubuntu tetap dibatasi 32 MiB. Kesalahan checksum, batas ukuran, HTTPS dan HTTP permanen langsung menghentikan tahap. Enam uji tanpa jaringan mencakup transfer parsial, pemulihan koneksi, batas percobaan serta benturan berkas tujuan.

### Unduhan LLD pada tahap Qt

Run `53089941578` pada revisi `2c9bd55b1d81` meluluskan rootfs, lalu gagal ketika tahap Qt mengambil paket LLD. Traceback mencatat `OSError 101 Network is unreachable` dari pengunduh alat bersama. Log rinci run tersebut belum tersedia melalui API publik. Workflow kini menyimpan stdout dan stderr tahap userdebug sebagai artefak berretensi satu hari, termasuk saat tahap gagal.

Pengunduh bersama kini mengulang kegagalan jaringan sementara maksimal tiga kali, termasuk jaringan yang tidak terjangkau, dengan pemeriksaan TLS, batas ukuran dan checksum tetap aktif. Sertifikat yang ditolak, checksum salah dan HTTP permanen tidak diulang. Paket LLD, LLVM dan bc memakai endpoint HTTPS arsip Ubuntu. Ketiga unduhan dari endpoint baru diperiksa langsung dan memiliki SHA-256 yang sama dengan pin sebelumnya. Versi serta isi toolchain tidak berubah. Dua belas uji unduhan tanpa jaringan lulus.

## Migrasi metadata lab, 1 Januari 2027

Pemeriksa metadata memakai ML-DSA-87 melalui OpenSSL resmi, skema 2 dan konteks tetap `ORCA-lab-rootfs-v2`. Pemeriksa memvalidasi tipe kunci publik sebelum memeriksa tanda tangan dan tetap menerapkan pin SHA-256, target, ukuran, digest serta urutan metadata. Algoritme lama dan parameter lain ditolak tanpa jalur cadangan. Pilihan ini hanya mencakup pemeriksa metadata lab dan tidak menandatangani kontainer boot Topaz.

Dua belas uji migrasi lulus menggunakan OpenSSL host serta OpenSSL 3.5.10 dari bundel native yang dikunci. Pengujian mencakup tanda tangan yang berubah, skema lama, kunci berbeda, konteks keliru, metadata nonkanonis, symlink serta backend yang tidak tersedia. Sembilan uji penyiap alat memeriksa sumber paket, checksum, metadata APK, ELF, dependensi, pembatasan unduhan dan wrapper pustaka privat. Kunci privat pengujian hanya berada dalam memori. Verifikasi skema ini belum mencakup penandatanganan produksi atau penyimpanan urutan tepercaya. Seluruh 227 uji unit lulus dengan bundel OpenSSL terkunci. Penyiapan bundel dari cache terverifikasi serta pemeriksaan metadata pada tar rootfs nyata berukuran 13.957.120 byte juga lulus. Actionlint, sintaks shell dan pemeriksaan whitespace lulus. Hasil pemindaian ulang alert GitHub belum tersedia.

## Boot firmware dan perluasan driver, 1 Januari 2027

Run `52997923455` untuk revisi `e107ffffd8e3` meluluskan keempat tahap build Topaz. Digest arsip, manifes, sumber, konfigurasi tertanam, ext4 dan pasangan kontainer boot lulus verifikasi lokal. Fastboot mengonfirmasi penghapusan serta penulisan `userdata`, penulisan `boot_a` dan reboot. Slot `b` serta pemilihan slot dipertahankan.

**`PHYSICAL_DEVICE_TESTED` · antarmuka belum tercapai.** Foto sesudah pemasangan memperlihatkan pesan `sync_state() pending` dari clock serta interconnect sampai sekitar detik ke-19. Foto tidak memuat panic. Host menemukan antarmuka CDC ACM, tetapi permintaan status ORCA habis waktu tanpa balasan protokol yang lengkap. Bukti ini belum menetapkan tahap terakhir OpenRC atau penyebab tunggal boot tertahan.

Pemeriksaan sumber menemukan jalur tunggu udev pada `dmsetup create`. Bundel alat privat hanya memuat ELF dan pustakanya, sehingga aturan notifikasi device-mapper tidak tersedia. Pemanggilan dapat menunggu cookie udev sebelum skrip sesi mencapai Qt. Ini merupakan dugaan penyebab berdasarkan alur sumber dan masih memerlukan pembuktian lewat uji perangkat.

Koreksi memakai `--noudevsync --noudevrules`, pembuatan node eksplisit dan pemetaan tetap baca saja. Setiap alat mendapat batas lima detik, sedangkan sesi membatasi pencarian firmware pada 20 detik. Diagnostik USB dimulai setelah validasi board dan root, sebelum pencarian firmware. Kegagalan pencarian dicatat sebelum sesi mencoba renderer perangkat lunak. Pembersihan terbatas pada resource milik layanan. Autentikasi MDT, validasi metadata super dan pemasangan tanpa pemulihan jurnal dipertahankan.

**`UNIT_TESTED` untuk pengamanan boot dan klien USB.** Sembilan uji alat firmware dan 35 uji USBFS lulus. Pengujian mencakup tabel posisi, opsi tanpa udev, pelepasan resource milik layanan, urutan startup, pengulangan `EAGAIN`, respons awal `UNAVAILABLE` serta tenggat yang tidak diperpanjang. ELF `dmsetup` ARM64 dari image yang sudah diverifikasi menerima kedua opsi dengan kode keluar 0. BusyBox ARM64 dari image yang sama menghentikan perintah uji yang tertahan. Pengujian ELF memakai QEMU user dan tidak membuka partisi ponsel.

Layanan CDC memulai daemon sebelum pekerja snapshot. Uji daemon C native dengan pembacaan FIFO yang sengaja ditahan tetap menerima `HELLO`, mengembalikan `UNAVAILABLE` untuk snapshot yang belum tersedia dan mempertahankan satu penulis serta satu daemon. Laporan tambahan membatasi jumlah perangkat, status supplier dan kejadian kernel untuk termal, audio, radio serta IPC. Diagnostik daya membedakan ketidakhadiran antarmuka, client SE1 yang belum terikat dan nilai yang tidak dapat dibaca. Nama pengenal unik, kalibrasi serta pembacaan IIO mentah tidak disertakan.

Perluasan konfigurasi menambahkan dependensi audio, SoundWire, ADC5 dan termal, clock PMIC, SPI/DMA, media, NFC serta IPC. Pemeriksaan Kconfig efektif memakai sumber Linux terkunci. Adaptor PM6125 menghubungkan kanal suhu die ADC5 ke alarm termal setelah validasi resource dan jalur IRQ. Uji libfdt memeriksa penerimaan serta penolakan perubahan tersebut. Konfigurasi built-in belum membuktikan sound card, radio, kamera atau sensor fisik tersedia. Pemetaan board, firmware dan penerimaan per subsistem tetap diperlukan.

Pemeriksaan jalur daya menemukan bahwa monitor BQ2589x masih membawa dependensi IIO vendor meski driver ORCA hanya membaca SMBus. Properti itu kini dilepas bersama properti IIO gauge. Validasi client dipisahkan supaya satu node yang tidak cocok tidak menggagalkan pembaca lainnya. Resource bus, clock, IRQ dan parent GIC tetap wajib cocok. Pemeriksaan status inisialisasi dan revisi parameter SM5602 dipertahankan. Driver tetap memakai transaksi baca dan belum mengubah parameter pengisian. Pesan probe menjelaskan kegagalan registrasi atau pembacaan identitas tanpa mengambil data kalibrasi. Fixture libfdt dan harness persiapan produksi lulus pada native serta ASan dan UBSan. Adaptor, SM5602 dan monitor BQ2589x terkompilasi AArch64 dengan konfigurasi efektif yang sama, tanpa diagnostik. Perubahan ini memerlukan uji pembacaan persentase dan status pengisian pada Topaz.

Audit GPU mencocokkan resource Khaje dengan referensi Android yang dikunci. SMMU GPU Khaje memakai empat clock. Tata letak runtime dipertahankan, sementara binding dipisahkan dari kondisi SM6115 yang memakai tiga clock. Perbaikan indentasi YAML mendapat uji regresi. Penerapan patch tanpa fuzz, parsing YAML serta fixture GPU dengan ASan dan UBSan lulus. Validasi dokumen binding dan kompilasi schema memakai dtschema 2026.9 lulus untuk upstream serta hasil patch. Pohon mentah hasil overlay masih ditolak aturan upstream untuk nama node `kgsl-smmu@0x59a0000` dan dua rentang `reg`. Fixture terpisah memakai nama node dan satu rentang register sesuai schema untuk mengisolasi kontrak clock, dengan tujuh hasil sesuai ekspektasi. Proyeksi fixture tersebut tidak mengubah runtime. Hasil ini belum menetapkan kesesuaian penuh device tree, eksekusi shader atau 60 Hz pada ponsel.

**`COMPILED` untuk 22 objek AArch64 terarah.** Cakupan meliputi adaptor PMIC/input, ADC5, alarm PMIC, ADC TM5, TSENS, pembagi clock PMIC, ALSA, ASoC/QDSP6, APR, SoundWire, WCD937x, DMA BAM/GPI, SPI GENI, LPG, sysmon dan Q6V5 PAS. Pemeriksa mengonfirmasi ELF relocatable little-endian ARM64, simbol terdefinisi dan checksum. Tidak ada diagnostik kompilasi. Konfigurasi efektif memiliki SHA-256 `3fcc0fc727be18278c0cba379e2a7b944f7482961dc78550a2a2a2fef4fdc966`. Pengujian ini belum mencakup link Image penuh.

Seluruh 192 uji unit Python lulus, termasuk dua kasus diagnostik daya. Putaran sebelumnya mengalami satu timeout fixture `lpdump` saat kompilasi paralel. Uji terpisah lulus, kemudian batas waktu proses fixture dinaikkan dari lima menjadi 15 detik. Tenggat alat pada ponsel tetap lima detik. Log awal yang gagal dipertahankan di keluaran lokal. Pemeriksaan workflow dengan actionlint serta pemeriksaan whitespace lulus.

**`INTEGRATION_TESTED` untuk integrasi telemetri pada UI x86_64.** Rangkaian lengkap Qt Test dengan renderer perangkat lunak menghasilkan 30 hasil lulus tanpa kegagalan atau kasus yang dilewati, termasuk inisialisasi dan pembersihan. Lima kasus layanan pada bus D-Bus privat menghasilkan tujuh hasil lulus. Pengujian meliputi kesalahan baca baterai, radio yang tidak tersedia, perubahan daya yang ditolak, baca balik volume serta kecerahan, laporan renderer, PIN, gestur dan material kaca. Percobaan lengkap pertama gagal pada dua kasus paket karena variabel fixture database belum diisi. Pengujian ulang memakai database 22 paket dari rootfs terverifikasi dan lulus seluruhnya. Observer grafis awal yang gagal sudah diperbaiki dan log kegagalannya dipertahankan. Lint ketujuh QML yang berubah serta kompilasi native `main.cpp` lulus. Hasil ini belum membuktikan fungsi hardware ARM64 atau kestabilan frame pada Topaz.

### Kegagalan persiapan kernel pada CI

Run `53011216054` untuk revisi `56d2815fd123` meluluskan rootfs dan Qt ARM64. Tahap kernel berhenti setelah sekitar 47 detik, sebelum `out/kernel/build.log` tersedia, sehingga artefak kernel dan kontainer boot tidak dihasilkan. Endpoint log job menolak pembacaan tanpa autentikasi dengan HTTP 403. Anotasi hanya memuat kode keluar 1. Penyebab tahap persiapan belum terkonfirmasi dan build ini tidak dipasang ke perangkat.

Workflow kini merekam stdout serta stderr seluruh proses kernel ke artefak log tersendiri sejak awal perintah. `pipefail` mempertahankan kegagalan proses build ketika keluaran melewati `tee`. Artefak log memakai retensi satu hari dan tidak mengubah isi artefak kernel yang diverifikasi. Uji fixture kegagalan sebelum pembuatan direktori kernel memastikan teks kesalahan tersimpan dan kode keluar 23 tetap diteruskan.

Reproduksi persiapan pada salinan terisolasi meluluskan pinctrl dan seluruh 16 port tanpa fuzz. Sebanyak 33 sumber tersalin identik, 36 hash keluaran patch dan sembilan hash upstream cocok. Kelima URL Linux, pinctrl dan paket toolchain menjawab HEAD 200. Pemeriksaan tersebut belum menguji ulang transfer payload toolchain atau Kbuild, sehingga kegagalan CI belum tereproduksi. Seluruh 193 uji unit lokal dan actionlint lulus setelah penambahan pencatatan awal.

## Penolakan GPU KGSL dan pemetaan firmware vendor

Pada 31 Desember 2026, run `52991784607` untuk revisi `b9805333c863` menghasilkan kernel, rootfs grafis dan boot image yang lolos verifikasi manifes serta checksum. Fastboot mengonfirmasi penghapusan dan penulisan `userdata`, penulisan `boot_a` serta reboot. Slot `b` dan pemilihan slot dipertahankan. Laporan lengkap diterima melalui USB ORCA pada uptime sekitar 306 detik. SHA-256 laporan adalah `2ea07e393d0df7198c0676994251b81272bea0ef60d79ff5b3d37bed2e00d1e0`.

**`PHYSICAL_DEVICE_TESTED` · boot berhasil, GPU gagal aktif.** Root ext4 baca-tulis, sentuhan, CPUFreq dan perangkat tombol tersedia. Adaptor menolak `KGSL resource layout`. Layanan firmware mencapai tahap pembuatan pemetaan vendor, lalu gagal. Qt memakai linuxfb dan DRM dumb buffer. Median interval frame pada laporan berada sekitar 35–55 ms dengan P95 sekitar 80–85 ms. Angka tersebut merupakan sampel sesi perangkat lunak dan belum memenuhi target 60 Hz.

Pemeriksaan sumber menemukan dua kesalahan yang sesuai dengan laporan. Pemeriksa clock KGSL memakai indeks GCC 75 untuk `GCC_BIMC_GPU_AXI_CLK`, sementara header Khaje terkunci dan resource perangkat memakai indeks 3. Fixture lama mengulang nilai keliru itu. Pemeriksa serta fixture kini memakai indeks 3, dengan uji penolakan eksplisit terhadap indeks 75. Layanan firmware sebelumnya memberikan nama berkas kepada opsi `dmsetup --table`, yang menerima isi tabel. Perintah kini menggunakan argumen berkas posisi pada pemetaan baca saja. Validasi metadata liblp, batas sektor, pemasangan baca saja dan autentikasi MDT tetap berlaku.

**`COMPILED` dan `UNIT_TESTED` untuk koreksi.** Uji baru mereproduksi kedua kegagalan sebelum perubahan produksi. Sesudah koreksi, seluruh 173 uji unit Python dan uji overlay GPU dengan ASan serta UBSan lulus. Objek adaptor terkompilasi AArch64 tanpa diagnostik dengan flag Clang Kbuild yang tersimpan. Pemanggilan Kbuild awal berhenti karena linker LLD lokal tidak tersedia. Log kegagalan dipertahankan di luar repositori. Link Image dan eksekusi shader, render node serta presenter EGL pada perangkat masih memerlukan build CI dan uji fisik revisi koreksi.

## Rombakan tampilan shell, 31 Desember 2026

**`INTEGRATION_TESTED` pada x86_64.** Shell Qt 6.12.1 menjalankan Beranda, Setelan, Pusat Kontrol, Notifikasi, kartu aplikasi terbaru, layar kunci dan papan PIN dengan susunan baru. Pengujian offscreen dan Wayland pada Weston 16.0.93, keduanya dengan renderer perangkat lunak, masing-masing meluluskan seluruh 25 kasus Qt Test. Pengujian offscreen tambahan setelah penonaktifan cache gambar kartu juga meluluskan skenario desain baru beserta inisialisasi dan pembersihan. Seluruh 169 uji unit Python dan lint QML lulus. Lint tidak mencakup `CameraCapture.qml` karena SDK Qt Multimedia opsional belum tersedia pada lingkungan native.

Percobaan Wayland awal mencatat peringatan GDK saat pembersihan pada compositor headless tanpa seat. Pengujian ulang memakai `QT_QPA_PLATFORMTHEME=generic` meluluskan seluruh 25 kasus, berakhir dengan kode 0 dan tidak memuat peringatan tersebut. Pemilihan tema platform ini hanya berlaku pada proses pengujian. Integrasi papan ketik fisik pada sesi Wayland produksi masih memerlukan pengujian.

[Skenario desain](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/ui/shell_test.cpp) memeriksa grid dan dock berdasarkan aplikasi yang tersedia, pencarian aplikasi, tema gelap dan terang, pemisahan halaman Wi-Fi serta Bluetooth, penghentian inspeksi radio, batas empat pratinjau dan penghapusannya saat terkunci atau memori rendah. Pintasan Kamera tetap meminta pembukaan kunci. Papan PIN diuji pada ukuran 300 × 380, 360 × 800, 390 × 844 dan 430 × 932 piksel.

Tangkapan layar berasal dari klien native dengan direktori pengujian terisolasi. Informasi perangkat mengikuti komputer pengujian. Ikon aplikasi dan latar pesisir merupakan aset SVG ORCA. [Panduan shell](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/documentation/SHELL.md#tampilan) mencatat perilaku navigasi dan batas fitur.

**`NOT_TESTED` pada Topaz untuk revisi tampilan ini.** Kompilasi silang klien yang diperbarui, pemasangan di UFS dan evaluasi sentuhan serta frame fisik masih diperlukan. Hasil native tidak menetapkan status GPU, radio, kamera, biometrik atau target 60 Hz pada ponsel.

### Material kaca dan perataan pencarian

**`INTEGRATION_TESTED` pada x86_64.** Penambahan material kaca mempertahankan geometri halaman. Kelompok ikon serta teks Cari diuji terhadap titik tengah tombol dengan toleransi satu piksel. Seluruh 25 kasus Qt Test lulus pada offscreen dengan renderer perangkat lunak dan kode keluar 0. Seluruh 172 uji unit Python lulus.

Dua skenario `redesignedShell` dan `systemPanels` juga lulus melalui Wayland, Weston dengan renderer GL dan Qt RHI OpenGL pada GPU desktop. Qt Test melaporkan empat hasil lulus termasuk inisialisasi serta pembersihan dan berakhir dengan kode 0. Pemeriksaan memastikan shader telah dikompilasi tanpa log kesalahan, serta dilepas ketika pengurangan transparansi diaktifkan. Tangkapan layar mencakup dock, Pusat Kontrol, notifikasi, layar kunci dan PIN.

Shader merefraksi wallpaper SVG ORCA dengan penyaringan lima sampel dan pantulan tepi. Jalur CPU menggunakan gradien serta transparansi tanpa shader. Manifes sumber dan bundel QSB diperiksa sebelum perakitan. Ketiga uji integritas shader juga mencakup mutasi dan berkas yang hilang. Efek ini belum diuji pada GPU Adreno Topaz dan belum mengubah status akselerasi ponsel.

### Kartu aplikasi terbaru, ikon dan notifikasi

**`INTEGRATION_TESTED` pada x86_64.** Kartu aplikasi terbaru kini bertumpuk dengan pratinjau halaman maksimal 400 × 860 piksel, pemotongan sudut melalui Canvas serta ikon dan nama aplikasi di atas kartu. Uji memastikan Canvas memuat tangkapan Berkas yang sebenarnya. Batas empat gambar, penghapusan saat penguncian dan tekanan memori tetap diperiksa. Terminal serta halaman pengaturan PIN tetap dikecualikan.

Material kaca diperluas ke latar aplikasi, kelompok Setelan dan halaman rincian dengan warna yang mengikuti tema. Enam ikon aplikasi memakai SVG ORCA dengan konstruksi yang seragam. Banner masuk memakai ikon, asal dan ringkasan, serta dapat disembunyikan dengan usapan ke atas. Pusat Kontrol dan Notifikasi memakai gestur atau tombol Escape untuk menutup panel. Tombol X dan pengiriman notifikasi uji pada halaman Notifikasi dihapus. Tindakan uji tetap tersedia di Setelan.

Pengujian awal menemukan elemen Beranda terlihat melalui latar Setelan yang transparan serta masukan yang dapat diterima banner saat transisi keluar. Perbaikan menyembunyikan Beranda ketika aplikasi terbuka penuh, menonaktifkan masukan banner yang sedang ditutup dan memasukkan transisi banner ke status animasi. Bukti uji awal yang gagal dipertahankan pada keluaran lokal.

Setelah perbaikan, seluruh 25 kasus Qt Test offscreen lulus dengan kode keluar 0. Tiga skenario desain, panel dan gestur juga diuji terpisah dengan lima hasil lulus termasuk inisialisasi serta pembersihan. Dua skenario desain dan panel pada Wayland dengan OpenGL desktop melaporkan empat hasil lulus, shader tanpa kesalahan dan kode keluar 0. Seluruh 172 uji unit Python serta lint QML lulus. SDK Qt Multimedia opsional belum tersedia sehingga `CameraCapture.qml` tetap dikecualikan dari lint native.

Peninjauan gambar mencakup Beranda, tema terang dan gelap, kartu terbaru, banner masuk, Notifikasi serta Pusat Kontrol. Hasil ini memverifikasi klien desktop dan belum mencakup kompilasi ARM64, GPU Adreno atau kelancaran fisik pada Topaz.

### Papan ketik, gerak antarmuka dan slider perangkat

**`INTEGRATION_TESTED` pada x86_64.** Papan ketik bersama menangani seleksi, Shift, angka, clipboard dan hapus berulang. Alur Berkas membedakan pencarian, pembuatan folder, pembatalan serta penyembunyian papan ketik. Pengujian mencakup pasangan surrogate, batas panjang dan jendela 300 × 380 piksel. Tombol khusus aplikasi terbaru di Beranda dihapus. Gestur bawah dan pintasan tetap tersedia.

Aplikasi memakai transisi dari bidang ikon atau kartu terbaru pada backend grafis perangkat keras. Animasi meliputi rincian halaman, panel, papan ketik, notifikasi, kartu dan peralihan layar kunci ke PIN. Renderer perangkat lunak mempertahankan posisi piksel utuh. Pengurangan gerakan diuji secara eksplisit. Tombol kembali memakai chevron dengan nama aksesibilitas.

Pusat Kontrol memuat dua slider vertikal kecerahan dan volume. Backend membaca serta memeriksa kembali nilai backlight Linux dan ALSA. Tanpa pengendali, slider dinonaktifkan. Pengujian memakai backlight sementara serta objek mixer uji, sehingga tidak mengubah perangkat keras komputer. Indikator volume memakai kapsul kaca yang meramping saat tombol ditahan atau ditekan berulang. Pemeriksaan bentuk mencakup level penuh serta level yang tidak tersedia.

Audit pemasangan menemukan akun grafis belum mendapat izin ke atribut backlight dan node mixer. Rootfs kini menyertakan aturan udev terbatas untuk `brightness` serta `controlC0`, dengan pemilik `orca` dan mode `0600`. Uji konfigurasi memastikan isi aturan tersalin. Pemeriksa ext4 memverifikasi isi, pemilik dan mode sebelum publikasi. Izin node PCM tidak diperluas.

Seluruh 28 hasil Qt Test offscreen lulus dengan renderer perangkat lunak, tanpa kegagalan atau kasus yang dilewati. Uji awal slider menemukan nilai kembali ke nol saat penekanan tombol. Binding diperbaiki agar pelepasannya mempertahankan nilai terakhir. Log kegagalan awal tetap disimpan pada keluaran pengujian lokal. Seluruh 172 uji unit Python, lint QML dan actionlint lulus. `CameraCapture.qml` tetap memerlukan SDK Qt Multimedia opsional untuk lint native.

Empat skenario `displayControls`, `motionChoreography`, `redesignedShell` dan `systemPanels` juga lulus berurutan melalui Wayland serta OpenGL desktop. Qt Test melaporkan enam hasil lulus termasuk inisialisasi dan pembersihan, dengan kode keluar 0. Pengujian awal pada urutan tersebut menemukan instance shader berstatus `Uncompiled` saat metadata QSB telah diambil dari cache Qt. Penentuan jalur material kini menerima instance aktif tanpa kesalahan, sementara pemeriksaan integritas QSB tetap dilakukan sebelum kompilasi. Permukaan pengganti tidak lagi menumpuk pada shader yang sudah dimuat melalui cache. Log kegagalan awal dan pengujian ulang dipertahankan.

Hasil ini belum membuktikan fungsi mixer, pengendali backlight, gerak antarmuka atau material kaca pada Topaz. Build silang dan verifikasi fisik revisi ini dicatat terpisah sesudah tersedia. Target 60 Hz tetap terbuka.

## Dependensi kompilasi silang Topaz

Pada 31 Desember 2026, [run 52887377403](https://github.com/bromanprjkt/orca/actions/runs/52887377403) berhenti saat pengunduhan APK grafis dengan HTTP 404 sebelum kompilasi kernel. Pemeriksaan ulang indeks Alpine v3.25 `main/aarch64` menemukan revisi `1.2.6-r9` untuk `musl` dan `musl-dev`. Permintaan tanpa cache terhadap kedua arsip `1.2.6-r7` menghasilkan HTTP 404. Manifes rootfs, Qt dan toolchain kini merujuk ke satu revisi yang sama. Verifikasi tanda tangan APK, SHA-256 dan identitas resep tetap berlaku.

## Uji boot UFS Topaz

Pada 31 Desember 2026, [run 52835885830](https://github.com/bromanprjkt/orca/actions/runs/52835885830) untuk revisi `429e93c4339f` menghasilkan `boot.img` dan `userdata.ext4` grafis. Verifikasi arsip dan pasangan artefak lulus. Fastboot melaporkan penulisan `userdata` dan `boot_a` berhasil tanpa perubahan slot.

**`PHYSICAL_DEVICE_TESTED` · gagal.** Pada Topaz dengan panel IPS pengganti, log kernel menghilang sebelum banner OpenRC terlihat. Bagian bawah layar menampilkan pola putih bergerak di atas latar hitam. Host melaporkan kesalahan USB `-71` dan tidak menerima laporan ORCA. Tahap terakhir boot, hasil mount ext4 serta penyebab hilangnya tampilan belum diketahui.

Perubahan kernel berikutnya mempertahankan tegangan awal L4 dan L18, meminta bandwidth MDP ke DDR dan menghubungkan DWC3 ke SMMU serta regulator PM6125. Pemeriksaan lokal mencakup 57 objek AArch64 (`COMPILED`), penerapan overlay pada DTB referensi dan uji negatif jalur USB serta layar dengan ASan dan UBSan (`UNIT_TESTED`). [Penanda boot](USERDEBUG.md#diagnosis-sebelum-openrc) membedakan penemuan partisi, mount awal dan eksekusi init.

### Uji ulang dengan rootfs yang sama

Pada 31 Desember 2026, [run 52894417998](https://github.com/bromanprjkt/orca/actions/runs/52894417998) untuk revisi `e00e107adff4` menghasilkan kernel ARM64 berukuran 21.538.824 byte dan `boot.img` v4 berukuran 21.549.056 byte. SHA-256 image boot adalah `60d20a678aa7cf11499d62073c35b2f84c521e263272aa6145407d2f242727c8`. Fastboot mengonfirmasi penulisan `boot_a` dan reboot. Rootfs di UFS tetap berasal dari run `52835885830`. Pembaruan musl dalam artefak CI belum terpasang di perangkat.

**`PHYSICAL_DEVICE_TESTED` · gagal.** Teks awal kernel menghilang dan layar tetap hitam. Banner OpenRC tidak terlihat. Setelah kabel disambungkan kembali, host mencatat kegagalan membaca deskriptor USB dengan kode `-71`. Tidak ada laporan dari perangkat yang mengonfirmasi tahap boot terakhir. Pengujian berikutnya memisahkan diagnosis konsol dari permintaan daya VDDIO dengan [penanda khusus](USERDEBUG.md#diagnosis-sebelum-openrc).

### Uji dengan rootfs ext4 baru

Pada 31 Desember 2026, [run 52903478235](https://github.com/bromanprjkt/orca/actions/runs/52903478235) untuk revisi `6a4dc8114db0` menghasilkan Image ARM64 berukuran 21.538.824 byte. SHA-256 `boot.img` v4 berukuran 21.549.056 byte adalah `a15306c417197b61064757f3b1e7156a56e80307b74d1c04328091e7c59b2411`. SHA-256 rootfs ext4 berukuran 536.870.912 byte adalah `69b897db1f23eaf2f1d60b1fa62296d340c996622131633f6894088b897a4065`.

**`PHYSICAL_DEVICE_TESTED` · gagal.** Setelah penghapusan `userdata`, transfer pertama terputus saat pengiriman. Pada percobaan berikutnya Fastboot mengonfirmasi penulisan ext4 dan `boot_a` serta reboot. Setelah tampilan awal, layar tetap hitam. Teks kernel dan banner OpenRC tidak dapat diidentifikasi. Host mencatat kesalahan deskriptor USB `-71`. Tahap terakhir kernel dan status mount tidak diketahui.

### Perbandingan dengan boot dari RAM

Revisi `dfe6b3e` memakai Linux 7.3.11 dengan `rdinit=/init` pada initramfs dan `CONFIG_BLOCK=n`. Boot hingga OpenRC dan antarmuka Qt pada profil itu tidak menguji pengendali UFS. Profil `userdebug` memakai versi Linux yang sama dan bergantung pada SMMU, RPM, PHY, SCSI, GPT serta ext4 sebelum PID 1 dapat berjalan.

**`COMPILED` dan `UNIT_TESTED`.** Pemeriksaan lokal untuk [perubahan SMMU](TOPAZ.md#pemetaan-layar-selama-inisialisasi-smmu) mencakup 20 objek ARM64, penerapan overlay UFS dan GPU pada DTB referensi serta pengujian C dengan ASan dan UBSan. Uji negatif mencakup mask yang terlalu luas, bank di luar batas, konflik dengan UFS dan perubahan tabel interupsi.

### Konsol aktif saat menunggu UFS

Pada 31 Desember 2026, [run 52914942721](https://github.com/bromanprjkt/orca/actions/runs/52914942721) untuk revisi `0f63ec3d7009` menghasilkan `boot.img` sebesar 21.549.056 byte dengan SHA-256 `a6785caa946b4dda428d99b015b5f6f6d42435efd11096e2536a0aa9ddb66085`. Uji mengganti `boot_a` dan mempertahankan rootfs ext4 dari run `52903478235`.

**`PHYSICAL_DEVICE_TESTED` · gagal.** Konsol menampilkan `fbcon active` dan `Waiting for root device PARTLABEL=userdata`. Host `4804000.ufshc` menunggu regulator L18 melalui jalur firmware `qcom,rpm-smd`. Driver RPM GLINK gagal memperoleh kanal IPC. Sekitar detik ke-17, RPM, SMMU, PHY, host UFS dan BIMC masih berstatus `unbound`. Pesan `display missing` merujuk pada perangkat `boot-display-bandwidth`. Host mencatat kesalahan USB `-71`. Mount ext4 dan awal OpenRC belum terlihat.

**`COMPILED` dan `UNIT_TESTED`.** Perubahan [diagnosis konsol](USERDEBUG.md#diagnosis-sebelum-openrc) setelah uji ini mencakup font framebuffer 16 × 32 dan pelaporan ulang tahap penyiapan UFS. Pemeriksaan lokal mencakup Kconfig efektif, kompilasi objek ARM64 dan uji penolakan konfigurasi SMMU. Keterbacaan di panel dan penyebab kegagalan pada DTB perangkat masih perlu dikonfirmasi.

### Panic root dan validasi SMMU

Pada 31 Desember 2026, [run 52929776750](https://github.com/bromanprjkt/orca/actions/runs/52929776750) untuk revisi `8df4f8f3976a` menghasilkan `boot.img` sebesar 21.549.056 byte dengan SHA-256 `ad3dda690aa5fc35c8cfae45fa8b297c8e31cbc1ec1c4824a77867389a912a35`. Fastboot mengonfirmasi penulisan `boot_a` dan reboot. Rootfs dari run `52903478235`, `userdata` dan slot `b` dipertahankan.

**`PHYSICAL_DEVICE_TESTED` · gagal.** Foto konsol mengonfirmasi font 16 × 32, registrasi FTS dan `gpio-keys`, serta penolakan `ORCA UFS DT | SMMU stream count (-19)`. Overlay penyimpanan belum diterapkan. RPM, SMMU, BIMC, PHY dan host UFS tetap `unbound`. Sekitar detik ke-36, pencarian `PARTLABEL=userdata` berakhir dengan `unknown-block(0,0)` dan `VFS: Unable to mount root fs`. OpenRC dan layanan debug USB belum berjalan. Foto tidak memuat nilai properti SMMU yang ditolak dan belum membuktikan fungsi tombol.

Pemeriksaan sumber Zepharo dan Xiaomi menemukan bahwa `qcom,num-smr-override` serta `qcom,num-context-banks-override` bersifat opsional. Driver Android mengambil jumlah dari register ID lalu menguranginya jika override tersedia. Pemeriksa ORCA sebelumnya mewajibkan nilai persis 50 dan 48 sehingga dapat menolak DT yang dapat ditangani driver.

Perbaikan menerima properti yang hilang atau satu sel positif. Nilai nol, properti kosong dan sel berlebih tetap ditolak. Driver membatasi akses dengan nilai terkecil dari jumlah perangkat keras, override bila tersedia dan batas port. Batas aplikasi tetap 50 grup serta 48 bank. Batas GPU tetap 4 grup serta 5 bank. Petunjuk handoff yang hilang diterima setelah endpoint SDE cocok. Petunjuk yang tersedia harus tetap menunjuk `0x420` dengan mask `0x2`. Pemilihan entri aktif dan reservasi bank layar tetap diperiksa sebelum penulisan register.

**`COMPILED` dan `UNIT_TESTED`.** Kconfig efektif dan sembilan objek AArch64 lulus pemeriksaan LLVM 23.1.7. Penerapan overlay UFS dan GPU serta pemeriksaan suplai USB dan layar lulus pada DTB referensi. Uji libfdt dengan ASan dan UBSan lulus untuk properti opsional, penolakan data rusak dan perlindungan handoff. Uji pembatas mencakup seluruh pasangan jumlah perangkat keras dan firmware dari 0 sampai 256. Seluruh 155 uji unit Python lulus. Diagnosis baru menampilkan nilai DT atau `absent` melalui `ORCA SMMU DT`, lalu driver melaporkan jumlah efektif. Keberhasilan probe UFS, pemasangan ext4 dan boot OpenRC pada revisi perbaikan masih memerlukan uji fisik.

### Uji perbaikan pembatas SMMU

[Run 52936494676](https://github.com/bromanprjkt/orca/actions/runs/52936494676) untuk revisi `dd3a3fd2a3f6` meluluskan rootfs, Qt ARM64, kernel dan perakitan boot. Log kompilasi kernel tidak memuat peringatan atau kesalahan. Ketiga digest arsip Actions, manifes, konfigurasi tertanam dan kontainer v4 lulus verifikasi lokal. SHA-256 `boot.img` sebesar 21.549.056 byte adalah `2982df00890007fe77f82d1b863a8c2616a23ad4f41da6ad346e3b57de379817`. Isi shell, program init dan kontrak rootfs cocok dengan ext4 run `52903478235` yang masih terpasang.

**`PHYSICAL_DEVICE_TESTED` · gagal.** Transfer pertama terputus saat `Sending`. Setelah koneksi Fastboot dipulihkan, pengiriman, penulisan `boot_a` dan reboot dikonfirmasi berhasil pada 31 Desember 2026 pukul 16.28.34 WIB. Userdata dan slot `b` dipertahankan. Foto berikutnya menunjukkan `unknown endpoint event 0` berulang pada DWC3 dan pesan `sync_state() pending` dari penyedia clock serta interconnect. Sekitar detik ke-42, pencarian `PARTLABEL=userdata` kembali berakhir dengan `unknown-block(0,0)` dan kernel panic. Baris status UFS dan SMMU sebelumnya tidak terlihat pada foto ini. Host mencatat kegagalan enumerasi USB `-71` dan tidak menerima laporan ORCA. Penyebab probe UFS pada revisi ini belum terisolasi.

Perubahan diagnosis berikutnya mempertahankan enam kesalahan awal dari driver UFS, SMMU, RPM, APCS dan interconnect. Salinan dibatasi 160 byte per pesan dan dipecah menjadi baris pendek pada konsol. Log lain dan salinan diagnosis sendiri dikecualikan. Worker mengulang status setiap enam detik selama kernel masih menyiapkan root, lalu berhenti setelah userspace dimulai. Pelaporan kejadian endpoint DWC3 yang tidak dikenal memakai pembatas laju standar kernel. Penanganan kejadian USB dan konfigurasi DMA tidak berubah. Perubahan ini membantu mengidentifikasi kegagalan penyimpanan dan belum membuktikan perbaikan boot.

### Build diagnosis UFS

Pada 31 Desember 2026, run `52942536991` untuk revisi `4905dedf871f` meluluskan keempat job Topaz. Validasi terpisah pada run `52942536912` juga lulus. Pemeriksaan lokal mencakup 155 uji unit Python, validator libfdt dengan ASan dan UBSan serta dua objek AArch64 untuk pencatat penyimpanan dan DWC3. Log build Image tidak memuat diagnostik peringatan, kesalahan atau simbol yang belum terselesaikan.

Ketiga digest arsip Actions, seluruh `SHA256SUMS`, konfigurasi tertanam, manifes dan kontainer boot v4 lulus verifikasi lokal. Image ARM64 berukuran 21.540.872 byte. Kontainer `boot.img` berukuran 21.553.152 byte dengan SHA-256 `c4eba6aaea2f3e0caa1113d9e5a54de952d54f7f484a8fd570bdc8d9dd387517`. Isi init, shell dan kontrak rootfs cocok dengan ext4 dari run `52903478235` yang terpasang. Pembaruan ini dapat diuji dengan mengganti `boot_a` saja.

**`PHYSICAL_DEVICE_TESTED` · gagal.** Percobaan pertama terhenti saat pemeriksaan variabel Fastboot sebelum perintah flash. Setelah koneksi dipulihkan, Fastboot mengonfirmasi penulisan `boot_a` pada 31 Desember 2026 pukul 17.08.17 WIB dan reboot pada 17.08.18 WIB. Userdata dan slot `b` dipertahankan. Foto berikutnya memperlihatkan RPM, APCS, BIMC, bandwidth layar dan PHY terikat. SMMU tetap `unbound`, dengan `Failed to register iommu`, `-EBUSY` dan kode probe `-16`. Host UFS menunggu SMMU. Kedua properti jumlah SMMU tercatat `absent`. Sekitar detik ke-41 kernel kembali panic karena perangkat root tidak ditemukan. USB gagal enumerasi dengan `-71` sehingga protokol ORCA belum dapat digunakan.

### Benturan konsumen SDE saat registrasi SMMU

Pada sumber Linux yang dikunci, `iommu_device_register()` memprobe konsumen pada bus platform. Node vendor `/soc/qcom,smmu_sde_unsec_cb` masih aktif dan meminta stream `0x420` dengan mask `0x2`. Pengaman handoff ORCA mengembalikan `-EBUSY` untuk permintaan terhadap entri layar yang dipertahankan. Error tersebut dapat membatalkan registrasi seluruh SMMU dan menahan UFS. Jalur ini menjelaskan kode error pada foto, tetapi foto belum menyebut nama konsumen yang memicunya.

Overlay kini menonaktifkan node konteks SDE vendor sebelum enumerasi platform. Register stream dan bank layar tetap dipertahankan, sedangkan referensi IOMMU UFS serta USB tidak berubah. Pengaman entri yang sudah dipakai layar tetap aktif. Kesalahan alokasi stream berikutnya mencatat ID, mask dan nama konsumen pada perangkat SMMU agar kegagalan registrasi dapat ditelusuri. Uji baru menerapkan overlay asli pada fixture dan memeriksa pemisahan kepemilikan layar serta pemeliharaan jalur DMA UFS dan USB. Perbaikan ini masih memerlukan build dan uji ulang fisik.

**`COMPILED` dan `UNIT_TESTED`.** Dua objek AArch64 untuk SMMU dan DTBO lulus kompilasi. Uji overlay dengan ASan dan UBSan lulus serta menolak DTBO sebelumnya yang masih mengaktifkan konteks SDE. Penggabungan overlay UFS dan GPU pada DTB referensi lulus dengan node SDE nonaktif. Seluruh 155 uji unit Python, actionlint dan pemeriksaan diff lulus. Pengujian lokal belum membuktikan penyelesaian registrasi SMMU pada ponsel.

[Run 52947000860](https://github.com/bromanprjkt/orca/actions/runs/52947000860), revisi `921009d703ba`, meluluskan keempat job Topaz pada 31 Desember 2026. Digest ketiga arsip Actions, checksum internal, manifes, sumber, konfigurasi tertanam dan kontainer v4 lulus pemeriksaan lokal. Log kernel tidak memuat peringatan atau kesalahan. Uji overlay produksi juga lulus di CI. Kontainer `boot.img` berukuran 21.553.152 byte dengan SHA-256 `ea7f3a95972df749e80506aeb15980b7d2a839e8764e23e71ead9109a73f912f`. Isi init, shell dan kontrak rootfs cocok dengan ext4 run `52903478235` yang masih terpasang, sehingga lingkup pembaruan tetap `boot_a`.

Percobaan transfer pertama berhenti saat `Sending` dengan USB `Protocol error`, sebelum tahap `Writing`. Setelah koneksi Fastboot dipulihkan, pengiriman, penulisan `boot_a` dan reboot dikonfirmasi pada 31 Desember 2026 pukul 17.41.02 WIB. Userdata dan slot `b` tetap dipertahankan.

### Boot UFS dan USB setelah pemisahan konteks layar

**`PHYSICAL_DEVICE_TESTED` · boot berhasil.** Pada run `52947000860`, antarmuka tampil setelah reboot. Percobaan awal membaca USB berakhir tanpa antarmuka yang tersedia. Setelah kabel disambungkan kembali saat ORCA berjalan, klien menerima `HELLO` dan kelima laporan protokol ORCA dua kali, pada uptime sekitar 154 dan 194 detik. Laporan kedua mencatat UDC `configured` dengan koneksi `high-speed`. Hasil ini mengonfirmasi komunikasi pada dua pembacaan tersebut. Stabilitas sambungan jangka panjang masih perlu diuji.

| Subsistem | Bukti perangkat | Batas hasil |
|---|---|---|
| SMMU aplikasi | Driver terikat dengan 50 grup, 48 bank dan satu translasi layar dipertahankan. | Keadaan GPU memakai SMMU terpisah. |
| Penyimpanan dan init | Host `ufshcd-qcom` pada `4804000`, PHY QMP UFS pada `4807000`, `/` bertipe ext4 dalam mode `rw` dan OpenRC `default`. | Persistensi berkas setelah reboot belum diuji. |
| Sentuhan | FTS ID `5452`, `/dev/input/event0`, 2.888 laporan pada snapshot kedua tanpa error I²C atau dekoder. | Koordinat tepi, multitouch dan latensi masih memerlukan pengujian khusus. |
| Tombol | Satu perangkat `gpio-keys` dan IRQ `volume_up` tercatat. | Validasi PON menolak `PON parent interrupts`, sehingga power dan volume bawah belum tersedia. |
| Grafis | Qt memakai linuxfb melalui DRM dumb buffer. Median interval frame sekitar 120 ms, P95 hingga 194,66 ms dan median render sekitar 49 ms. | Target 60 Hz gagal. Adaptor GPU menolak node yang sudah dimiliki atau hilang. `a630_sqe.fw` belum tersedia dan GPUCC menunggu suplai S5. |
| Radio dan waktu | Snapshot mencatat nol perangkat Wi-Fi, Bluetooth, WWAN dan remoteproc. RTC memulai waktu pada tahun 1970. | Radio belum tersedia dan waktu perangkat belum benar. |

SHA-256 laporan pertama adalah `a18af4502d94d99ace496669f535f0d09cef1588329b96cf5ddce741efab6817`, sedangkan laporan kedua `b367b8f5988d93403c43ec432baf7216f7429ce8d3638f46a29772d5fafd7bec`. Keduanya berisi diagnostik terpilih, dibuat dengan izin `0600` dan disimpan di keluaran lokal yang tidak dilacak Git. Identitas sesi berasal dari rootfs ext4 run `52903478235` yang dipertahankan. Provenansi kernel baru mengikuti manifes dan bukti penulisan `boot_a` run `52947000860`.

## Profil grafis dan layanan Topaz

### Perbaikan berdasarkan laporan USB UFS

Pada 31 Desember 2026, laporan fisik dari run `52947000860` menjadi dasar perbaikan binding GPU, IRQ PON, CPUFreq, waktu dan klien diagnostik. Validator PON kini menerima tepat tiga tuple IRQ yang teramati, sambil menolak setiap perubahan sel. Validator GPU menerima tata letak KGSL Khaje dan bekerja tanpa simbol ABL. Overlay mengganti suplai tingkat vendor, menyediakan endpoint interconnect grafis dan menonaktifkan konsumen konteks KGSL lama yang cocok. Jalur UFS dan tampilan ABL tidak diubah.

Konfigurasi CPUFreq dua klaster, `schedutil` dan VFAT lulus pemeriksaan Kconfig efektif. Delapan objek AArch64 untuk adaptor input, GPU, DTBO, interconnect, CPUFreq, governor serta FAT/VFAT lulus kompilasi lokal. Fixture libfdt produksi lulus untuk input, tombol, penyimpanan, USB dan GPU. Seluruh 164 uji unit Python lulus. Uji GPU, input dan overlay penyimpanan dengan ASan serta UBSan lulus. Penggabungan overlay UFS lalu GPU pada DTB referensi juga lulus dengan sanitizer.

Perakitan ext4 512 MiB dengan klien ARM64 yang sudah tersedia lulus pemeriksaan paket, dependensi, layanan, akun, izin, firmware SQE dan lisensinya, tautan shader perangkat serta `e2fsck -fn`. Percobaan awal memakai direktori klien lama yang tidak memiliki backend GBM dan ditolak pemeriksa. Percobaan berikutnya memakai runtime Adreno yang lengkap. Uji integrasi DTB awal melampaui batas 15 dan 180 detik saat mengulang banyak mutasi pada DTB besar. Seluruh mutasi tetap diperiksa pada fixture terisolasi. Penggabungan DTB referensi dijalankan terpisah dan lulus.

Waktu awal memakai `swclock`, timestamp shutdown tersimpan dan klien NTP tanpa autentikasi. Timestamp image baru adalah batas perkiraan 31 Desember 2026 UTC. Kebijakan tidak menulis ulang RTC PMIC. Radio yang belum terikat membuat sinkronisasi jaringan belum dapat dibuktikan. Klien host sekarang menjalankan laporan lengkap tanpa argumen dan mengulang sambungan awal untuk seluruh perintah diagnosis.

Pemeriksaan lokal awal mencakup kompilasi, uji unit dan integrasi sesuai lingkup di atas. Hasil CI dan perangkat setelah tahap ini dicatat pada [uji fisik pembaruan GPU, CPUFreq dan PON](#uji-fisik-pembaruan-gpu-cpufreq-dan-pon). GPU aktif, waktu tersinkronisasi dan 60 Hz belum dapat dinyatakan berhasil.

Pada 31 Desember 2026, pengujian lokal menggunakan Linux `7.3.11-orca` untuk ARM64, Qt `6.12.1` dan paket Alpine terkunci. Profil ini memisahkan image ext4 pada UFS dari kontainer boot.

| Lingkup | Verifikasi | Bukti dan batas |
|---|---|---|
| Validasi lokal | `UNIT_TESTED` | Seluruh 150 uji unit lulus. |
| Driver dan DT | `COMPILED` | Pemeriksaan LLVM mencakup 43 objek AArch64 untuk grafis, input, UFS, daya dan transport radio. Pemeriksaan simbol membatasi kedua driver daya pada transaksi baca I²C. Pengujian libfdt dan dekoder FTS lulus dengan ASan dan UBSan. |
| Klien Qt | `EMULATOR_TESTED` | 24 hasil Qt natif dan 13 hasil Qt ARM64 dengan QEMU user, platform offscreen dan backend perangkat lunak. Cakupan mencakup layar kunci, pilihan zona, telemetri daya, navigasi dan panel jaringan. |
| Layanan | `INTEGRATION_TESTED` | Lima hasil QtTest pada bus D-Bus privat dengan endpoint uji. Pemeriksaan meliputi profil Wi-Fi dan data, agen Bluetooth serta respons sidik jari. Layanan pada ponsel belum dijalankan. |
| Sistem berkas | `INTEGRATION_TESTED` | Perakitan grafis 512 MiB memeriksa 103 paket ARM64, dependensi dinamis, checksum, `e2fsck -fn`, izin dan runlevel. |
| Perangkat | `NOT_TESTED` | Eksekusi Adreno, kelancaran 60 Hz, radio, registrasi SIM, pengisian dan autentikasi biometrik belum dibuktikan pada profil ini. |

Uji awal menemukan penulisan zona waktu yang tertunda, peringatan baterai berulang setelah kabel dilepas dan identitas layanan yang kosong pada balasan Qt D-Bus. Perbaikan menyimpan zona sebelum sinkronisasi, mengaktifkan ulang peringatan di atas 25% dan mengambil identitas layanan dari pengelola bus sebelum akses sensor. Validasi awal juga mengharapkan satu clock FIFO dan mode `0644` untuk `zone.tab`. Pemeriksa sekarang memeriksa SE1 dan SE2 serta mode `0444` dari paket zona waktu.

## Uji fisik pembaruan GPU, CPUFreq dan PON

Pada 31 Desember 2026, run 52957689787 pada revisi c2ceb5684409 meluluskan rootfs, Qt ARM64, kernel dan perakitan boot. Validasi terpisah pada run 52957689770 lulus. Digest arsip, pasangan manifes, konfigurasi kernel, firmware SQE, dependensi Qt dan kontainer v4 lulus pemeriksaan lokal. Kontainer boot berukuran 21.684.224 byte dengan SHA-256 710625b97e92aa2c4894e40b5f4084755bef88c50cac257de69afc0637587198. Rootfs ext4 berukuran 536.870.912 byte dengan SHA-256 556702a4b6c57dc7dce47e14d3413712e4909bd7608b96085c72e1285823cad8.

Transfer awal gagal dengan USB Protocol error sebelum penulisan. Setelah Fastboot dimasuki kembali, transkrip terminal mengonfirmasi seluruh 44 bagian sparse rootfs berukuran maksimal 8 MiB, penulisan boot_a dan reboot berhasil. Perintah tersebut tidak menulis slot b. Tidak dilakukan pembacaan balik seluruh partisi setelah flash.

**PHYSICAL_DEVICE_TESTED · boot berhasil, GPU gagal aktif.** Antarmuka tampil. Klien menerima satu laporan lengkap langsung melalui protokol USB ORCA pada uptime sekitar 116 detik. Laporan berikutnya dari terminal mencatat UDC configured pada kecepatan high-speed. Sambungan sempat hilang dan memerlukan penyambungan ulang. SHA-256 laporan langsung adalah d7e09f4cc0e6d882a23f26af38b82fe8ae1507b7e239774de0230f3b2386ca3c. Berkas diagnosis dipertahankan dengan izin 0600 di keluaran lokal.

| Subsistem | Bukti pada perangkat | Batas hasil |
|---|---|---|
| UFS dan init | Root ext4 rw, host dan PHY UFS terikat, SMMU aplikasi aktif dan OpenRC default. | Persistensi setelah reboot berikutnya belum diperiksa. |
| CPUFreq | Dua kebijakan qcom-cpufreq-hw untuk CPU 0–3 dan 4–7 memakai schedutil. Kebijakan pertama berubah antara 300.000 dan 940.800 kHz dalam snapshot. | Suhu, konsumsi daya dan ketahanan beban belum diukur. |
| Sentuhan | FTS 5452 mengirim 2.512 laporan tanpa error I²C atau dekoder. | Latensi dan koordinat tepi belum diuji khusus. |
| Tombol | Driver power, resin dan gpio-keys terikat. Ketiga IRQ bertambah. Pengujian manual mengonfirmasi power berfungsi. | Volume belum memberi efek yang diharapkan pada antarmuka. Pengaturan audio belum terverifikasi. |
| Grafis | Qt memakai linuxfb dan DRM dumb buffer. Snapshot interval frame mencatat median 29,06–35,03 ms, P95 49,04–62,58 ms dan median render 12,24–14,10 ms. | Beban tidak dikendalikan sebagai benchmark. Target 60 Hz belum tercapai. |
| GPU | Validator menolak ZAP reservation. Shader a610_zap.mdt tidak tersedia melalui layanan firmware. | Overlay GPU belum diterapkan. GPUCC masih menunggu suplai tingkat vendor. |
| Waktu dan radio | Jam sistem memakai batas perkiraan 31 Desember 2026 dari swclock. Perangkat Wi-Fi, Bluetooth, WWAN dan remoteproc berjumlah nol. | Tidak ada bukti sinkronisasi NTP atau jaringan radio. |

Pemeriksaan referensi perangkat menemukan shader A610 dalam vendor/firmware. Layanan awal hanya mencari image pada partisi modem, sehingga cakupannya belum cukup. Perbaikan berikutnya membaca metadata super melalui liblp, membuat pemetaan dm-linear baca saja untuk vendor dan memasang EROFS atau ext4 tanpa pemulihan jurnal. Berkas firmware tetap berada pada perangkat dan tidak diekspor atau didistribusikan. Penyesuaian reservasi GPU mengikuti referensi memory-region yang sudah ada dan memeriksa reservasi no-map Linux. Kegagalan tetap mempertahankan sesi perangkat lunak.

## Integrasi penyedia UFS

Pada 31 Desember 2026, run `52826896880` pada revisi `b4c16b48a8ae` menghasilkan kontainer boot dan ext4 grafis. Digest tiga arsip, checksum dan pemeriksaan pasangan kernel, Qt dan rootfs lulus. Pemeriksaan sumber sesudah build menemukan bahwa binding vendor untuk interconnect, regulator dan SMMU belum terhubung ke driver Linux. Image ini tidak digunakan untuk uji fisik.

[Perubahan penyimpanan](TOPAZ.md#penyimpanan-ufs-dan-regulator) berikutnya lulus kompilasi lokal 54 objek AArch64. Penerapan overlay UFS lalu Adreno melalui libfdt berhasil pada salinan DTB referensi. Uji negatif mencakup perubahan regulator, clock, jalur interconnect, interupsi SMMU dan referensi XO. Pemeriksaan dengan ASan dan UBSan lulus. Pengujian ini belum membuktikan keberhasilan probe pada perangkat. Seluruh 152 uji unit lulus.

## Topaz userdebug pada UFS

Pada 30 Desember 2026, [profil userdebug](USERDEBUG.md) memakai sumber Linux, patch dan port perangkat dari revisi `a043f16076121aa2b01f9563ec28094a80a3af32`. Versi kernel tetap `7.3.11-orca`. Perubahan mencakup rootfs ext4 mandiri, konfigurasi kernel dengan UFS bawaan, adaptasi DTB serta [perbaikan tombol dan sentuhan](#perbaikan-tombol-dan-sentuhan-setelah-pengukuran).

| Lingkup lokal | Status | Bukti |
|---|---|---|
| Rootfs konsol dan Qt | `INTEGRATION_TESTED` | Dua image ext4 512 MiB lulus pemeriksaan superblok, `e2fsck -fn`, init, izin dan checksum. Input Alpine serta klien ARM64 Qt yang telah diuji berasal dari run 52754572086. Identitas klien dan log offscreen diperiksa ulang. |
| Konfigurasi dan objek | `COMPILED` | Kconfig efektif dan 22 objek AArch64 lulus pemeriksaan, termasuk UFS, QMP, GPT, ext4, SMMU, PMIC, input, USB dan GCC. Cakupan ini belum mencakup penautan Image lengkap. |
| Validasi DTB dan sentuhan | `UNIT_TESTED` | Uji libfdt dan dekoder FTS lulus dengan AddressSanitizer serta UndefinedBehaviorSanitizer. Salinan DTB referensi dengan ID board dari overlay diterima untuk PON, input dan UFS. Uji perubahan clock, suplai, SMMU atau jalur DMA menolak data yang tidak sesuai. |
| Boot ext4 di Topaz | `NOT_TESTED` | [Binding vendor](TOPAZ.md#penyimpanan-ufs-dan-regulator) masih memerlukan adaptasi. Belum ada bukti pengikatan UFS pada DTB aktif, pemasangan root, OpenRC maupun persistensi setelah reboot. |

Catatan pengujian fisik berikut berasal dari build dengan rootfs di RAM. Hasil tersebut menjadi acuan untuk perbandingan input, tampilan dan USB.

## Build USB, tombol dan port GPU Khaje 52754572086

Run 52754572086 pada 30 Desember 2026 merakit revisi dfe6b3ec4f294caa821885bd4530dd44afac846b. Keempat job Topaz selesai dengan hasil success. Rootfs meluluskan 149 uji unit, sedangkan Qt ARM64 offscreen meluluskan sembilan hasil pengujian tanpa kegagalan. Validator libfdt input, USB, tombol dan framebuffer juga lulus pada runner kernel.

Ketiga ZIP Qt, kernel dan boot cocok dengan ukuran serta SHA-256 metadata Actions. Verifikasi lokal memakai arsip sumber commit yang sama dan menerima manifes, sidik sumber, konfigurasi efektif, initramfs tunggal serta kontainer v4. Ukuran boot.img adalah 84.635.648 byte dengan SHA-256 99916c777b7b47cea82d238ff0b8dbf257a33acd56e52adb9dd6f2cfd6c4ad94. Memori kernel 85.917.696 byte berada 1.630.208 byte di bawah batas konservatif yang tetap 87.547.904 byte.

Percobaan flash pertama mengonfirmasi target Topaz, slot aktif `a`, bootloader terbuka dan partisi `boot_a` 128 MiB. Pengiriman gagal pada tahap `Sending` karena kesalahan protokol USB. Percobaan otomatis tersebut berhenti sebelum `Writing`, penghapusan userdata dan reboot. Pemasangan manual berikutnya mencapai Beranda. Log operasi Fastboot manual tidak tersedia.

Perubahan runtime pada build ini mencakup validasi binding USB dan tombol, tuning PHY serta diagnosis penolakan binding. Port GPU dan RPM sudah diuji pada lingkup kompilasi terpisah. Profil RAM tetap memakai renderer CPU. Eksekusi GPU, kelancaran 60 Hz dan fungsi periferal belum dapat dinyatakan berhasil dari build CI.

### Diagnostik USB fisik Topaz

Pada 30 Desember 2026 pukul 21.04.30 WIB, klien USBFS menyelesaikan `HELLO` pada `ORCA_DEBUG/1` dan menerima `STATUS`, `SNAPSHOT`, `KERNEL`, `FRAMES` serta `INPUT` dalam satu koneksi. Snapshot memuat kedua penanda batas, Linux `7.3.11-orca` dan OpenRC `default`. ID `topaz-9b6e5f167aeb-qt-arm64-349b9c61a077` sesuai dengan manifes initramfs run `52754572086`. Protokol tidak membaca ulang hash partisi boot.

| Subsistem | Observasi pada profil RAM |
|---|---|
| USB | Host mendeteksi CDC ACM `0525:a4a7` pada 480 Mbit/s. Driver `dwc3-qcom-legacy`, `dwc3` dan `qcom-snps-hs-femto-v2-phy` terikat. Pembacaan ulang mendapati UDC `configured`. |
| Tombol | Kernel mencatat `key binding rejected (PM6125 PON resources)`. Probe SPMI tertunda dan `gpio_keys` menunggu pinctrl Volume Atas. Shell menemukan nol perangkat evdev tombol. Log ini belum membedakan kegagalan pencarian node PON dari ketidakcocokan IRQ. |
| Sentuhan | FTS `5452` terdaftar di `/dev/input/event0` dengan IRQ 16. Penghitung pertama mencatat 9.744 IRQ, 9.150 laporan sah dan 594 kesalahan. Pada pukul 21.10.39 WIB, penghitung kumulatif mencapai 14.096 IRQ, 13.250 laporan sah dan 846 kesalahan (6,0%). Log memuat `invalid touch report`. Penghitung menggabungkan kegagalan baca I²C dan dekode. |
| Grafis | Delapan CPU online, tanpa kebijakan CPUFreq terlapor. Qt memakai linuxfb dan DRM dumb buffer pada simpledrm, 1080 × 2400, 32 bit per piksel. GPU, GPUCC dan SMMU GPU belum terikat. Node render DRM tidak terdeteksi. |

Jendela 240 sampel terakhir pada pembacaan pertama menunjukkan median interval Qt 102,44 ms, P95 120,84 ms dan median render 42,03 ms. Pada pukul 21.10.39 WIB, [perintah report](TESTING.md#log-usb-topaz) menerima lima bagian lengkap. Jendela terakhir saat itu mencatat median 11,29 ms, P95 150,81 ms dan median render 0,59 ms. Beban interaksi tidak dikontrol. Kedua pengamatan menunjukkan interval panjang dan belum memenuhi sasaran 16,67 ms per frame. Statistik Qt tidak mengukur scanout panel IPS.

Verifikasi `PHYSICAL_DEVICE_TESTED` mencakup pembacaan diagnostik. Koneksi USB belum stabil. Host mencatat `EPROTO` (`-71`) saat enumerasi dan transfer. Satu percobaan selama 45 detik gagal saat transfer. Dua percobaan berikutnya selama 180 dan 240 detik tidak menemukan antarmuka ORCA. Antara pukul 21.29.30 dan 21.31.59 WIB, host mendeteksi 20 koneksi CDC ACM, 20 pemutusan pada port yang sama dan 10 kesalahan `-71`. Percobaan selama 90 detik melaporkan penolakan akses USBFS sebelum antarmuka kembali hilang. Pesan target `remote wakeup not configured` belum cukup untuk menentukan penyebab koneksi terputus.

### Perbaikan tombol dan sentuhan setelah pengukuran

Konfigurasi build 52754572086 tidak mengaktifkan `POWER_RESET_QCOM_PON`. Profil yang diperbaiki memakai driver induk `qcom-pon` untuk mendaftarkan Power dan Volume Bawah. Validator memeriksa IRQ dan kode tombol pada binding gabungan maupun terpisah. Jika binding lama PON gagal validasi, jalur Volume Atas pada GPIO 5 tetap dapat disiapkan setelah pemeriksaan sumber daya bersama lulus. Binding native yang tidak cocok tetap ditolak.

Uji dekoder FTS dengan satu jari terangkat dan satu jari aktif gagal pada versi awal. Setelah perbaikan, jumlah kontak boleh mencakup rekaman pelepasan eksplisit. Slot ganda, koordinat di luar rentang dan jumlah yang tidak konsisten tetap ditolak. Penghitung `i2c`, `format`, `count`, `slot` dan `range` memisahkan jenis kesalahan pada laporan berikutnya. Data lama tidak cukup untuk mengelompokkan 846 kesalahan. Laporan `KERNEL` mempertahankan pesan awal binding dan membatasi pengulangan pesan wakeup USB.

Verifikasi `COMPILED` mencakup sembilan objek ARM64 untuk SPMI, PMIC, tombol, input dan FTS. Uji libfdt dan dekoder pada host lulus dengan pemeriksaan akses memori dan perilaku tak terdefinisi. Uji tambahan memakai salinan DTB referensi `79fd4ea58cfa540eb97d12274fae26af0fc85930123c8aa775d2bb77421d392a` dengan `qcom,board-id` dari overlay. Validator menerima jalur PON pada salinan itu. DTB aktif perangkat belum terverifikasi. Pengujian fisik revisi ini berstatus `NOT_TESTED`.

## Uji fisik build 52742104726

Run 30 Desember 2026 pada revisi 72c79ebe6b7d1ce4ca1407dd14120f67e376bc7c menyelesaikan empat job Topaz dan workflow validasi dengan hasil success. Ketiga ZIP Qt, kernel dan boot cocok dengan metadata Actions. Verifikasi lokal menggunakan arsip sumber revisi tersebut, mencakup manifes, checksum, konfigurasi efektif dan kontainer boot. SHA-256 boot.img adalah df2a8d5d9250b55c7cc5372107ad7a8581143777aee3fd72f4def1ea5c1bba68, dengan ukuran 84.635.648 byte.

Percobaan pengiriman pertama gagal karena error protokol USB. Setelah koneksi Fastboot dipulihkan, pengiriman dan penulisan boot_a, penghapusan userdata dan permintaan reboot berhasil pada pukul 19.01.08–19.01.11 WIB. Slot tidak diganti dan partisi lain tidak ditulis. Beranda serta sentuhan dasar terkonfirmasi melalui observasi perangkat. Kelancaran gerakan dan tombol masih **GAGAL**.

Foto diagnosis mengonfirmasi linuxfb dengan DRM dumb buffer, CPU online 0-7, framebuffer 1080 × 2400 dan simpledrm. Adaptasi binding USB serta tombol ditolak sebelum driver terkait dapat digunakan. UDC belum tersedia dan sesi menemukan nol perangkat evdev tombol. Driver SPMI membaca arbiter versi v5, tetapi belum mengikat jalur tombol. DRM dumb buffer sudah terpilih pada target. Pemilihan backend tersebut belum menyelesaikan kelambatan.

Klien debug menunggu 180 detik tanpa menemukan antarmuka ORCA. Pengambilan status, snapshot, log kernel, statistik frame dan input tidak berhasil. Log host menunjukkan kegagalan pembacaan descriptor USB -71. Dukungan CDC ACM host juga perlu sesuai dengan kernel yang sedang berjalan. Hasil ini belum membuktikan keberhasilan driver PHY, DWC3 atau protokol pada perangkat.

## Port GPU Khaje dan diagnosis binding lanjutan

Katalog DRM MSM menambahkan chip ID Adreno 610v2 0x06010001 dan speedbin Khaje 0, 235 serta 216. Entri Bengal dipertahankan. Pengujian objek memeriksa katalog bersama driver DRM MSM. Port RPM menambahkan domain CX dan MX berdasarkan resource PM6125 rwcx/0 dan rwmx/0. Sumber dan hash disimpan dalam manifes kernel.

Device tree kompilasi mendeskripsikan GPU, GMU wrapper, GPUCC, SMMU, speedbin baca saja dan satu OPP 320 MHz dengan vote LOW_SVS. Seluruh jalur tetap nonaktif pada DTB uji. DTB ini tidak menggantikan DTB firmware pada sesi RAM. Integrasi runtime masih memerlukan handoff RPM, vote MX untuk PLL, interconnect, validasi SMMU dan firmware ZAP yang cocok dengan perangkat. SQE dan ZAP belum dibundel. Profil RAM masih memakai renderer CPU.

Sebanyak lima objek GPU dan daya lulus kompilasi ARM64, mencakup katalog A6xx, GMU, GPU, RPM power domain dan SMMU Qualcomm. DTB Topaz dan Tapas terkompilasi tanpa diagnostik dtc. Hasil ini berstatus COMPILED. Belum ada eksekusi pekerjaan GPU atau pengukuran 60 Hz pada target.

Perubahan diagnosis menerima pewarisan interrupt-parent, referensi USB2 tunggal, urutan clock yang setara dan nama node yang berbeda dengan resource tetap sama. Jalur tombol menerima rute GIC langsung, SID PMIC satu sel dan urutan IRQ PON yang terbalik. Fixture positif dan negatif memeriksa setiap variasi, duplikasi serta penolakan resource yang berubah. Penolakan binding kini mencatat tahap pemeriksaan serta resource terpilih yang tidak memuat identitas unit. Driver PHY mempertahankan tuning board yang dibatasi ke empat register override byte dan memperbaiki urutan argumen mask REFCLK. Supply rail tetap pada pengaturan firmware. Pada [uji fisik](#diagnostik-usb-fisik-topaz), PHY berhasil terikat dan validasi tombol berhenti pada pemeriksaan resource PON.

Transport host USBFS memakai protokol ORCA yang sama tanpa memerlukan modul CDC ACM. Klien memeriksa descriptor, konfigurasi aktif, alternate setting, pasangan endpoint dan `HELLO` sebelum mengambil diagnostik. Klien tidak mereset perangkat atau melepas driver host. [Pengujian fisik](#diagnostik-usb-fisik-topaz) mencatat keberhasilan pembacaan dan kegagalan koneksi berulang.

Validasi lokal meluluskan 149 uji unit, termasuk 22 uji USBFS dan dekoder tuning PHY. Uji libfdt input, USB dan tombol lulus AddressSanitizer serta UndefinedBehaviorSanitizer. Tiga objek adaptor input, adaptor USB dan PHY juga terkompilasi ARM64. Kompilasi lokal memakai Clang 23.1.7 dan LLD 22.1.8. Toolchain CI tetap terkunci pada 18.1.3. Hasil perakitan Image dan uji perangkat tercatat pada [run 52754572086](#build-usb-tombol-dan-port-gpu-khaje-52754572086).

## Perbaikan presentasi dan protokol USB ORCA, 30 Desember 2026

Pengamatan build `52729709615` mengonfirmasi Beranda dan sentuhan tetap berfungsi. Gerakan layar masih tersendat menyerupai pembaruan baris yang lambat, sedangkan tombol power dan volume belum merespons. Bukti berasal dari observasi layar. Log target dan interval scanout belum tersedia. Enumerasi CDC ACM pada build tersebut gagal di host.

Pemeriksaan sumber menemukan deferred I/O fbdev shmem sebesar `HZ / 20`. Revisi berikutnya memilih DRM dumb buffer pada linuxfb untuk melewati batching tersebut, mempertahankan framebuffer ABL dan menyediakan pemulihan fbdev bila startup DRM gagal. Penemuan evdev tombol diulang sampai 15 detik. Protokol debug `ORCA_DEBUG/1` dan klien host mandiri ditambahkan tanpa ketergantungan Android atau ADB. Konsol `ttyGS0` dinonaktifkan agar framing tidak tercampur keluaran kernel. Supply PHY yang tidak digunakan profil `REGULATOR=n` dilepas dari binding.

Validasi lokal meluluskan 121 uji unit dan 22 hasil Qt native offscreen pada skala 3. Angka native tidak mengukur Topaz atau scanout. Build CI dan pengujian fisik revisi ini masih diperlukan. Akselerasi GPU, fungsi tombol serta 60 Hz stabil belum terverifikasi.

## Build Topaz dan pemeriksaan artefak, 30 Desember 2026

[Run 52729709615](https://github.com/bromanprjkt/orca/actions/runs/52729709615), revisi `978d6cfd903f7877740899f4122f41ecd3cb1b29`, menyelesaikan keempat job Topaz pada percobaan pertama dengan hasil `success`. Workflow validasi `52729709656` juga lulus. Ketiga ZIP Qt, kernel dan boot cocok dengan ukuran serta SHA-256 metadata Actions. Pemeriksa lokal menerima manifes, sidik sumber, checksum, konfigurasi, satu salinan initramfs tertanam dan kontainer boot dari revisi, run serta percobaan yang sama.

| Pemeriksaan | Hasil |
|---|---|
| Uji unit pada CI | 109 lulus |
| Qt ARM64 offscreen | Tujuh skenario, sembilan hasil lulus termasuk inisialisasi dan pembersihan |
| Klien shell | `qt-arm64-abe5aafc9932`, renderer software |
| `boot.img` | 84.639.744 byte, header v4 tanpa tanda tangan, DTB eksternal |
| SHA-256 `boot.img` | `92802a53ce0f443c413b241be9ef29f7e3985f2fec85a58e5b01f3c20f5e4c4a` |
| Memori kernel | 85.917.696 byte, tersisa 1.630.208 byte terhadap batas konservatif 87.547.904 byte |
| Lingkup perubahan | Pengukuran frame dan CPU, pemilihan inti, tombol PMIC, penguncian layar dan PHY USB |

Pemeriksaan Fastboot mengonfirmasi `product=topaz`, `unlocked=yes`, slot aktif `a` dan partisi `boot_a` 128 MiB. Pengiriman pertama gagal pada tahap `Sending` dengan `reap_urb(1)` dan `Protocol error`. Tahap penulisan partisi, penghapusan userdata serta reboot tidak dijalankan. Fastboot kemudian tidak terdeteksi pada host. Log kegagalan dipertahankan terpisah dari artefak terverifikasi.

Percobaan kedua pada 30 Desember 2026 pukul 17:51:38–17:51:41 WIB memakai image yang sama setelah checksum diperiksa ulang. Pengiriman memerlukan 1,735 detik dan penulisan `boot_a` memerlukan 0,274 detik. Tahap `Sending`, `Writing`, penghapusan `userdata` dan permintaan reboot memperoleh hasil `OKAY`. Tidak ada perintah pergantian slot atau penulisan partisi lain. Log kedua percobaan disimpan terpisah. Observasi berikutnya mengonfirmasi Beranda serta sentuhan. Kelancaran gerakan dan fungsi tombol gagal dalam pengamatan tersebut.

Pemantauan host selama 180 detik setelah percobaan kedua tidak menemukan port CDC ACM ORCA `0525:a4a7`. Tidak ada log target yang berhasil dibaca. Observasi layar mengonfirmasi sesi Qt, tetapi lokasi kegagalan enumerasi belum diketahui.

Profil RAM tetap memakai linuxfb dengan rasterisasi CPU. GPUCC Khaje dikompilasi terpisah dan belum diaktifkan dalam sesi. Boot fisik dan sentuhan dasar teramati. Fungsi tombol, enumerasi USB dan kelancaran panel IPS masih memerlukan perbaikan serta pengujian ulang.

## Verifikasi dan uji input Topaz, 30 Desember 2026

[Run 52565120486](https://github.com/bromanprjkt/orca/actions/runs/52565120486), revisi `6477a563a52c015b375fff4eddf03fc49ab8ae1e`, menyelesaikan tahap rootfs, initramfs, kernel dan boot dengan hasil `success` pada percobaan pertama. Keempat ZIP hasil transfer cocok dengan ukuran dan SHA-256 metadata Actions. Salinan rootfs dalam artefak Qt identik dengan artefak rootfs terpisah. Pemeriksa lokal menerima manifes, checksum, sidik sumber, revisi, run dan nomor percobaan yang sama.

| Pemeriksaan | Hasil |
|---|---|
| `boot.img` | 85.430.272 byte, header v4 tanpa tanda tangan, DTB eksternal |
| SHA-256 `boot.img` | `681c3c210d0f57bf094dc132508f59e743a1ea4f6d9a5e6e9e6e774cb77caeae` |
| `Image` | 85.420.040 byte, SHA-256 `b4ce766bc518acff2a58a95e0f699834192c45baa838b2f367e33d656f590997` |
| Memori kernel dari header ARM64 | 86.835.200 byte, tersisa 712.704 byte di bawah batas konservatif 87.547.904 byte |
| Parser AOSP `808ecd09666f` | Image hasil ekstraksi identik dengan artefak kernel |
| Decoder XZ Linux native | Ukuran dan SHA-256 CPIO identik dengan manifes initramfs |
| Qt ARM64 offscreen | Empat skenario, enam hasil lulus termasuk inisialisasi dan pembersihan, tanpa kegagalan |
| Profil input | `QCOM_TOPAZ_INPUT`, OF dynamic dan FTS aktif, suspend, perangkat blok dan USB nonaktif |

Pengiriman pertama pukul 00:05 WIB gagal pada tahap `Sending` akibat putusnya USB. Tidak ada tahap `Writing` atau perintah reboot pada percobaan tersebut. Setelah koneksi Fastboot kembali, pemeriksaan mengonfirmasi `product=topaz`, `unlocked=yes`, slot aktif `a` dan partisi `boot_a` 128 MiB. Pengiriman, penulisan `boot_a` dan permintaan reboot selesai dengan hasil `OKAY` pada pukul 00:07:34–00:07:37 WIB. Tidak ada perintah pergantian slot, penghapusan userdata atau penulisan partisi lain.

Observasi layar setelah reboot mengonfirmasi Beranda ORCA. Diagnosis menampilkan `Touchscreen belum tersedia`, `TLMM khaje-pinctrl` dan `I2C SE2 belum ditemukan`. Boot dan layar berstatus `PHYSICAL_DEVICE_TESTED`, sedangkan uji sentuhan gagal. Foto, dmesg dan data evdev belum diarsipkan. Profil RAM menonaktifkan USB sehingga ADB tidak tersedia saat ORCA berjalan. Catatan transfer, verifikasi dan operasi perangkat disimpan di `out/ci-52565120486-1/` di luar pelacakan Git.

Audit konfigurasi artefak menemukan `PM=n`. Driver GCC mendaftarkan domain UFS sebelum clock QUP. Pada konfigurasi ini, `gdsc_init()` memanggil stub `pm_genpd_init()` yang mengembalikan `-ENOSYS`, sehingga pendaftaran clock tidak tercapai. GENI juga memerlukan callback runtime PM untuk menyalakan clock dan IRQ. Temuan ini berasal dari konfigurasi efektif dan alur sumber Linux 7.3.11. Kode kesalahan fisik belum terekam.

Perbaikan berikutnya mengaktifkan runtime PM dan mempertahankan `SUSPEND=n`. Deskriptor GCC untuk sesi RAM hanya mendaftarkan parent PLL serta clock wrapper dan SE2, tanpa domain, reset atau clock UFS. Profil port umum tetap menyimpan dukungan kompilasi UFS. Diagnosis Beranda ditambah status GCC dan wrapper QUP. Implementasi input tetap `IN_PROGRESS` sampai pengujian image berikutnya selesai.

Validasi lokal perbaikan ini meluluskan 99 uji unit dan enam hasil Qt native offscreen, termasuk diagnosis lima baris. LLVM 23.1.7 mengompilasi tujuh objek ARM64 untuk GCC, common clock, GDSC, wrapper GENI, I²C, runtime PM dan adaptor input dengan konfigurasi baru. Pemeriksa konfigurasi menolak konfigurasi image lama karena `PM=n`. Patch diterapkan ulang tanpa fuzz dan checksum Kconfig diperbarui. Pemeriksaan shell, actionlint, tautan dokumen dan diff lulus. Checkpatch mencatat nol kesalahan dan peringatan, dengan tiga catatan informasional pada macro yang hanya dipanggil menggunakan konstanta. Build Image lengkap dan uji fisik perbaikan runtime PM belum selesai pada tahap ini.

### Runtime PM dan probe GPIO FTS

Run `52574261880`, revisi `d9aac6bf7648764427f054a0e171823c6a13eafa`, menyelesaikan keempat job Topaz dengan hasil `success`. Paket Qt lulus uji ARM64 offscreen. Verifikasi lokal menerima checksum ZIP dan seluruh artefak, manifes, arsip tertanam, decoder XZ Linux native dan parser AOSP. Kontainer v4 berukuran 85.692.416 byte dengan SHA-256 `79be1da2629da4920211162bb2ddae2fbd34d3f42de0e2062835d699ba5ec013`. Memori kernel 87.097.344 byte menyisakan 450.560 byte terhadap batas konservatif yang tetap 87.547.904 byte.

Pengiriman otomatis gagal pada tahap `Sending` akibat error USB. Percobaan manual berikutnya mencapai Beranda setelah Fastboot dimasuki ulang. Log sukses operasi manual dan penghapusan userdata belum diarsipkan. Diagnosis layar mengonfirmasi `TLMM khaje-pinctrl`, `GCC gcc-khaje`, `QUP geni_se_qup` dan `I2C SE2 geni_i2c`. Transkripsi pesan kernel menunjukkan kegagalan berikut.

```text
[0.569385] topaz-fts 1-0038: error -ENOENT: IRQ GPIO unavailable
[0.569442] topaz-fts 1-0038: probe with driver topaz-fts failed with error -2
```

Status uji sentuhan tetap **GAGAL** dengan verifikasi `PHYSICAL_DEVICE_TESTED`. Pengujian ini membuktikan kemajuan probe sampai client FTS, tetapi belum membaca identitas controller atau laporan input.

Audit sumber Linux yang dikunci menemukan pemindaian GPIO bersama pada `postcore_initcall`. DT referensi memuat node FTS dan Goodix aktif pada GPIO 80, 86 dan 36. Adaptor sebelumnya mengubah nama consumer pada `postcore_initcall_sync`, setelah hasil pemindaian disimpan. Jalur proxy GPIO mengembalikan `-ENOENT` bila nama consumer baru tidak tercatat. Perbaikan memindahkan adaptasi ke `core_initcall_sync`, menghapus alias GPIO lama dan menonaktifkan alternatif Goodix setelah validasi wiring.

Implementasi berikutnya juga menambahkan CDC ACM untuk konsol kernel dan snapshot log, tanpa shell USB. Pengujian lokal meluluskan 106 uji unit. Validator libfdt mencakup GPIO alternatif dan resource USB, lalu menerima DT referensi setelah simulasi pemilihan board ABL. Sebelas objek ARM64 terkompilasi, meliputi GCC, adaptor input dan USB, core DWC3, gadget, ep0, debugfs, wrapper Qualcomm, u_serial, ACM dan serial gadget. Fungsi fisik perbaikan GPIO serta USB berstatus `NOT_TESTED`. Build Image lengkap berikutnya masih diperlukan.

### Build GPIO dan konsol USB

Run `52667701699`, revisi `25408546671198e43c64c6d7252c3a292be6b8a2`, menyelesaikan keempat job Topaz dengan hasil `success`. Workflow validasi `52667701712` juga lulus. Sebanyak 106 uji unit dan enam hasil Qt ARM64 offscreen lulus. Empat ZIP artefak cocok dengan ukuran, SHA-256 dan revisi dari metadata Actions. Pemeriksaan lokal menerima seluruh checksum, sidik sumber, asal rootfs, arsip initramfs tunggal, konfigurasi efektif dan kontainer boot.

| Pemeriksaan | Hasil |
|---|---|
| `boot.img` | 84.598.784 byte, header v4 tanpa tanda tangan, DTB eksternal |
| SHA-256 `boot.img` | `44d6674c01b93087b83968e2a899c866ba9f894ab0abf263c0ad4042f9ac3cb4` |
| `Image` | 84.586.504 byte, SHA-256 `dedfcbd441c862cb4e9ac015605223e92d10368618558dc23ea663e3f8c758fa` |
| Memori kernel | 85.983.232 byte, tersisa 1.564.672 byte terhadap batas konservatif 87.547.904 byte |
| Parser AOSP | Image hasil ekstraksi identik dengan artefak kernel |
| Decoder XZ Linux native | CPIO 313.964.312 byte, ukuran dan SHA-256 cocok dengan manifes |
| Konfigurasi USB | DWC3 peripheral, CDC ACM dan konsol serial aktif, USB host nonaktif |
| Batas profil | Perangkat blok dan suspend nonaktif, hanya pinctrl Khaje aktif |

Fastboot mengonfirmasi `product=topaz`, `unlocked=yes`, slot aktif `a` dan partisi `boot_a` 128 MiB. Pada 30 Desember 2026 pukul 10:26:20–10:26:22 WIB, pengiriman dan penulisan `boot_a`, penghapusan `userdata` serta permintaan reboot memperoleh hasil `OKAY`. Tidak ada perintah pergantian slot atau penulisan partisi lain. Observasi perangkat setelah reboot mengonfirmasi antarmuka interaktif dan sentuhan dasar berfungsi. Respons antarmuka masih lambat. Boot, layar dan sentuhan dasar berstatus `PHYSICAL_DEVICE_TESTED`. Multitouch dan interval frame fisik belum diukur. Bukti transfer, verifikasi serta operasi perangkat tersimpan di `out/ci-52667701699-1/` di luar pelacakan Git.

Pemantauan host selama 300 detik setelah operasi perangkat tidak menemukan antarmuka CDC ACM `0525:a4a7`. Tidak ada log USB yang berhasil diambil. Hasil enumerasi adalah **GAGAL**. Bukti sentuhan berasal dari observasi perangkat, tanpa dmesg, penghitung IRQ atau rekaman evdev.

### Pengurangan beban rendering Topaz

Audit profil sesi RAM menemukan pembatasan boot `maxcpus=1` meskipun DT referensi mendeskripsikan delapan CPU dengan PSCI. Profil berikutnya menetapkan `NR_CPUS=8` dan `maxcpus=8`. Jumlah CPU online dibaca dari sysfs pada log boot dan Tentang ponsel. Perubahan tidak mengaktifkan cpufreq, overclock atau pengaturan tegangan. Keberhasilan CPU sekunder memerlukan pemeriksaan pada image fisik berikutnya.

Ukuran sumber wallpaper kini memakai koordinat logis. Qt 6.12.1 mengalikan ukuran tersebut dengan device pixel ratio pada `QQuickImageBase::loadPixmap()`. Perkalian kedua di QML memperbesar alokasi raster pada layar ber-DPI tinggi. Uji regresi memeriksa ukuran logis wallpaper. Pemaksaan interpreter QML dihapus agar Qt dapat memilih eksekusi JavaScript bawaan. Backend tetap software dan render loop `basic`.

Eksperimen render loop `threaded` berhenti pada penutupan jendela dalam uji gestur native setelah batas 300 detik. Stack trace menunjukkan thread utama menunggu thread renderer pada destructor `QQuickWindow`. Konfigurasi tersebut dikeluarkan dari sesi serta pengujian ARM64. Log kegagalan dipertahankan di `out/topaz-smoothness/native-tests-fixture.log`.

Uji native offscreen dengan software renderer dan skala 3 meluluskan delapan hasil, mencakup gestur, panel sistem, informasi perangkat, statistik frame dan sepuluh siklus navigasi. Sampel navigasi mencatat RSS 113 MiB sebelum dan sesudah siklus, median interval 20,328 ms dan P95 45,758 ms. Angka ini berasal dari proses uji native dan tidak mengukur Topaz, scanout panel atau akselerasi GPU.

Tentang ponsel menampilkan API rendering serta median, P95 dan jumlah interval di atas 16,67 ms. Pengumpulan dibatasi pada 240 interval terakhir selama transisi navigasi dan pembaruan statistik dilakukan setelah gerakan selesai. Hasil tersebut membantu uji perangkat berikutnya. Stabilitas 60 Hz dan akselerasi GPU tetap `NOT_TESTED`.

Pemeriksaan konfigurasi efektif Kbuild menerima `SMP=y`, `NR_CPUS=8`, PSCI dan runtime PM, dengan perangkat blok serta suspend tetap nonaktif. Sebanyak 106 uji unit, delapan hasil Qt native skala 3, kompilasi aplikasi utama, qmllint pada QML yang diubah, actionlint, pemeriksaan sintaks shell dan diff lulus. Pengujian frame native berstatus `INTEGRATION_TESTED`. Kompilasi Image ARM64 dan pengujian kelancaran fisik revisi ini masih diperlukan.

## Beranda fisik Topaz, 29 Desember 2026

Uji manual pukul 22:54 WIB mencapai Beranda ORCA tanpa pesan kesalahan yang terlihat. Status layar dan boot sesi Qt adalah `PHYSICAL_DEVICE_TESTED` dengan bukti observasi layar. Foto, log kernel dan hasil evdev belum diarsipkan. Touchscreen tidak merespons. Fungsi periferal lain belum terverifikasi.

Image berasal dari run `52551457727`, revisi `b3cc28399644ec2ffaa7e38f81aa961b4c92ef38`. SHA-256 kontainer adalah `6a43ee96bb51494e7f7d4c3e5b4c0fa074f67feb01aa1c447a6114d9c0162f3c`. Percobaan menulis `boot_b` pukul 22:49 menghasilkan bootloop. Bootloader kemudian memilih `a` dan menandai `b` gagal. `userdata` dihapus pukul 22:53 dan kontainer yang sama ditulis ke `boot_a` pukul 22:54 tanpa perintah pergantian slot. `metadata`, `vendor_boot`, `system` dan `super` tidak ditulis. Kedua partisi boot kini memuat ORCA dan tidak tersedia cadangan boot Android.

Keberhasilan berikutnya terjadi setelah dua perubahan, yaitu penghapusan userdata dan pemakaian rantai boot slot aktif `a`. Pengujian tersebut belum mengisolasi penyebab bootloop sebelumnya. Profil ORCA tetap memakai initramfs di RAM dan menonaktifkan perangkat blok serta USB. Ketiadaan ADB saat ORCA berjalan sesuai dengan konfigurasi itu.

Audit sumber menemukan binding SE2 bawaan `qcom,i2c-geni` dengan clock `se-clk`, ketergantungan wakeup TLMM pada MPM, serta `focaltech,fts` dengan GPIO AVDD 36 dan reset 86. Driver FTS sebelumnya hanya menerima `xiaomi,topaz-fts` dan tidak mengaktifkan daya atau reset. Perbedaan ini menjelaskan jalur implementasi yang belum tersambung. Tanpa dmesg fisik, titik kegagalan probe yang terjadi pada unit belum dapat ditentukan.

Perbaikan input berikutnya berstatus `IN_PROGRESS` dengan verifikasi objek `COMPILED`. LLVM 23.1.7 lokal mengompilasi adaptor OF, FTS, GENI I²C, GCC Khaje dan OF dynamic menjadi ELF AArch64. Kconfig efektif mempertahankan profil RAM, menambahkan OF dynamic dan menonaktifkan suspend. Uji native validator libfdt lulus, termasuk AddressSanitizer dan UndefinedBehaviorSanitizer. Sebanyak 95 uji unit, actionlint, pemeriksaan shell, checkpatch dan qmllint Qt 6 lulus. Kamera dikecualikan dari lint lokal karena SDK Multimedia opsional belum tersedia. Empat skenario Qt native offscreen mencatat enam hasil lulus termasuk inisialisasi dan pembersihan, mencakup diagnosis input yang tampil tanpa sentuhan. Build kernel lengkap dan fungsi fisik perbaikan ini belum diuji pada tahap pencatatan.

## Evaluasi respons dan port GPU, 30 Desember 2026

Pengamatan manual sesudah build `52703330822`, revisi `69861ce20aa8dccce50bbe7ba3e5e1906410ff5a`, mengonfirmasi boot dan sentuhan. Gerakan antarmuka tetap tersendat dan dilaporkan memburuk. Penerimaan kelancaran adalah **GAGAL**. Tidak ada rekaman frame fisik atau log target untuk mengisolasi penyebab. Panel unit merupakan IPS pengganti. Data mode panel dari inventaris Android tidak memverifikasi scanout ORCA.

Audit image menunjukkan rasterisasi Qt pada CPU melalui linuxfb, tanpa DRM MSM dan CPUFreq pada profil RAM. Perbaikan lokal berikutnya memilih inti berdasarkan kapasitas scheduler yang tersedia, menghindari teks konsol pada framebuffer aktif, serta menambahkan durasi render Qt dan waktu CPU proses. Pengumpulan frame mencakup scroll, gestur dan transisi, dengan batas 240 sampel per jenis. Pengaturan frekuensi, tegangan dan mode panel tetap dipertahankan. Hasil fisik perubahan ini masih `NOT_TESTED`.

Port GPUCC Khaje menyesuaikan register Zonda/Lucid, RCG, gate, reset serta domain lokal CX/GX ke API upstream. GCC menambahkan tujuh gate GPU pada deskriptor umum. Objek GPUCC dan GCC berhasil dikompilasi menjadi ELF AArch64 dengan Clang 23.1.7. Header dan tabel driver memakai referensi berlisensi yang dicatat dalam manifes. Semua patch board berhasil diterapkan pada berkas asli Linux terkunci tanpa fuzz dan hash keluaran cocok. Pemeriksaan ini belum mencakup link Image atau eksekusi GPU.

Integrasi GPU masih memerlukan OPP, vote rail CX/MX, interconnect, SMMU, speedbin Khaje, firmware SQE/ZAP dan runtime EGL/GLES. Profil RAM belum mengaktifkan GPUCC atau DRM MSM. Port SM6115 memakai tipe PLL berbeda. Pengujian GPUCC tidak mengubah keputusan compositor produksi. Tidak ada klaim akselerasi GPU atau 60 Hz dari uji objek maupun offscreen.

Jalur tombol menambahkan adaptasi SPMI/PON/GPIO PM6125 dan penanganan evdev untuk power serta volume. Penguncian tanpa PIN dan dengan PIN diuji di Qt. Tombol power menampilkan bidang hitam dan mempertahankan penguncian saat layar dibuka kembali. Backlight IPS dan suspend belum ditangani. Audio belum tersedia pada profil RAM sehingga perubahan volume fisik belum terverifikasi.

Jalur USB sebelumnya memakai PHY yang ditinggalkan firmware. Revisi lokal menghubungkan PHY Femto v2 upstream beserta clock AHB2PHY dan reset USB2, dengan rail firmware tetap dipertahankan. Snapshot mencatat CPU, framebuffer, ikatan DRM, penghitung input dan diagnostik Qt. CDC ACM belum berhasil diambil dari sesi fisik yang dilaporkan. ADB belum tersedia. Tidak ada operasi flash atau pergantian slot pada pekerjaan lokal ini.

Sebanyak 109 uji unit lulus. Percobaan Qt offscreen tanpa basis data paket menghasilkan 20 hasil lulus dan dua kegagalan pada skenario paket. Log kegagalan dipertahankan untuk meninjau konfigurasi pengujian. Pengulangan dengan fixture basis data 22 paket meluluskan 22 hasil Qt native offscreen pada software renderer skala 3. Objek main.cpp juga berhasil dikompilasi ke ARM64 dengan SDK Alpine terkunci. Validator libfdt input, USB dan tombol lulus AddressSanitizer serta UndefinedBehaviorSanitizer. Pemeriksaan QML dan checkpatch pada sumber port terpilih tidak menghasilkan diagnostik. Link lokal klien ARM64 lengkap kemudian lulus dengan Clang 23.1.7 dan LLD 22.1.8 dari paket cache terverifikasi. ELF memakai interpreter musl ARM64 tanpa RPATH. Pemeriksaan ini terpisah dari toolchain CI yang dikunci. Build Image revisi ini belum dijalankan. Uji startup klien ARM64 melalui QEMU user menerima penanda pemuatan shell dan renderer software. Nilai refresh 60 Hz berasal dari platform offscreen dan tidak mengukur panel. Percobaan awal tanpa prefix sysroot emulator gagal memuat backend libproxy target. Pengulangan dengan prefix runtime Alpine lulus dan log kegagalan dipertahankan. Bukti kompilasi dan log pengujian berada di direktori kerja sementara di luar pelacakan Git.

## Pengujian lokal 29 Desember 2026

Pada pemeriksaan awal, Kbuild menghasilkan 62 objek ARM64 untuk Topaz (`local-objects-topaz-c9ff80fa2c49-4212afa14223`) dan 59 untuk Tapas (`local-objects-tapas-c9ff80fa2c49-f70984b14bfe`). Kedua DTB uji lulus tanpa diagnostik dtc. [Topaz](TOPAZ.md#sidik-jari) menambahkan probe interupsi sidik jari yang tetap nonaktif. Yama, Binder dan binderfs terkompilasi pada kedua varian. Pemeriksaan `SHA256SUMS` lulus. Link Image, boot fisik, kamera, modem, sensor sidik jari dan GPU pada ponsel berstatus `NOT_TESTED`.

Setelah penambahan FTS, [pemeriksa objek](../scripts/validation/kernel_objects.py) menerima 63 objek Topaz (`local-objects-topaz-bdc143e323de-0329ee19e669`). DTB Topaz dan Tapas lulus pemeriksaan hash. Konfigurasi RAM menghasilkan objek AArch64 `topaz-fts`, `i2c-qcom-geni` dan `simpledrm`. Pengujian dekoder memakai data sintetis. Fungsi fisik sentuhan dan tampilan berstatus `NOT_TESTED`.

Pada revisi sebelumnya, 48 uji unit lulus. Klien `qt-arm64-4cedde106598` lulus 13 skenario Qt melalui QEMU user dan Weston 16.0.93 pada host, termasuk penguncian PIN, operasi berkas dan gestur. Qt Test mencatat 15 hasil lulus termasuk inisialisasi dan pembersihan. Status klien `EMULATOR_TESTED`. Dengan renderer Pixman, seluruh 50 interval bingkai yang diukur melebihi 16,67 ms. Kinerja 60 Hz pada perangkat fisik belum diukur.

Setelah integrasi profil grafis Topaz, 76 uji unit lulus. Klien `qt-arm64-9ffa4471df18` mencatat 6 hasil lulus pada platform offscreen dan 15 pada Wayland, termasuk inisialisasi dan pembersihan setiap sesi. Sampel Wayland melalui QEMU user menghasilkan median 64,625 ms dan persentil ke-95 308,794 ms untuk 50 interval. Semua interval melebihi 16,67 ms. Sampel ini memakai Pixman pada host.

### Perakitan awal Topaz di RAM

Hasil perakitan mencakup dua initramfs, pemeriksaan objek ARM64 dan pembacaan header boot v4. Konfigurasi efektif mematikan lapisan blok. Kernel pembanding pada `virt` mencapai OpenRC `default` lalu skrip sesi menolak device tree virtual. Status boot Topaz tetap `NOT_TESTED`.

Jalur Qt lulus pengujian lokal melalui QEMU user. Tujuh perubahan rootfs yang tidak sah ditolak. Uji apk dalam salinan sementara mengembalikan inventaris 22 paket.

## Pemeriksaan bootloader Topaz, 29 Desember 2026

ADB mencocokkan 12 nilai identitas dan sembilan ikatan I²C pada unit Topaz. Kernel Android yang berjalan adalah `5.15.216-Zepharo-R10-gd246c8c17548`. Informasi DT aktif dan framebuffer tidak dapat dibaca oleh akun ADB shell. Properti Android tetap melaporkan `flash.locked=1`, `vbmeta.device_state=locked` dan `verifiedbootstate=green`.

Setelah reboot ke bootloader dan penyambungan ulang kabel USB, Fastboot memberikan hasil berikut.

| Pemeriksaan | Hasil |
|---|---|
| `getvar product` | `topaz` |
| `getvar unlocked` | `yes` |
| `getvar secure` | `yes` |
| `getvar is-userspace` | `no` |
| `getvar current-slot` | `b` |
| `getvar partition-size:boot_a` dan `boot_b` | Masing-masing `0x8000000`, 128 MiB |
| `getvar max-download-size` | `771751936` byte |
| `oem device-info` | `Device unlocked=true`, `Device critical unlocked=true`, `Verity mode=true` |

Perintah `fastboot reboot` mengembalikan perangkat ke Android. ADB mengonfirmasi `sys.boot_completed=1` dan rilis kernel semula. Status verifikasi pemeriksaan bootloader adalah `PHYSICAL_DEVICE_TESTED`. Tidak ada operasi flash, pergantian slot atau penulisan partisi melalui Fastboot. Kernel ORCA belum dijalankan.

Status kunci dari Fastboot berbeda dari properti Android. Gunakan hasil bootloader untuk merencanakan uji boot sementara. Paket Qt dari run `52435271377` telah diperiksa ulang, berukuran 100.020.224 byte dengan SHA-256 `0da7921f18831818cbec62fe5f5556019d5a5d9fe481412bcb73bbcad15956ab`. Kernel paket tersebut menonaktifkan perangkat blok dan USB gadget. Jika layar tidak aktif, ADB tidak tersedia untuk membaca log kernel ORCA.

## Uji boot RAM Topaz, 29 Desember 2026

Satu percobaan memakai `boot.img` Qt dari run `52435271377`, revisi `15f65cb`, pada pukul 17:08–17:15 WIB. Sebelum pengiriman, SHA-256 cocok dengan `0da7921f18831818cbec62fe5f5556019d5a5d9fe481412bcb73bbcad15956ab`. Fastboot mengonfirmasi `product=topaz`, `unlocked=yes` dan slot aktif `b`.

Pengiriman 97.676 KiB ke RAM selesai dalam 2,046 detik. Perintah boot kemudian berakhir dengan pesan berikut.

```text
Sending 'boot.img' (97676 KB)                      OKAY [  2.046s]
Booting                                            FAILED (usb_read failed: No such device)
fastboot: error: Command failed
```

Observasi layar menunjukkan logo Mi disertai reboot berulang. ADB dan Fastboot tidak muncul selama pengamatan USB 40 detik. Tidak ada log yang membuktikan kernel ORCA, PID 1 atau OpenRC berjalan. Putusnya USB tidak cukup untuk menentukan apakah kegagalan terjadi di ABL atau setelah masuk kernel. Hasil boot adalah **GAGAL**, dengan verifikasi `PHYSICAL_DEVICE_TESTED` untuk percobaan ini.

Setelah masuk kembali ke Fastboot melalui tombol fisik, slot aktif teramati `a` dan `slot-unbootable:b=yes`. Tidak ada perintah pergantian slot sebelum pengamatan tersebut. Reboot normal dari slot `a` masih menghasilkan bootloop. Pemulihan memilih kembali slot `b` menggunakan `fastboot set_active b`. Fastboot mengonfirmasi slot aktif `b` dan `slot-unbootable:b=no`. Setelah `fastboot reboot`, ADB membuktikan `sys.boot_completed=1`, slot `_b` dan kernel semula `5.15.216-Zepharo-R10-gd246c8c17548`.

Tidak ada image yang di-flash selama percobaan atau pemulihan. Metadata pemilihan slot berubah setelah kegagalan boot, kemudian dipulihkan melalui Fastboot. Boot sementara ke RAM tetap dapat memengaruhi keadaan A/B yang dikelola bootloader. Tidak ada percobaan boot ORCA kedua.

Penyebab awal bootloop belum diketahui. Paket yang diuji belum menyediakan USB gadget, konsol serial atau pstore. Node framebuffer dan sentuhan pada DTB uji masih nonaktif, sementara DT yang diberikan ABL belum terbaca. Diagnostik tahap awal diperlukan sebelum percobaan perangkat berikutnya.

## Uji boot RAM konsol Topaz, 29 Desember 2026

Percobaan kedua memakai paket konsol dari [run 52511802437](https://github.com/bromanprjkt/orca/actions/runs/52511802437), revisi `d22004332e353d51cb4f3aa371a91a96344bf493`. Sebelum uji, pemeriksaan integrasi dan checksum lulus. `boot.img` berukuran 21.184.512 byte dengan SHA-256 `b2f05f9892eb633db55488e3bc8e41114a4a0eb03c9266dcfc35e1b571981810`. Android selesai boot di slot `_b`, baterai 99% dan suhu baterai 31°C. Identitas Topaz NFC serta ikatan I²C sesuai dengan inventaris sebelumnya.

Fastboot mengonfirmasi `product=topaz`, `unlocked=yes`, slot aktif `b` dan kedua slot tidak ditandai unbootable. Pada 18:51:21–18:51:22 WIB, satu perintah boot sementara memberikan hasil berikut.

```text
Sending 'boot.img' (20688 KB)                      OKAY [  0.441s]
Booting                                            FAILED (usb_read failed: No such device)
fastboot: error: Command failed
```

Observasi layar menunjukkan logo Mi dan reboot berulang tanpa log kernel yang terlihat. Setelah masuk Fastboot melalui tombol fisik, slot aktif teramati `a` dan `slot-unbootable:b=yes`. Pemulihan mengembalikan slot `b`, memeriksa `slot-unbootable:b=no`, lalu menjalankan reboot normal. Pada 18:54:19 WIB, ADB mengonfirmasi `sys.boot_completed=1`, slot `_b` dan kernel `5.15.216-Zepharo-R10-gd246c8c17548`. Tidak ada image yang di-flash. Pemulihan terbatas pada metadata pemilihan slot.

Pemeriksaan setelah pemulihan tidak dapat membaca `/sys/fs/pstore/console-ramoops-0`, `/sys/fs/pstore/dmesg-ramoops-0` atau `/proc/last_kmsg` dari ADB shell. Alasan boot yang terbaca adalah `bootloader`, setelah perintah reboot normal. Nilai itu tidak menentukan penyebab kegagalan ORCA. Bukti bertipe, manifes dan checksum disimpan lokal di `out/topaz-ram-console-20261229-vtbudhnb/`, di luar pelacakan Git.

Hasil percobaan adalah **GAGAL** dengan verifikasi `PHYSICAL_DEVICE_TESTED`. Pengecilan image, perbaikan link, satu CPU aktif dan adaptor konsol belum menghasilkan bukti masuk kernel. Kegagalan awal belum dapat ditempatkan pada ABL atau Linux. Tidak ada percobaan boot tambahan setelah pemulihan.

## Perbaikan diagnosis boot, 29 Desember 2026

Analisis kontainer memastikan Image percobaan meminta 100.532.224 byte memori kernel. [Perhitungan ABL referensi](BOOT.md#ruang-pemuatan-kernel) memberi batas atas konservatif 87.547.904 byte sebelum ramdisk vendor. Perakit menolak Image Qt tersebut dan menerima ukuran Image konsol sebelumnya. Nilai buffer aktual pada firmware unit belum diketahui, sehingga perbedaan ini masih menjadi kandidat penyebab kegagalan.

[Adaptor framebuffer](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-bootfb.c) berhasil dikompilasi sebagai objek AArch64 dengan LLVM 23.1.7. Objek pemetaan awal dan earlycon juga terkompilasi. Pengujian libfdt menjalankan validator yang sama dengan driver dan menolak board, revisi SoC, geometri reservasi, status serta reservasi ganda yang tidak sesuai. Pemeriksaan Kconfig efektif lulus. Kode driver dan header lulus checkpatch tanpa peringatan.

Pemeriksaan sesi menerima ID 518 revisi 1.0 dengan daftar tambahan ID 586 revisi 1.0 sebagaimana terdapat pada DT dasar referensi. Daftar tanpa 518, duplikat, ID lain dan revisi lain tetap ditolak. Board Topaz dan ikatan NFC tetap diperiksa.

Pemeriksaan link parsial mendeteksi dua referensi dari konsol ke fungsi pemetaan di section init. Setelah callback diberi anotasi `__ref`, pemeriksaan modpost terhadap objek gabungan lulus. Profil RAM juga mengatur `SECTION_MISMATCH_WARN_ONLY=n`, sehingga pelanggaran berikutnya menggagalkan build.

Profil diagnosis memilih satu CPU aktif, VA 48 bit dan log kernel lebih rinci. Sesi ini belum menguji antarmuka Qt atau kinerja perangkat. Kompilasi adaptor berstatus `COMPILED`. Hasil lokal ini terbatas pada kompilasi dan pengujian validator. [Uji fisik berikutnya](#uji-boot-ram-konsol-topaz-29-desember-2026) gagal tanpa log kernel yang terlihat.

## Audit referensi dan probe awal, 29 Desember 2026

Analisis memakai cabang `topaz` dari [referensi komunitas](https://api.github.com/repositories/1432508741), revisi `8a54c9a06534babd1dd412140feada41af6400f5`. Alurnya memuat shim ARM64 v4, menampilkan diagnostik sebelum kernel, memuat payload internal dan memasang rootfs HFS+ dari `userdata`. Resep menyediakan uji RAM dan penulisan ke partisi boot. Rootfs permanen serta dukungan UFS merupakan bagian dari jalur tersebut. Kode pemuat dan penulisan UFS tidak disalin.

Pemeriksaan Android pada 19:07 WIB menemukan satu alias `userdata` menuju `/dev/block/sda19`, satu `metadata` menuju `/dev/block/sda12`, `boot_a` dan `boot_b` yang terpisah serta `/data` F2FS melalui device mapper. Slot Android tetap `_b`. Tidak ada operasi erase, format, flashing atau pergantian slot selama audit ini. Rootfs RAM ORCA tidak memakai `userdata`.

[Probe ORCA](BOOT.md#probe-sebelum-kernel) dikompilasi dua kali dengan Clang dan LLD 23.1.7. ELF, Image dan kedua kontainer identik antar-build. ELF tidak memiliki relokasi tertunda. Perakit memverifikasi source libfdt, menjalankan validator framebuffer dan pengujian operasi byte native, lalu memeriksa hasil pengemasan. Status implementasi `IMPLEMENTED`, verifikasi `COMPILED` dan perangkat `NOT_TESTED`.

| Berkas | Byte | SHA-256 |
|---|---:|---|
| `Image` | 22.128 | `55fc0a93419e6584837ccce68b0e20c701adaea228c9f4ccb4afa251ef76b18d` |
| `probe.elf` | 83.208 | `29c02d4a65f66e007690c8f043bd356e18ff206cf06fda8c32d49e6dabdd9a1d` |
| `boot-probe.img` | 32.768 | `76e5981a550e35163e4117b721325fc54b439f679bc3145808592c2735133f5c` |
| `boot-probe-reference.img` | 32.768 | `c62c52157e4f3e42467fc5c995b539ee67386fbbf0cab0a5153e62626ee15adb` |

Pembaca boot image AOSP mengekstrak Image yang sama dari kedua kontainer. Perbedaan kedua kontainer terbatas pada field `os_version` di byte 16–19. Nilai referensi tersebut merupakan percobaan kompatibilitas header dan belum terbukti memperbaiki boot Topaz. Validator framebuffer native juga lulus AddressSanitizer dan UndefinedBehaviorSanitizer. Seluruh 90 uji unit, actionlint dan pemeriksaan diff lulus. Checkpatch dijalankan dengan pengecualian `VOLATILE`, karena probe freestanding memakai akses framebuffer volatile tanpa API kernel.

Artefak berada di `out/topaz-entry-probe-20261229-final-a/` dan salinan pembanding di `out/topaz-entry-probe-20261229-final-b/`. Probe ini tidak memuat atau menjalankan Linux. Hasil kompilasi dan parser tidak mengubah status kegagalan boot fisik kernel sebelumnya. Belum ada pengujian fisik probe.

## GitHub Actions

### Kegagalan build Qt Topaz, 29 Desember 2026

[Run 52525982560](https://github.com/bromanprjkt/orca/actions/runs/52525982560), revisi `667f61f037f2b60d2188538239aefce95ff4b855`, dijalankan manual dengan profil Qt. Run berakhir `failure` pada percobaan pertama, 20:00:38–20:09:19 WIB.

| Job | Hasil CI | Verifikasi lokal |
|---|---|---|
| `topaz-rootfs` | `success` | Artefak belum diunduh. |
| Perakitan initramfs | `success`, termasuk kompilasi dan uji Qt ARM64 | Artefak dan log uji belum diperiksa. |
| `topaz-kernel` | `failure` pada pemeriksaan ukuran memori Image setelah kompilasi | Melampaui batas konservatif ABL. Artefak belum diunduh. |
| `topaz-boot` | `skipped` | Paket boot dari run ini tidak tersedia. |

[Metadata artefak](https://api.github.com/repos/bromanprjkt/orca/actions/runs/52525982560/artifacts) mencantumkan tiga ZIP berikut. Ukuran dan hash pada tabel berasal dari API dan belum dibandingkan dengan byte hasil unduhan.

| Berkas | Byte menurut API | SHA-256 menurut API |
|---|---:|---|
| `topaz-rootfs-52525982560-1.zip` | 4.648.155 | `ac8b87baeddb2013f5b084c23647b603a9f85693cd8e5a7b9bdc5bb51fa543c2` |
| `topaz-qt-52525982560-1.zip` | 90.401.575 | `47141375d91bce9a9dbcb96d137e306455a97087e8d2dc9f62f5f7c4b8c2dd8b` |
| `topaz-kernel-52525982560-1.zip` | 90.448.053 | `ab238eebdb01d863c6f52b10322acd742067e7073592573888195f761eb324c6` |

Anotasi publik hanya menyebutkan `Process completed with exit code 1.` Akses unduhan API memerlukan autentikasi dan mengembalikan HTTP 401. Layanan unduhan publik mengembalikan HTTP 500 pada beberapa jalur, termasuk setelah run berakhir. Log kegagalan menunjukkan bahwa `verify()` memanggil `check_image()` dan ditolak oleh `load_window()` dengan pesan `kernel memory exceeds conservative ABL load window`. Kompilasi dan penulisan Image telah selesai sebelum pemeriksaan itu. Batas acuannya 87.547.904 byte termasuk BSS. Ukuran memori Image run ini belum terbaca. Verifikasi artefak berstatus `BLOCKED` dengan hasil `NOT_TESTED`. Bukti metadata tersimpan di `out/ci-52525982560-1/`, di luar pelacakan Git.

Pemeriksaan ADB baca saja mengonfirmasi Topaz NFC, Android selesai boot di slot `_b`, kernel Zepharo R10, baterai 100% dan suhu baterai 31°C. Tidak ada reboot, flashing atau perubahan partisi selama pemantauan run ini.

### Perbaikan kompresi Topaz, 29 Desember 2026

Perakit initramfs memakai ARM64 BCJ dan LZMA2 preset 6 dengan dictionary 32 MiB serta CRC32. XZ dan liblzma 5.4.5 dikunci melalui checksum paket Ubuntu AMD64. Perubahan mempertahankan aplikasi, pustaka, data ICU dan font. Batas memori ABL 87.547.904 byte tetap berlaku. Pesan penolakan kini menyebutkan kebutuhan memori, batas dan kelebihannya dalam byte.

Seluruh 94 uji unit, actionlint, checkpatch adaptor uji serta pemeriksaan diff lulus. Decoder XZ dari sumber Linux yang dikunci berhasil membaca fixture 32 MiB dan menolak empat masukan terpotong atau dengan data tambahan. Adaptor juga lulus AddressSanitizer dan UndefinedBehaviorSanitizer. Uji produksi dua arsip konsol dengan dictionary 8 MiB sebelumnya menghasilkan keluaran identik. Profil saat itu memakai 32 MiB.

Pengukuran arsip Qt sebelumnya mempertahankan seluruh 313.962.236 byte CPIO. Preset 6 tanpa BCJ menghasilkan 75.805.916 byte, sementara ARM64 BCJ dengan dictionary 8 MiB menghasilkan 70.252.996 byte. Kedua hasil tersebut masih terlalu besar bila ditambah kebutuhan memori kernel diagnosis. Pengemasan produksi lokal dengan dictionary 32 MiB kemudian menghasilkan 68.616.092 byte dari 313.962.804 byte CPIO klien saat ini. SHA-256 arsip `ab86b0b42fd3917c0a00a0c166655a8eeb0fc96e977bc07adfa3d765aaef4ede`. Seluruh 205 berkas klien dipertahankan dan diverifikasi per berkas. Hasil ini mengukur pengemasan, tanpa kompilasi ulang Qt atau kernel lokal.

Workflow menerima satu penanda build konsol atau Qt pada push ke cabang pengembangan saat itu. Permintaan dengan kedua penanda ditolak dan kecocokan profil dengan payload diperiksa sebelum build kernel. Pemeriksaan decoder terhadap arsip sebenarnya dijalankan sebelum Kbuild. Perubahan ini tidak menjalankan operasi ponsel.

### Kegagalan batas memori setelah kompresi, 29 Desember 2026

[Run 52545082537](https://github.com/bromanprjkt/orca/actions/runs/52545082537), revisi `09e3f5cdc4e445f8bedf2f85b16b68fb1b1b8a77`, menggunakan dictionary 32 MiB. Rootfs dan sesi Qt ARM64 lulus. Job kernel menyelesaikan kompilasi, lalu gagal pada `verify()` karena kebutuhan memori Image 87.556.096 byte melewati batas konservatif ABL 87.547.904 byte sebesar 8.192 byte. Job paket boot dilewati. Tidak ada paket boot yang lulus verifikasi dari run ini.

| Artefak | Byte ZIP | SHA-256 ZIP |
|---|---:|---|
| `topaz-qt-52545082537-1.zip` | 73.305.774 | `926909695b4fdcb6ee9cf5144101ac85ec264cc474256a618e710bde524f0336` |
| `topaz-kernel-52545082537-1.zip` | 73.351.499 | `ff6cef3ff28a2a4341d8ab4fd9cb328fcdaa0a76a010918f1513bfd15b254bf2` |

Ukuran dan SHA-256 kedua ZIP cocok setelah diunduh. Pemeriksa dari revisi yang sama menerima checksum internal, sumber, konfigurasi tertanam, rootfs, enam hasil Qt Test ARM64 dan tepat satu salinan initramfs yang sesuai di Image. Image berukuran 86.118.408 byte dengan SHA-256 `4489329f471a4cf5d0dffd928a68f9a52ba3fd6b37b7e4f58289ee7fbd718562`. Initramfs berukuran 68.634.132 byte dengan SHA-256 `c2aada3566b92a71f6e9308b022a823259c3c8cdb8c08223713672a0206ca82d`. Kegagalan batas memori 8.192 byte terulang pada pemeriksaan Image lokal.

Artefak kernel memuat lima berkas diagnosis, termasuk hasil kompilasi yang ditolak pemeriksa. Keberhasilan upload mempertahankan bukti kegagalan dan tidak mengubah hasil job `failure`. Bukti unduhan dan verifikasi berada di `out/ci-52545082537-1/`, di luar pelacakan Git.

Perbaikan berikutnya memakai dictionary 64 MiB dengan encoder, filter dan isi aplikasi yang sama. Decoder native dan pemeriksa header memakai batas dictionary yang sesuai. Batas Image tetap 87.547.904 byte. Tambahan ruang kerja decoder sebesar 32 MiB diperlukan selama pembongkaran initramfs.

Seluruh 95 uji unit lulus, termasuk penolakan kelebihan memori 4 KiB dan 8 KiB serta dictionary yang berbeda meskipun CRC header valid. Decoder native dari sumber kernel membaca fixture 64 MiB dengan isi identik dan menolak enam masukan rusak, terpotong, tambahan atau dictionary berlebih. Uji decoder dengan AddressSanitizer dan UndefinedBehaviorSanitizer, actionlint, checkpatch serta pemeriksaan diff lulus. Implementasi `IMPLEMENTED`, verifikasi perubahan `UNIT_TESTED`, integrasi Image baru `IN_PROGRESS` dan boot fisik baru `NOT_TESTED`.

Pengemasan produksi lokal dengan dictionary 64 MiB menghasilkan 68.215.928 byte, berkurang 400.164 byte dari paket lokal 32 MiB. SHA-256 arsip `c1be114d24a8322953279168e063f8ec8d4622296e78eca270da6bc9fe570967`. Decoder native dari sumber Linux juga membaca seluruh paket tersebut dan menghasilkan 313.962.804 byte CPIO yang identik dengan masukan perakit, SHA-256 `96beae2fdae50e80ee5cb44309fbb19e61ef32a29a1675b37db59e94037ed653`. Seluruh 205 berkas klien dipertahankan. Lingkup pengemasan berstatus `INTEGRATION_TESTED`. Kebutuhan memori Image lengkap tetap harus diperiksa setelah build CI.

### Kernel Qt Topaz dengan dictionary 64 MiB, 29 Desember 2026

[Run 52551457727](https://github.com/bromanprjkt/orca/actions/runs/52551457727), revisi `b3cc28399644ec2ffaa7e38f81aa961b4c92ef38`, lulus pada percobaan pertama, 22:22:24–22:34:45 WIB. Keempat job Topaz merakit rootfs, menguji Qt ARM64, mengompilasi Image dan memverifikasi paket boot v4. [Validasi revisi yang sama](https://github.com/bromanprjkt/orca/actions/runs/52551457733) juga lulus dengan 95 uji unit.

| Berkas | Byte | SHA-256 |
|---|---:|---|
| `topaz-rootfs-52551457727-1.zip` | 4.648.154 | `cd5b37178d706fd5b19a00a70e7d41d26283be76806ba2118c384b3f691efd95` |
| `topaz-qt-52551457727-1.zip` | 72.899.279 | `ac09d5ff1e6d1082644a1bb6119dcbf08c54c95f334e4a6301c56d2fef4634ac` |
| `topaz-kernel-52551457727-1.zip` | 72.945.697 | `ab0e5c64b0e9f46644ccaa277d71f0537cf4ee5c40dfb77ed7cd54b6f71a4846` |
| `topaz-boot-qt-unsigned-52551457727-1.zip` | 72.911.773 | `a5ab4359b5abc28361b1cbaeacdb1b2eaf2c99944df543d6b83521f36c90309b` |
| `orca-topaz.cpio.xz` | 68.227.852 | `53818e4835e1734ccd6b0fb16625829891a1d1f48a7303ffa1e514f1acbcb963` |
| `Image` | 85.725.192 | `2ecd45dddf1b7f0d8a4b8296704f409ae9a8a5bd3f5dbae70e90339f3f2b870c` |
| `boot.img` | 85.737.472 | `6a43ee96bb51494e7f7d4c3e5b4c0fa074f67feb01aa1c447a6114d9c0162f3c` |

Seluruh ZIP telah diunduh dan cocok dengan ukuran serta SHA-256 metadata GitHub. Checksum internal, identitas run dan percobaan, sumber, rootfs, enam hasil Qt Test ARM64, konfigurasi kernel tertanam dan satu salinan initramfs yang sesuai lulus verifikasi lokal. Pembaca AOSP revisi `808ecd09666ffe0ff5800f02af693abce56eb395` memulihkan Image identik dari kontainer v4. Pengujian native decoder dari sumber Linux yang dikunci menghasilkan 313.960.188 byte CPIO yang cocok, SHA-256 `51c0e3e0d780a3cb9506742a242b0f493d59f927119cb6318db5f8d90b74c8ef`. Log Kbuild tidak memuat error, warning, section mismatch atau simbol yang belum terselesaikan.

Header Image meminta 87.162.880 byte memori, dengan sisa 385.024 byte terhadap batas konservatif 87.547.904 byte. Pemeriksaan yang menolak run sebelumnya tetap aktif. Tata letak ABL unit dan ukuran ramdisk vendor tetap `UNKNOWN`. Kelulusan batas acuan ini belum membuktikan kecocokan pemuatan pada firmware unit. Kernel berstatus `COMPILED` dan paket boot `INTEGRATION_TESTED`. Paket memakai DTB eksternal dan belum ditandatangani.

Perbandingan dengan initramfs run `52545082537` menemukan 967 nama entri yang sama. Semua pustaka, QML dan aset identik. Perbedaan terbatas pada identitas rilis dan 114 byte waktu modifikasi pada 38 entri resource di biner shell. Byte ELF lain identik. Normalisasi waktu resource Qt belum diterapkan, sehingga dua build bersumber sama belum dijamin identik byte demi byte. Hasil per run tetap diverifikasi dengan checksum masing-masing.

Bukti lokal berada di `out/ci-52551457727-1/`, di luar pelacakan Git. Pemeriksaan Android baca saja mengonfirmasi varian Topaz NFC, seluruh pencocokan identitas dan I²C, kernel Zepharo R10 serta driver fingerprint Android `goodix_fp`. Hasil ini tidak membuktikan fungsi driver ORCA. Boot fisik Image baru masih `NOT_TESTED` pada akhir verifikasi luring.

Persiapan pengujian fisik berikutnya mengonfirmasi Android selesai boot di slot `_b`, lalu meminta reboot ke bootloader. Fastboot belum terdeteksi di USB setelah 60 detik. Tidak ada flashing, perubahan slot, penghapusan userdata atau perintah boot Image ORCA. Pengujian Image fisik tetap `NOT_TESTED` sampai koneksi bootloader tersedia.

### Kernel diagnosis Topaz, 29 Desember 2026

[Run 52511802437](https://github.com/bromanprjkt/orca/actions/runs/52511802437), revisi `d22004332e353d51cb4f3aa371a91a96344bf493`, lulus pada percobaan pertama, 18:34:01–18:40:39 WIB. Keempat job Topaz berhasil merakit rootfs, initramfs konsol, Image dan paket boot v4. [Validasi revisi yang sama](https://github.com/bromanprjkt/orca/actions/runs/52511802726) juga lulus. Profil `compile` dan `boot` untuk jalur manual dilewati sesuai konfigurasi.

| Berkas | Byte | SHA-256 |
|---|---:|---|
| `topaz-rootfs-52511802437-1.zip` | 4.648.154 | `84db5b3e9d07decfa6d01c00e870399f825b3c4adea3539b83621d76afaa30bc` |
| `topaz-console-52511802437-1.zip` | 8.313.968 | `35ae9dac63963504f40688cbeb26fa0a36679d1324696f93666e38e025f42817` |
| `topaz-kernel-52511802437-1.zip` | 8.360.842 | `d69fdee42223128c0cd0924f42616015737354236d84b47e16491c34e088e0b4` |
| `topaz-boot-console-unsigned-52511802437-1.zip` | 8.326.967 | `f3ec1181b27024c57007cd26b2af7f4e2b9c267f90b2e849067ef749bb23ee85` |
| `orca-topaz.cpio.xz` | 3.663.236 | `e13a63d090eafe78822291a5c570620409d9d35d649020caa5343316e681068d` |
| `Image` | 21.172.232 | `5eaf3b44e2dfe46bb3fe5704330fd68728b78934718380a8a474dea372e67f2d` |
| `boot.img` | 21.184.512 | `b2f05f9892eb633db55488e3bc8e41114a4a0eb03c9266dcfc35e1b571981810` |

Ukuran dan hash keempat ZIP cocok dengan [metadata GitHub](https://api.github.com/repos/bromanprjkt/orca/actions/runs/52511802437/artifacts). Semua `SHA256SUMS` lulus setelah transfer. Salinan rootfs identik di kedua tahap. Pemeriksa integrasi menerima revisi, run, percobaan, sumber, konfigurasi tertanam dan tepat satu salinan initramfs yang sesuai. [Pembaca AOSP](https://android.googlesource.com/platform/system/tools/mkbootimg/+/808ecd09666ffe0ff5800f02af693abce56eb395/unpack_bootimg.py) mengekstrak kembali Image yang identik dan membaca header v4 tanpa tanda tangan.

Clang dan LLD 18.1.3 menyelesaikan link `7.3.11-orca` tanpa diagnostik error, warning, section mismatch atau simbol yang belum terselesaikan. Log mencatat pemeriksaan objek FTS, GENI I²C, simpledrm dan adaptor framebuffer. Konfigurasi mengaktifkan `SERIAL_CORE_CONSOLE`, mempertahankan pemeriksaan section init ketat dan mematikan lapisan blok, MMC, MTD serta modul.

Header ARM64 meminta 22.609.920 byte memori kernel, di bawah batas konservatif 87.547.904 byte. Tata letak ABL dan ukuran ramdisk vendor pada unit tetap `UNKNOWN`. Initramfs konsol memuat 737 entri dengan `/init`, konsol dan skrip sesi yang sesuai. Uji validator DT lokal juga lulus dengan AddressSanitizer dan UndefinedBehaviorSanitizer.

Kernel berstatus `COMPILED` dan paket boot `INTEGRATION_TESTED`. Profil ini menyediakan diagnosis konsol dengan satu CPU aktif dan tidak menyertakan Qt. [Percobaan fisik setelah verifikasi build](#uji-boot-ram-konsol-topaz-29-desember-2026) berstatus `PHYSICAL_DEVICE_TESTED` dengan hasil bootloop. Belum ada bukti log kernel, PID 1 atau fungsi perangkat pada revisi ini.

### Kegagalan link konsol Topaz, 29 Desember 2026

[Run 52508044044](https://github.com/bromanprjkt/orca/actions/runs/52508044044), revisi `3481c7e8d8b920807a0ea6b358aa2bf7701c8a5e`, gagal pada link Image. Rootfs dan initramfs konsol lulus. Artifact kernel hanya berisi `build.log`, sehingga tidak tersedia Image atau paket boot dari run ini. ZIP log berukuran 13.072 byte dengan SHA-256 `29f8d8fb80754f72ec71ea148ba710744b2477ba974de089e9c9536ac37f5013` dan cocok setelah diunduh.

LLD melaporkan `undefined symbol: uart_parse_earlycon` dari `drivers/tty/serial/earlycon.o`. Pada sumber Linux yang dikunci, definisi fungsi berada dalam blok `SERIAL_CORE_CONSOLE || CONSOLE_POLL` di `serial_core.c`. Konfigurasi adaptor sebelumnya memilih `SERIAL_CORE` dan `SERIAL_EARLYCON`, sementara kedua opsi penjaga definisi tersebut tidak aktif.

Patch adaptor kini memilih `SERIAL_CORE_CONSOLE`. Pemeriksa konfigurasi efektif mensyaratkan ketiga dependensi serial dan uji negatif menolak konfigurasi yang mematikannya. Kegagalan perintah Kbuild mencetak hingga 80 baris terakhir, dibatasi 16 KiB, ke log job serta tetap menyimpan log lengkap dan meneruskan kode kegagalannya. Dua uji proses memeriksa keluaran sukses dan gagal. Seluruh 82 uji unit dan actionlint lulus secara lokal. Pemeriksaan section init tetap ketat. Build ulang penuh dan pengujian fisik dicatat terpisah.

Kconfig efektif dan kompilasi ARM64 lokal dengan LLVM 23.1.7 lulus untuk `serial_core.o`, `earlycon.o` dan `topaz-bootfb.o`. Link parsial ketiga objek mendefinisikan `uart_parse_earlycon` dan tidak lagi menyisakan referensi yang belum terselesaikan untuk simbol tersebut. Hasil ini belum menggantikan link Image lengkap dengan LLVM 18.1.3 di CI.

### Kernel Topaz dengan Qt, 29 Desember 2026

[Run 52435271377](https://github.com/bromanprjkt/orca/actions/runs/52435271377), commit `15f65cb8aa4c4e42540605b8e6154e31974cfee2`, lulus pada percobaan pertama (09:43:23–09:58:29 WIB). Keempat job Topaz merakit rootfs, menguji klien Qt ARM64, mengompilasi kernel dan mengemas `boot.img` v4 tanpa tanda tangan. Job `topaz-boot` memeriksa kontainer secara luring. Boot fisik tetap `NOT_TESTED`.

| Berkas | Byte | SHA-256 |
|---|---:|---|
| `topaz-boot-qt-unsigned-52435271377-1.zip` | 90.402.629 | `d44527f2cfa68896f3549b7c86f532c784ca357edd3a3898137814b6b1339c87` |
| `topaz-kernel-52435271377-1.zip` | 90.436.369 | `56f6e465484016fbb5b456b8855500a5fe859da8b5d9de35359f8fc8bc791e18` |
| `topaz-qt-52435271377-1.zip` | 90.401.289 | `cd3c34ce25e3d40ea2a92efb192e8277527a915a4a123d1440beb0921dfecf01` |
| `topaz-rootfs-52435271377-1.zip` | 4.648.156 | `4c6519bc3430a5c22fceb07edc65244aa923e42f04af166e735c5903050b2209` |
| `orca-topaz.cpio.xz` | 85.724.748 | `db791f034a5129b67ded0784efdf5af1bec4425117d8f31ea109795b58aee928` |
| `Image` | 100.009.992 | `240341a088fb2e29ba93fcda8ddbfdbd5fbdc312e956a4a33c030646d8e95a7c` |
| `boot.img` | 100.020.224 | `0da7921f18831818cbec62fe5f5556019d5a5d9fe481412bcb73bbcad15956ab` |

Ukuran dan SHA-256 keempat ZIP cocok dengan [metadata GitHub](https://api.github.com/repos/bromanprjkt/orca/actions/runs/52435271377/artifacts). Semua `SHA256SUMS` lulus. Salinan rootfs dalam paket Qt identik dengan keluaran `topaz-rootfs`. [Pemeriksa integrasi](../scripts/build/topaz_kernel.py) mengonfirmasi asal artefak, konfigurasi tertanam dan tepat satu salinan initramfs dalam Image. [Pembaca AOSP](https://android.googlesource.com/platform/system/tools/mkbootimg/+/808ecd09666ffe0ff5800f02af693abce56eb395/unpack_bootimg.py) mengekstrak kernel yang identik dengan Image hasil kompilasi.

Qt 6.12.1 lulus empat skenario offscreen ARM64 melalui QEMU user, yaitu Beranda tanpa terminal, informasi perangkat, gestur dan panel sistem. Qt Test mencatat enam hasil lulus termasuk inisialisasi dan pembersihan. Arsip CPIO memuat 966 entri, termasuk `orca-shell` dan plugin linuxfb serta evdev. Hanya biner `orca-shell` yang berbeda dari arsip Qt lokal. CI menggunakan Clang dan LLD 18.1.3, sedangkan pengujian lokal menggunakan 23.1.7.

Kernel `7.3.11-orca` berstatus `COMPILED`. Log Kbuild mengonfirmasi objek FTS, GENI I²C dan simpledrm. Konfigurasi menonaktifkan lapisan blok, MMC dan MTD. Paket boot berstatus `INTEGRATION_TESTED` dan memerlukan DTB eksternal. Layar dan sentuhan fisik belum diuji.

### Kernel konsol Topaz, 29 Desember 2026

[Run 52423877930](https://github.com/bromanprjkt/orca/actions/runs/52423877930), commit `d597d5729d6884d873ee1bd59a12c32c99e8db80`, lulus pada percobaan pertama (08:17:24–08:24:15 WIB). Job initramfs merakit Alpine dan OpenRC. Job `topaz-kernel` memakai Clang dan LLD 18.1.3 untuk menghasilkan Image ARM64 `7.3.11-orca` dan memeriksa tata letak boot v4 di runner. Profil konsol tidak menyertakan Qt atau `boot.img`. Status kernel `COMPILED`. Boot fisik `NOT_TESTED`.

| Berkas | Byte | SHA-256 |
|---|---:|---|
| `topaz-console-52423877930-1.zip` | 8.313.386 | `403663cf9df34743ef2b56be815e363c2e74fa713cb1723ef1902b8ed85f654d` |
| `topaz-kernel-52423877930-1.zip` | 8.346.710 | `a96121ccd1b79430bfd7aec3823d6ca403684536d12e305c62294552eab06b4c` |
| `Image` | 17.958.920 | `74b3d1a844eafce98feabe63274ac7a7f2709b80fd3b9cec3f09357c23574fa6` |

Ukuran dan SHA-256 kedua ZIP cocok dengan [metadata GitHub](https://api.github.com/repos/bromanprjkt/orca/actions/runs/52423877930/artifacts). Setelah ekstraksi, seluruh `SHA256SUMS` dan [pemeriksaan kernel](../scripts/build/topaz_kernel.py) lulus untuk revisi, run dan percobaan yang sama. Image memuat tepat satu salinan initramfs konsol pada revisi tersebut, SHA-256 `1718c90f25430bea80b77a2ebaa56260b887bebd06848135482a48f389619e31`. Konfigurasi tertanam menonaktifkan lapisan blok, MMC dan MTD.

Pengemasan luring dari Image konsol menghasilkan `boot.img` v4 sepanjang 17.969.152 byte, SHA-256 `85a375f708b65315953109e5c3eb52efb2a75f9ab811e99954cc36e40b17798c`. [Pembaca AOSP](https://android.googlesource.com/platform/system/tools/mkbootimg/+/808ecd09666ffe0ff5800f02af693abce56eb395/unpack_bootimg.py) mengekstrak kembali Image yang identik. Kontainer tersebut belum ditandatangani dan tidak memuat Qt atau driver FTS baru.

### Pengujian 28 Desember 2026

Kelima eksekusi [workflow](https://github.com/bromanprjkt/orca/actions) lulus pada percobaan pertama. Waktu menggunakan WIB.

| Run | Mulai | Selesai | Hasil |
|---|---|---|---|
| `52291793127` | 19:08:55 | 19:09:04 | Validasi workflow, tautan dan uji unit lulus. |
| `52291902715` | 19:09:36 | 19:09:53 | Rootfs identik pada dua rakitan. Tujuh mutasi ditolak dan siklus apk lulus. |
| `52291927978` | 19:09:46 | 19:11:06 | Profil `topaz` mengompilasi 50 objek dan satu DTB uji. Job boot dilewati sesuai konfigurasi. |
| `52291941712` | 19:09:51 | 19:10:07 | Clang dan LLD 18.1.3 menghasilkan dua ELF identik. Verifikasi setelah unduhan lulus. |
| `52295300961` | 19:30:13 | 19:42:56 | Profil `virt` mengompilasi 12 objek uji dan Image `7.3.11-orca`. Dua boot, reboot dan shutdown lulus. |

### Hasil build

| Berkas | Byte | SHA-256 |
|---|---:|---|
| `orca-arm64-musl` | 6.944 | `df5be9145bcd1ae7067e5517f56b46bd2060f398e834bd15a6a3867db9a7bd16` |
| `orca-aarch64.tar` | 13.957.120 | `6c7d7dd79b71d159ba15773378221fb9dcb57616af1d77a01b24f41de44881b1` |
| `Image` | 10.445.312 | `101da5b3db9257085859df6656330f91095338600161506766414024d9605415` |

QEMU user 11.1.4 menjalankan ELF hasil unduhan dengan loader musl dari rootfs. Program mencetak `ORCA ARM64 musl probe` dan keluar dengan kode 0. Manifes CI mencatat `runtime=NOT_TESTED` karena eksekusi berlangsung terpisah setelah build.

### Arsip GitHub

Ukuran dan SHA-256 ZIP cocok dengan [metadata artefak](https://api.github.com/repos/bromanprjkt/orca/actions/artifacts). Verifikasi berkas internal menggunakan manifes dan `SHA256SUMS`. Workflow rootfs menyimpan hasil pemeriksaan di log job.

| ZIP | Byte | SHA-256 |
|---|---:|---|
| `orca-arm64-musl-52291941712-1.zip` | 5.707 | `0db36c940be8144ddd87a6da7e4a6c4cb82456c964679c5fb8293c1b635b51c8` |
| `orca-kernel-topaz-52291927978-1.zip` | 46.571 | `8220b5ffb96cb60990079e3c83336bc597e309bb248b4aedc72f5059d24f2b40` |
| `orca-kernel-virt-52295300961-1.zip` | 4.945.340 | `0f5ab8dcbbc797e71ebbc223843fb9eeda7f4db28733bffe3761fadd458d6c49` |
| `orca-virt-services-52295300961-1.zip` | 5.542 | `82739aa713381d0fc213b221612af3c12197c7b562536c7616c210a34081d709` |

## Layanan di QEMU

QEMU system 11.1.4 menjalankan satu Cortex-A53 virtual dengan RAM 256 MiB. Kedua siklus memulihkan hostname dan loopback melalui OpenRC, mendeteksi framebuffer serta tablet virtio, mengirim UDP dua arah melalui hub terisolasi dan menyelesaikan transaksi Binder pada binderfs privat.

Uji cgroup membatasi memori pada 8 MiB dengan swap zRAM 16 MiB. Pemeriksaan membaca kembali 12 MiB data. Sampel swap mencapai 4.333.568 byte pada boot pertama dan 4.337.664 byte pada boot kedua. Nilai ini hanya menggambarkan beban sintetis tersebut.

## Pemeriksaan komponen

| Lingkup | Hasil |
|---|---|
| Validasi dasar | 40 uji unit lulus. actionlint memeriksa empat workflow dan ShellCheck memeriksa skrip boot serta inventaris. |
| Integritas | [Uji negatif](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/integration/reject_mixed_outputs.py) menolak lima kombinasi artefak yang tidak cocok. |
| Qt native | [Pengujian shell](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/ui/shell_test.cpp) lulus 15 kasus pada setiap mode, offscreen dan Weston headless. |
| Qt ARM64 | [Uji klien](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/ui/arm64_wayland.py) melalui QEMU user dan Weston lulus 12 kasus. |

Setelah pemisahan profil Redmi dan penambahan Ethernet, 43 uji unit dan 13 kasus Qt ARM64 lulus. actionlint, ShellCheck dan qmllint juga lulus pada perubahan tersebut.

## Pratinjau grafis

Pengujian grafis dilakukan terpisah dari job boot. Kedua paket memakai klien ARM64 dan rendering perangkat lunak.

| Paket | Kernel | Bukti |
|---|---|---|
| `preview-2eabcba6d4e5-101da5b3db92` | `7.3.11-orca` | Log serial memuat `ORCA Qt shell loaded`. Dua tangkapan layar memperlihatkan animasi boot dan Beranda. |
| `preview-2eabcba6d4e5-1397ab0c93d2` | `7.3.11-0-virt` | Delapan tampilan melalui GTK mencakup boot, Beranda, Pusat Kontrol, dua keadaan Notifikasi, Setelan, Tentang ponsel dan gestur kembali ke Beranda. |
| `preview-400e0d4a3e2d-101da5b3db92` | `7.3.11-orca` | Sebelas tangkapan layar dan log serial lulus. Uji memakai input tablet virtio tanpa jendela GTK. |

Uji Ethernet memakai Image ORCA dari run `52295300961` dan rakitan shell baru. Tombol **Sambungkan** mendapat alamat `10.0.2.15` dari DHCP QEMU. Tombol **Putuskan** menonaktifkan antarmuka dan melepas alamat. Pemeriksa memverifikasi log serta tiga tampilan di halaman Jaringan. Status jalur ini `EMULATOR_TESTED`.

Uji negatif pada paket ORCA menggunakan media Qt kosong. Layar konsol dan log serial menunjukkan kegagalan pemasangan SquashFS dengan kode 255. Pemeriksa boot normal menolak log itu.

## Profil Redmi Note 12 4G

Pada 28 Desember 2026, konfigurasi Kbuild dari direktori bersih lulus untuk kedua varian. Pemeriksaan lokal mencatat 58 objek ARM64 untuk Topaz dan 56 untuk Tapas. Kedua [DTB uji](TOPAZ.md#device-tree) lulus kompilasi tanpa peringatan dtc dan cocok dengan checksum yang dikunci. Status port kernel `IN_PROGRESS` dengan verifikasi `COMPILED`. Build Image lengkap pada 29 Desember hanya mencakup profil RAM Topaz. [Inventaris Topaz](HARDWARE.md) berasal dari Android. Boot ORCA, radio, konsumsi daya dan akselerasi GPU pada ponsel berstatus `NOT_TESTED`.

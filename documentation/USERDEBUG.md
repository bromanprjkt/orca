# Topaz userdebug

> Bagian yang menyebut shell Qt, APK atau perintah rakitan lama merupakan catatan sistem transisi. Implementasi itu sudah dikeluarkan dari main. Gunakan [build sumber](BUILD.md), [QEMU native](QEMU.md) dan [rencana migrasi](PLATFORM_MIGRATION.md) untuk alur aktif. Hasil terdahulu tetap berlaku pada revisi yang dicatat.

Profil pengembangan Redmi Note 12 4G NFC ini memakai Linux `7.3.11-orca` dan Alpine ARM64 di UFS internal. [Uji perangkat 53116858329](INTEGRATION.md#uji-fisik-build-53116858329) mencapai antarmuka dan OpenRC dengan root ext4 baca-tulis. USB ORCA, input serta telemetri kapasitas dan pengisian tersedia. Adreno FD610 mempresentasikan frame lewat DMA-BUF dan simpledrm, dengan interval median 99–108 ms yang belum lancar. Firefox belum diuji ulang setelah crash sinyal 11 pada build sebelumnya. Radio belum aktif.

**Risiko kehilangan data.** Kedua slot Android memakai partisi `userdata` yang sama. Menulis `userdata.ext4` menggantikan data Android maupun profil ORCA yang sudah ada. Menghapus `userdata` setelah pemasangan akan menghilangkan rootfs. Artefak ini belum siap untuk instalasi. Perakitan dan pemeriksaan di bawah hanya bekerja pada berkas biasa.

## Rantai boot

1. [Kontainer v4](BOOT.md#format-boot-topaz) memuat Image ARM64. Bootloader menyediakan DTB. Ramdisk generik hanya berisi penutup CPIO. [Konfigurasi kernel](../build/kernel/topaz-userdebug.config) menonaktifkan `BLK_DEV_INITRD` dan membangun driver UFS, SCSI, GPT serta ext4 langsung ke dalam kernel.
2. [Adaptor perangkat](TOPAZ.md#penyimpanan-ufs-dan-regulator) memeriksa sambungan UFS dan menyiapkan RPM, suplai PM6125, interconnect serta SMMU pada DTB yang sesuai. Jalur ini berjalan sebelum inisialisasi grafis. Kernel mencari `root=PARTLABEL=userdata` dengan `rootwait=30` lalu memasang ext4 dalam mode baca saja. Jika partisi tidak ditemukan atau sistem berkas rusak, proses boot dapat berhenti sebelum PID 1 berjalan.
3. [Program init](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/system/userdebug/init.sh) memeriksa arsitektur, rilis kernel dan profil. Entri root dalam `/proc/self/mountinfo` menentukan nomor perangkat blok. Nomor itu harus menunjuk ke partisi `userdata` pada pengendali UFS `0x04804000` di sysfs. Setelah cocok, init memasang ulang root dengan `rw,nosuid,nodev` dan menjalankan BusyBox init. Jika pemeriksaan gagal, init mencetak tahap terakhir dan berhenti tanpa membuka shell.
4. [OpenRC](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/system/init/inittab) menjalankan `sysinit`, `boot` dan `default`. [Skrip sesi](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/system/userdebug/topaz-session.sh) memeriksa Khaje ID 518, ID board Topaz dan sambungan ST21. [Diagnostik USB ORCA](TESTING.md#log-usb-topaz) dimulai setelah pemeriksaan board dan root, sebelum pencarian firmware GPU serta Qt. Pengendali USB harus sudah terikat. Kegagalan sebelum mount memerlukan log konsol awal.
5. Profil grafis menjalankan Qt Quick dengan akun khusus `orca` (UID 1000, login dinonaktifkan). Direktori `/home/orca` menyimpan berkas dan konfigurasi. Direktori `/run/orca` menampung log serta data sementara. [Layar kunci](SECURITY.md#kunci-layar) tampil sebelum Beranda. Penyimpanan belum terenkripsi.

## Diagnosis sebelum OpenRC

Pada profil ini, `tty0` dapat terdaftar saat konsol virtual masih menggunakan `dummycon`. Opsi `keep_bootcon` mempertahankan log langsung pada framebuffer ABL selama tahap tersebut. [Driver konsol](../device/xiaomi/redmi-note-12-4g/kernel/drivers/firmware/qcom/topaz-bootfb.c) mendaftarkan framebuffer untuk `simpledrm` pada tahap `subsys_initcall`, sebelum probe host UFS. Penulisan langsung berhenti saat `fbcon` mengambil alih.

Konsol awal menggandakan ukuran glyph 8 × 16 piksel. Saat `fbcon` mengambil alih, `fbcon=font:TER16x32` mempertahankan ukuran karakter 16 × 32 piksel. Pada layar 1080 × 2400 piksel, konsol menampung 67 kolom dan 75 baris.

| Penanda konsol | Makna |
|---|---|
| `ORCA Topaz early console` | Kernel telah memetakan framebuffer awal dan menunggu konsol grafis. |
| `before SMMU and UFS` | Kernel mengenali framebuffer Topaz dan menunggu 1,5 detik sebelum menyiapkan penyedia UFS. |
| `ORCA Topaz DSI` | `L9 VDDIO 1800 mV requested` menandai permintaan suplai dalam overlay. `VDDIO unverified` berarti L9 tetap mengikuti firmware. Keduanya belum membuktikan tegangan aktual. |
| `ORCA Topaz SMMU` | `display translations` menghitung pemetaan layar aktif yang dipertahankan. Angka nol berarti tidak ada entri translasi yang cocok. |
| `ORCA SMMU DT` | Nilai properti jumlah grup dan bank pada DT firmware. `absent` memakai jumlah perangkat keras dengan batas akses port. `invalid` menunjukkan panjang atau struktur properti yang tidak dapat dibaca. Jumlah efektif diperiksa saat driver terikat. |
| `ORCA UFS err` | Salinan terbatas dari enam kesalahan awal pada penyedia penyimpanan. Pesan dipecah menjadi bagian 38 karakter. `no supplier errors captured` berarti belum ada pesan yang cocok dalam ring buffer yang terbaca. |
| `ORCA Topaz ABL scanout bandwidth active` | Driver berhasil meminta bandwidth untuk layar firmware. |
| `ORCA Topaz GPT` | `found` berarti label `userdata` sudah ditemukan. `pending` berarti pencarian masih dapat berlanjut selama `rootwait`. |
| `ORCA Topaz pre-init`, `ORCA APCS` dan `ORCA BIMC` | Status RPM, SMMU, mailbox APCS, bandwidth layar, BIMC, PHY dan host UFS. Nilai `busy` berarti kunci perangkat sedang dipakai. `display BW missing` berarti perangkat untuk permintaan bandwidth layar belum terdaftar. |
| `ORCA UFS DT` | Jika penyesuaian device tree gagal, baris ini memuat pemeriksaan yang gagal dan kode kesalahan. `overlay applied` mengonfirmasi penerapan overlay. Keberhasilan probe host dan deteksi partisi diperiksa terpisah. |
| `ORCA Topaz console` atau `ORCA Topaz fbcon unavailable` | `fbcon active` menunjukkan perpindahan konsol. Jika `fbcon` belum siap, driver mempertahankan konsol awal yang masih aktif. |
| `VFS: Mounted root` | Kernel berhasil memasang root awal. Periksa jenis sistem berkas dan mode baca saja. |
| `Run /sbin/orca-init as init process` | Kernel mencoba menjalankan PID 1. |
| `ORCA userdebug` dengan `ext4 rw` | Init memvalidasi partisi dan memasang ulang root dalam mode baca tulis sebelum menyerahkan kendali ke BusyBox. |

Kernel menampilkan ringkasan saat GPT masih `pending`. Pemeriksaan berikutnya berjalan 12 detik setelah akhir inisialisasi subsistem, lalu diulang setiap enam detik selama kernel masih dalam tahap `SYSTEM_SCHEDULING`. Catat baris `ORCA Topaz pre-init`, `ORCA UFS DT`, `ORCA SMMU DT` dan `ORCA UFS err`. Pencarian kesalahan membaca maksimal 4.096 rekaman dalam satu putaran dan menyimpan enam pesan unik. Laporan USB memerlukan layanan sesi yang dimulai setelah OpenRC. Pertahankan `userdata` saat mendiagnosis kernel agar rootfs tetap tersedia.

## Layanan profil grafis

[Manifes paket](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/build/rootfs/topaz-mobile.json) mengunci 81 paket tambahan untuk target ARM64. [Perakit](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/scripts/build/topaz_mobile.py) memeriksa hash, tanda tangan APK, dependensi dan pemuatan biner layanan. Untuk perakitan luring, `ORCA_MOBILE_INPUTS` menunjuk direktori berisi paket tambahan dan alat serta kunci dari [manifes dasar](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/build/rootfs/alpine.json). Profil konsol tetap memakai sistem dasar.

| Fungsi | Jalur dan batas |
|---|---|
| Grafis | Server Qt Wayland Compositor berada di proses shell, dengan backend EGLFS Adreno atau linuxfb. [DRM MSM dan Mesa](TOPAZ.md#port-adreno-610v2-dan-rpm) menyediakan jalur akselerasi. Profil menyertakan SQE terkunci beserta lisensinya. Shader ZAP memakai berkas perangkat melalui mount baca saja. Akselerasi baru dinyatakan aktif setelah node render dan renderer perangkat diperiksa. |
| Firefox | Paket ARM64 dan dependensinya mengikuti [manifes Wayland](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/build/qt/topaz-wayland.json). Firefox memakai XDG Shell melalui socket lokal dan sandbox bawaannya. Dua font DejaVu dari runtime terkunci juga tersedia di lokasi font sistem. Pengujian versi executable dan dependensi saat build belum membuktikan navigasi web pada Topaz. |
| Terminal | Shell mengaktifkan Terminal untuk akun non-root `orca` dengan keyboard sentuh. Setiap perintah memakai proses shell baru dengan batas waktu, keluaran dan riwayat. Sesi interaktif PTY belum tersedia. |
| CPU | CPUFreq Qualcomm memakai tabel frekuensi firmware untuk dua klaster dan governor `schedutil`. Adaptor memeriksa register, clock serta kedelapan referensi CPU sebelum mengganti binding vendor. Tidak ada tabel overclock atau pengaturan tegangan baru. |
| Wi-Fi | NetworkManager mengelola antarmuka melalui `wpa_supplicant -u`. Profil terbuka, WPA2 Personal dan SAE bersifat sementara. Kredensial tidak ditulis dalam argumen proses. |
| SIM dan data | ModemManager melaporkan status SIM dan kualitas sinyal. NetworkManager menerima APN otomatis atau manual untuk jaringan asal. Perintah ini tidak membuka SIM terkunci atau mengaktifkan roaming. |
| Bluetooth | BlueZ menangani pencarian, pemasangan dengan konfirmasi, sambung dan putus. Tidak ada agen pairing global. Perangkat yang meminta PIN Bluetooth lama belum didukung. |
| Daya | SM5602 dan BQ2589x memasok data melalui `power_supply`. Pemantauan ini tidak mengatur arus, tegangan atau suhu. |
| Sidik jari | `fprintd` dan `libfprint` memerlukan sensor yang kompatibel. Identitas sensor dan dukungan pengandar untuk unit Topaz belum terverifikasi. |
| Waktu | Qt membaca `tzdata` dan menyimpan pilihan zona per profil. Zona awal UTC. OpenRC `swclock` memakai waktu shutdown tersimpan. Image baru memiliki batas awal 31 Desember 2026 UTC yang hanya perkiraan. Klien BusyBox NTP mencoba menyelaraskan waktu ketika jaringan tersedia. Pemilihan zona dan layanan waktu tidak menulis ulang counter RTC Android. |

OpenRC menjalankan eudev, D-Bus, polkit dan layanan perangkat. [Aturan polkit](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/system/userdebug/10-orca.rules) memberi akun grafis izin terbatas untuk radio, profil jaringan sendiri dan sidik jari. Identitas mesin dibuat saat boot. Ketersediaan kontrol bergantung pada perangkat dan jawaban layanan.

Klien NTP menggunakan akun `ntp` tanpa login dengan kapabilitas pengaturan jam dan port istimewa. NTP standar ini belum menyediakan autentikasi waktu. Tanpa jaringan pada boot pertama, jam dapat meleset. Waktu PMIC yang tercetak pada log awal kernel tetap dapat menunjukkan tahun 1970 sebelum `swclock` berjalan.

SQE dan lisensinya mengikuti [ketentuan firmware](NOTICE.md#port-gpu-dan-phy-khaje). `ORCA_FIRMWARE_INPUTS` dapat menunjuk direktori cache berisi `a630_sqe.fw` dengan hash yang sama. Build tidak mengambil shader ZAP dari server. Mount firmware perangkat tidak mengubah `userdata`, tabel partisi atau isi slot lain.

### Presentasi Adreno dan buffer klien

Presenter mempertahankan mode panel 1080 × 2400. Alokasi penyimpanan meminta lebar 1088 piksel agar pitch linear memenuhi kelipatan 64 byte yang diperlukan Mesa Freedreno. Pitch serta ukuran hasil driver diperiksa sebelum dikonversi menjadi atribut EGL. Nilai pitch aktual dipakai untuk framebuffer KMS dan impor DMA-BUF. Konteks FD610 serta keberhasilan impor belum cukup untuk menyatakan frame pertama sudah dipresentasikan. Periksa penanda `first frame presented via DMA-BUF and simpledrm` dan ukur interval frame fisik.

Sesi Adreno memilih integrasi buffer klien `linux-dmabuf-v1` dari paket Qt terkunci. Pilihan hanya berlaku dalam subshell GPU. Jalur linuxfb mempertahankan buffer `wl_shm`. Konfigurasi compositor dan jalur pustaka grafis privat dibersihkan saat meluncurkan aplikasi eksternal. Perubahan ini belum membuktikan Firefox ARM64 dapat membuka halaman atau bahwa presentasi GPU sudah stabil pada Topaz.

### Pencarian firmware dengan batas waktu

Layanan mencari shader yang sudah ada pada modem FAT atau vendor Android di perangkat. Pemetaan vendor memakai tabel dm-linear baca saja yang berasal dari metadata super tervalidasi. Mount ext4 menonaktifkan pemulihan jurnal. Shader tetap diverifikasi oleh pemuat MDT terautentikasi.

Bundel alat privat tidak menyertakan aturan notifikasi device-mapper milik udev. Setiap pemanggilan `dmsetup` memakai `--noudevsync --noudevrules` dan node pemetaan dibuat melalui `mknodes`. Setiap alat dibatasi lima detik dengan eskalasi penghentian satu detik. Sesi memberi pencarian firmware keseluruhan 20 detik dengan eskalasi dua detik. Kegagalan dicatat dan sesi melanjutkan pemeriksaan renderer perangkat lunak.

Pembersihan melepas mount dan pemetaan milik layanan yang belum menghasilkan shader lengkap. Mount yang berhasil menyediakan shader tetap tersedia dalam mode baca saja selama sesi. Pemetaan yang sudah ada sebelum layanan dimulai dibiarkan utuh. USB tetap dapat melaporkan tahap pencarian ketika daemon dan pengendali berhasil berjalan. Batas waktu userspace tidak menjamin penghentian operasi kernel yang terjebak dalam keadaan tidak dapat diinterupsi.

### Radio dan aplikasi Wayland

[Layanan radio](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/system/userdebug/radio-firmware.sh) berjalan paralel dengan sesi grafis. Pencarian modem dibatasi 30 detik dan hanya membuka partisi modem pada UFS dalam mode `ro,nosuid,nodev,noexec`. Permintaan start dibatasi 45 detik, tanpa pengulangan atau reset otomatis. Layanan memeriksa binding, nama firmware, status offline, metadata MDT64 dan kelengkapan segmen sebelum meminta remoteproc mulai. Kernel mempertahankan autentikasi PAS. Hasil `running` hanya menyatakan remoteproc berjalan. SIM, QMI, jaringan dan fungsi RF memerlukan verifikasi tersendiri. Firmware Bluetooth serta data board WLAN yang cocok dengan unit belum tersedia sebagai input terverifikasi.

Socket Wayland berada di direktori runtime akun `orca` dengan mode 0700. Shell membatasi permukaan, fokus keyboard, pointer dan sentuh saat layar kunci aktif. Penguncian memutus seluruh klien untuk mencabut clipboard yang sudah ditawarkan. Firefox ditutup dan harus dibuka kembali setelah unlock. Pengaturan ini belum menyediakan pemulihan tab otomatis.

Shell dan aplikasi memakai UID yang sama. Akun tersebut masih memiliki akses langsung ke node layar dan input untuk backend perangkat. PIN membatasi antarmuka sesi dan belum memberikan isolasi penuh dari aplikasi yang bermusuhan. Pembersihan scanout fisik sesudah compositor berhenti mendadak belum diuji. Jangan menilai keamanan layar dari putusnya koneksi klien saja.

## Perakitan rootfs

Siapkan [rootfs Alpine](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/documentation/BUILD.md#rootfs-alpine) tervalidasi dan toolchain yang dikunci untuk profil host. Gunakan akun biasa, e2fsprogs dan direktori keluaran baru. [Perakit](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/scripts/build/topaz_userdebug.py) mengisi berkas ext4 berlabel `ORCA_DEBUG` dengan blok 4 KiB. Profil konsol memakai 512 MiB dan grafis memakai 2 GiB. Ukuran grafis menyediakan ruang untuk dependensi Wayland, Firefox serta setelan dan cache. Ukuran dipilih dari profil, dicatat dalam manifes dan diperiksa ulang pada superblock. Tidak ada perluasan otomatis atau perubahan tabel partisi. Nama partisi GPT dan label filesystem memiliki fungsi terpisah.

Untuk merakit lalu memeriksa image konsol, jalankan kedua perintah berikut.

```sh
python3 -B scripts/build/topaz_userdebug.py out/rootfs out/console/userdebug
python3 -B scripts/build/topaz_userdebug.py out/rootfs out/console/userdebug --verify
```

Untuk profil grafis, [perakit Qt](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/scripts/build/topaz_qt.py) mengompilasi silang klien, menguji plugin serta antarmuka ARM64 secara offscreen dan menyimpan bukti terpisah.

```sh
python3 -B scripts/build/topaz_qt.py out/rootfs out/graphical/userdebug out/graphical/qt
python3 -B scripts/build/topaz_qt.py out/rootfs out/graphical/userdebug out/graphical/qt --verify
```

## Build di GitHub Actions

Pilih [ORCA ARM64 Linux kernel](../.github/workflows/build-kernel.yml) pada cabang transisi `alpine` dengan `target=topaz` dan `image=true`. Pilih `qt=true` untuk sesi grafis atau `qt=false` untuk konsol. Push pada cabang tersebut dengan perubahan sumber yang sesuai dapat meminta satu build melalui penanda `[build-topaz-console]` atau `[build-topaz-qt]`. Pada `main`, [workflow native](../.github/workflows/native-platform.yml) membangun fondasi dari sumber dan belum menghasilkan pasangan instalasi Topaz grafis.

| Job | Hasil |
|---|---|
| `topaz-rootfs` | Rootfs dasar Alpine, pemeriksaan paket dan manifes. |
| `topaz-userdebug` | `rootfs/` dan `userdebug/` berisi input serta hasil perakitan ext4. Profil grafis menambahkan `qt/`. |
| `topaz-kernel` | Kernel, konfigurasi efektif, log dan manifes yang mencatat SHA-256 image ext4. |
| `topaz-boot` | `boot.img` tanpa tanda tangan, manifes dan checksum untuk pemeriksaan luring. |

## Verifikasi artefak

Gunakan sumber pada revisi yang sama. Cocokkan ukuran serta digest ZIP dengan metadata Actions. Ekstrak artefak `topaz-userdebug` ke `out/ci/`, artefak kernel ke `out/ci/kernel/` dan kontainer ke `out/ci/boot/`. Jalankan perintah berikut untuk Qt. Untuk konsol, hilangkan `--qt-evidence out/ci/qt`.

```sh
python3 -B scripts/build/topaz_kernel.py out/ci/rootfs out/ci/userdebug out/ci/kernel --verify --qt-evidence out/ci/qt --check-bundle out/ci/boot
```

Pemeriksa mencocokkan revisi, run, percobaan, `SHA256SUMS` dan `userdata_sha256`. Pemeriksaan ext4 memakai `e2fsck -fn` serta `debugfs` untuk memeriksa rilis, init, layanan dan izin. Pemeriksaan kontainer mencakup header, isi Image, padding dan batas memori ABL. Untuk melanjutkan ke perangkat, ikuti [prasyarat pengujian fisik](RELEASE.md#prasyarat-uji-fisik) dan [kriteria penerimaan UFS](TESTING.md#rootfs-topaz-pada-ufs).

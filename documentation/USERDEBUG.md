# Topaz userdebug

Profil pengembangan Redmi Note 12 4G NFC ini menjalankan Linux `7.3.11-orca` dengan Alpine ARM64 di UFS internal. Image ext4 konsol dan Qt telah [diperiksa pada host](INTEGRATION.md#topaz-userdebug-pada-ufs). Boot dari UFS dan persistensi di perangkat berstatus `NOT_TESTED`.

**Risiko kehilangan data.** Kedua slot Android memakai partisi `userdata` yang sama. Menulis `userdata.ext4` menggantikan data Android maupun profil ORCA yang sudah ada. Menghapus `userdata` setelah pemasangan akan menghilangkan rootfs. Artefak ini belum siap untuk instalasi. Perakitan dan pemeriksaan di bawah hanya bekerja pada berkas biasa.

## Rantai boot

1. [Kontainer v4](BOOT.md#format-boot-topaz) memuat Image ARM64. Bootloader menyediakan DTB. Ramdisk generik hanya berisi penutup CPIO. [Konfigurasi kernel](../build/kernel/topaz-userdebug.config) menonaktifkan `BLK_DEV_INITRD` dan membangun driver UFS, SCSI, GPT serta ext4 langsung ke dalam kernel.
2. [Adaptor perangkat](TOPAZ.md#penyimpanan-ufs-dan-regulator) memeriksa sambungan UFS sebelum menyesuaikan binding DTB firmware. Kernel mencari `root=PARTLABEL=userdata` dengan `rootwait=30` lalu memasang ext4 dalam mode baca saja. Jika partisi tidak ditemukan atau sistem berkas rusak, proses boot dapat berhenti sebelum PID 1 berjalan.
3. [Program init](../system/userdebug/init.sh) memeriksa arsitektur, rilis kernel dan profil. Entri root dalam `/proc/self/mountinfo` menentukan nomor perangkat blok. Nomor itu harus menunjuk ke partisi `userdata` pada pengendali UFS `0x04804000` di sysfs. Setelah cocok, init memasang ulang root dengan `rw,nosuid,nodev` dan menjalankan BusyBox init. Jika pemeriksaan gagal, init mencetak tahap terakhir dan berhenti tanpa membuka shell.
4. [OpenRC](../system/init/inittab) menjalankan `sysinit`, `boot` dan `default`. [Skrip sesi](../system/userdebug/topaz-session.sh) memeriksa Khaje ID 518, ID board Topaz dan sambungan ST21. [Diagnostik USB ORCA](TESTING.md#log-usb-topaz) tersedia setelah layanan dimulai dan pengendali USB terikat. Kegagalan sebelum mount memerlukan log konsol awal.
5. Profil grafis menjalankan Qt Quick dengan akun `nobody`. Direktori `/home/orca` menyimpan berkas dan konfigurasi. Direktori `/run/orca` menampung log serta data sementara. [Kunci layar](SECURITY.md#kunci-layar) belum menyediakan enkripsi disk.

## Perakitan rootfs

Siapkan [rootfs Alpine](BUILD.md#rootfs-alpine) tervalidasi dan toolchain yang dikunci untuk profil host. Gunakan akun biasa, e2fsprogs dan direktori keluaran baru. [Perakit](../scripts/build/topaz_userdebug.py) mengisi berkas ext4 512 MiB berlabel `ORCA_DEBUG` dengan blok 4 KiB. Ukuran ini tetap dan tidak diperluas otomatis. Nama partisi GPT dan label filesystem memiliki fungsi terpisah.

Untuk merakit lalu memeriksa image konsol, jalankan kedua perintah berikut.

```sh
python3 -B scripts/build/topaz_userdebug.py out/rootfs out/console/userdebug
python3 -B scripts/build/topaz_userdebug.py out/rootfs out/console/userdebug --verify
```

Untuk profil grafis, [perakit Qt](../scripts/build/topaz_qt.py) mengompilasi silang klien, menguji plugin serta antarmuka ARM64 secara offscreen dan menyimpan bukti terpisah.

```sh
python3 -B scripts/build/topaz_qt.py out/rootfs out/graphical/userdebug out/graphical/qt
python3 -B scripts/build/topaz_qt.py out/rootfs out/graphical/userdebug out/graphical/qt --verify
```

## Build di GitHub Actions

Pilih [ORCA ARM64 Linux kernel](../.github/workflows/build-kernel.yml) pada `main` dengan `target=topaz` dan `image=true`. Pilih `qt=true` untuk Beranda atau `qt=false` untuk konsol. Push dengan perubahan sumber yang sesuai dapat meminta satu build melalui penanda `[build-topaz-console]` atau `[build-topaz-qt]`. Tanpa penanda, push biasa hanya memerlukan validasi ringan.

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

# Userland native Topaz

Cabang `userland` menyiapkan sesi Linux mandiri di Redmi Note 12 4G NFC. Sasaran boot satu sesi adalah pemuatan Image ORCA dari bootloader Xiaomi. Kernel membawa rootfs Alpine dalam RAM. Android tidak menjalankan proses atau driver untuk sesi ini. Perubahan berkas, PIN dan setelan hilang saat sesi berakhir.

**Status per 30 Desember 2026.** Implementasi `IN_PROGRESS`. [Run 52667701699](INTEGRATION.md#build-gpio-dan-konsol-usb) mencapai antarmuka interaktif dengan sentuhan dasar berfungsi setelah perbaikan pemindaian GPIO. Verifikasi `PHYSICAL_DEVICE_TESTED` berdasarkan observasi perangkat. Respons antarmuka masih lambat. Multitouch dan interval frame fisik belum diukur. Port CDC ACM belum muncul pada pemantauan host selama 300 detik. Periferal lain belum terverifikasi. Riwayat pengujian mencakup bootloop, penghapusan userdata dan penulisan kedua partisi boot. Cadangan boot Android belum tersedia. Arsip CPIO tetap menjadi masukan Kbuild. Belum tersedia image rilis perangkat. [Klien X11](USERLAND_X11.md) hanya untuk uji aplikasi di Android.

## Rantai boot

1. Bootloader memuat kontainer kernel dari partisi boot aktif dan meneruskan device tree yang cocok. [Format Topaz](BOOT.md#format-boot-topaz) memakai header v4 dengan halaman 4096 byte. Jalur boot sementara tetap eksperimental dan pernah menghasilkan bootloop.
2. Linux `7.3.11-orca` menggunakan halaman ARM64 4 KiB. [Konfigurasi sesi](../build/kernel/topaz-userland.config) menetapkan `rdinit=/init` dan `console=tty0`. `CONFIG_CMDLINE_FORCE` menetapkan argumen kernel. `CONFIG_INITRAMFS_FORCE` membatasi pembongkaran rootfs ke arsip internal. Lapisan blok, MMC, MTD, modul, pstore dan akses `/dev/mem` dinonaktifkan.
3. BusyBox menjalankan PID 1. [OpenRC](../system/init/inittab) menyiapkan `sysinit`, `boot` dan `default`. [Skrip sesi](../system/userland/topaz-session.sh) memeriksa rilis kernel, layanan, Khaje 518, ID board `0x30022 0`, satu ST21 pada SE4 di `0x08` dan konfigurasi penyimpanan. Log masuk ke konsol dan `/run/orca/boot.log`. Pemeriksaan hanya membatasi sesi setelah Linux dan PID 1 berjalan.
4. Profil konsol mencatat diagnostik tanpa membuka shell interaktif. Profil Qt menunggu hingga 15 detik untuk `/dev/fb0`, `/dev/tty1` dan satu input pada I²C SE2 di `0x38`. Sesi memerlukan framebuffer 1080 × 2400, memakai skala 3 dan menjalankan Qt sebagai `nobody` dengan `no-new-privs`. Sumber sentuhan dibatasi ke driver `topaz-fts` dan `edt_ft5x06`. Tanpa perangkat sentuh yang cocok, sesi menampilkan status TLMM, GCC, wrapper QUP serta SE2. Penemuan tombol PMIC diulang dalam waktu tunggu yang sama agar probe terlambat tidak terlewat. Pemilihan DRM dumb buffer dan pemulihan fbdev dijelaskan dalam [jalur presentasi layar](TOPAZ.md#presentasi-layar-sesi-ram). Dua perangkat yang cocok menghentikan sesi. Data sesi berada di `/run/orca/session`.
5. Profil diagnostik menyiapkan [USB2 CDC ACM](TOPAZ.md#diagnostik-usb) untuk protokol ORCA dan snapshot berkala di latar belakang. `orca-debug` meminta status, log teknis, frame atau input melalui daftar perintah tetap. Konsol kernel USB dinonaktifkan. Shell, akses penyimpanan dan layanan ADB tidak disediakan. Dukungan USB fisik masih memerlukan pengujian.

[Referensi komunitas](https://api.github.com/repositories/1432508741/contents/README.md?ref=8a54c9a06534babd1dd412140feada41af6400f5) pada revisi `8a54c9a06534` melaporkan bahwa ABL mengabaikan ramdisk generik v4 saat boot sementara. [Pemuat referensi](https://api.github.com/repositories/1432508741/contents/shim/loader.c?ref=8a54c9a06534babd1dd412140feada41af6400f5) mencari muatan di dalam Image. Prosedur instalasi referensi memakai HFS+ pada `userdata` dan menghapus data Android. Tata letak pemuatan ABL unit uji ORCA masih perlu diperiksa. ORCA memakai mekanisme [initramfs bawaan Linux](https://github.com/gregkh/linux/blob/5e357b17c0c27529e0b1b9f1cf9abac3050b4d6f/usr/Kconfig) dan [pembongkaran saat boot](https://github.com/gregkh/linux/blob/5e357b17c0c27529e0b1b9f1cf9abac3050b4d6f/init/initramfs.c#L724-L729). Profil ini tidak memasang rootfs pada `userdata`. Kegagalan boot sementara dapat mengubah metadata slot melalui bootloader, sebagaimana teramati pada percobaan pertama.

## Perakitan lokal

Siapkan [rootfs Alpine](BUILD.md#rootfs-alpine) tervalidasi. Jalankan [perakit](../scripts/build/topaz_userland.py) sebagai pengguna biasa dengan direktori keluaran baru. Python memerlukan dukungan `lzma`. Gunakan `--verify` untuk memeriksa keluaran yang sudah ada.

```sh
python3 -B scripts/build/topaz_userland.py out/rootfs out/topaz-userland
python3 -B scripts/build/topaz_userland.py out/rootfs out/topaz-userland --verify
```

[Perakit Qt](../scripts/build/topaz_qt.py) mengompilasi klien lewat Clang dan LLD, memakai `moc` dan `rcc` dari paket Alpine ARM64 yang dikunci serta menyiapkan tujuh skenario menggunakan QEMU user. Hasil setiap run dicatat terpisah. Contoh berikut memakai profil toolchain lokal yang tercatat dalam [manifes](../build/toolchain/arm64-musl.json). Runner memakai profil bawaan `ubuntu-24.04`.

```sh
TMPDIR=/var/tmp python3 -B scripts/build/topaz_qt.py out/rootfs out/topaz-qt/userland out/topaz-qt/qt --profile arch
python3 -B scripts/build/topaz_qt.py out/rootfs out/topaz-qt/userland out/topaz-qt/qt --verify
```

Tambahkan `--base-inputs DIR --packages DIR` untuk memakai cache luring. Opsi `--shell DIR` pada perakit userland tetap tersedia untuk [profil aplikasi ARM64](SHELL.md#profil-aplikasi-arm64) yang telah diuji terhadap rootfs yang sama. Sesi grafis memilih dependensi shell, plugin linuxfb, evdev, SVG, font dan impor QML. Peramban, kamera, runtime Android dan layanan radio berada di luar arsip ini.

Direktori initramfs berisi `orca-topaz.cpio.xz`, `topaz-userland.config`, `manifest.json` dan `SHA256SUMS`. Kbuild membaca arsip dari akar direktori keluaran `O=`. Gunakan `--kernel-config PATH` untuk memeriksa konfigurasi efektif setelah `alldefconfig`. Konfigurasi pengujian driver Topaz mengaktifkan UFS dan MMC sehingga ditolak.

Pengemasan memakai filter ARM64 BCJ dan LZMA2 preset 6, dictionary 64 MiB, `lc=2`, `lp=2`, `pb=2` serta CRC32. [Manifes encoder](../build/toolchain/xz.json) mengunci XZ dan liblzma 5.4.5 dari paket Ubuntu AMD64 dengan checksum masing-masing. Paket diekstrak ke direktori sementara tanpa instalasi host. Satu berkas CPIO sementara menampung paling banyak 512 MiB sebelum kompresi. Verifikasi membandingkan ukuran dan SHA-256 CPIO sebelum serta setelah dekompresi, memeriksa header filter dan menolak data terpotong, rusak atau tambahan. Isi aplikasi dan dependensinya tetap dipaketkan.

Dictionary decoder memerlukan 64 MiB selama pembongkaran initramfs. Angka ini menambah 32 MiB ruang kerja dibanding profil kompresi sebelumnya. Batas memori Image 87.547.904 byte tetap berlaku dan menghitung ukuran kernel dari header ARM64, termasuk BSS. Kecocokan tata letak RAM firmware unit tetap memerlukan pengujian fisik.

Konfigurasi efektif mensyaratkan `XZ_DEC_ARM64=y`. Sebelum Kbuild, pengujian native menjalankan decoder XZ dari sumber Linux yang dikunci pada arsip sebenarnya. Ukuran dan SHA-256 hasilnya harus sama dengan pembacaan liblzma. Pemeriksaan ini menguji kompatibilitas kompresi. Keberhasilan boot tetap memerlukan Image lengkap yang lolos batas memori ABL serta pengujian perangkat.

## Build di GitHub Actions

Pilih [ORCA ARM64 Linux kernel](../.github/workflows/build-kernel.yml) pada cabang `userland` dengan `target=topaz` dan `image=true`. Gunakan `qt=false` untuk build diagnosis setelah kegagalan fisik pertama. Opsi `qt=true` tetap tersedia untuk perakitan grafis, dengan pemeriksaan tambahan terhadap [ruang pemuatan ABL](BOOT.md#ruang-pemuatan-kernel). Paket Qt pertama melewati batas konservatif tersebut. Opsi `image=false` hanya menguji kompilasi port.

| Job | Hasil dan pemeriksaan |
|---|---|
| `topaz-rootfs` | Merakit Alpine dua kali dan membandingkan hasil. |
| `topaz-userland` | Merakit initramfs. Pada profil grafis, simpan log pengujian Qt ARM64 offscreen. |
| `topaz-kernel` | Menguji parser handoff DT dengan libfdt, mengompilasi DTB, adaptor framebuffer, FTS, GENI dan simpledrm, lalu memeriksa konfigurasi, ukuran memori kernel dan satu salinan arsip terpilih. |
| `topaz-boot` | Memeriksa ulang artefak dari revisi, run dan percobaan yang sama, lalu mengemas `boot.img` v4 tanpa tanda tangan, manifes dan checksum. |

[Kontainer v4](../scripts/build/topaz_kernel.py) memakai [header AOSP](https://android.googlesource.com/platform/system/tools/mkbootimg/+/808ecd09666ffe0ff5800f02af693abce56eb395/include/bootimg/bootimg.h) dan ramdisk generik berisi penutup CPIO saja. Batas 128 MiB cocok dengan pemeriksaan Fastboot unit Topaz. DTB disediakan terpisah oleh rantai boot. DTB uji tetap di lingkungan kompilasi. Kontainer berstatus eksperimental dengan hasil fisik yang dicatat terpisah untuk setiap revisi.

Push pada cabang `userland` dapat meminta satu build dengan penanda `[build-topaz-console]` atau `[build-topaz-qt]` pada pesan commit dan perubahan jalur sumber yang dipantau workflow. Pilih tepat satu penanda. Perakit memeriksa event, cabang, revisi serta kecocokan profil dengan payload. Push tanpa penanda atau dengan kedua penanda tidak menjalankan build kernel. Pemicu ini mendukung kunci deploy SSH tanpa token API Actions. Permintaan build melalui push berikutnya membatalkan build yang masih berjalan dalam grup workflow kernel agar hanya revisi terbaru yang diselesaikan.

Retensi satu hari. Ekstrak `topaz-qt-<run>-<attempt>` ke `out/ci`, `topaz-kernel-<run>-<attempt>` ke `out/ci/kernel` dan `topaz-boot-qt-unsigned-<run>-<attempt>` ke `out/ci/boot`. Jalankan pemeriksaan pada revisi pembuatnya. Untuk konsol, ganti `qt` dengan `console` pada nama artefak dan hilangkan `--qt-evidence out/ci/qt`.

```sh
python3 -B scripts/build/topaz_kernel.py out/ci/rootfs out/ci/userland out/ci/kernel --verify --qt-evidence out/ci/qt --check-bundle out/ci/boot
```

[Build grafis pada revisi `15f65cb`](INTEGRATION.md#kernel-topaz-dengan-qt-29-desember-2026) lulus keempat job. [Build konsol sebelumnya](INTEGRATION.md#kernel-konsol-topaz-29-desember-2026) hanya menghasilkan dua artefak dengan skema manifes revisi `d597d57`.

## Hasil pengujian lokal

| Profil | Ukuran XZ | SHA-256 initramfs |
|---|---:|---|
| Konsol, 22 paket Alpine | 3.663.148 byte | `fec4bc4d683c1949a2f90677501952ad0db08018b5ce51986ba085ad5d456089` |
| Qt 6.12.1, `qt-arm64-9ffa4471df18` | 85.725.488 byte | `46b131851c3cc841e6e85ecccd2dc4a4efde03914ba90b3a872d676b87d0c5a3` |

- Kbuild dan LLVM 23.1.7 menghasilkan `usr/initramfs_data.o` ARM64 untuk setiap arsip. Section `.init.ramfs` cocok byte demi byte dengan masukan. Objek `topaz-fts`, GENI I²C dan simpledrm lulus verifikasi ARM64 pada konfigurasi RAM. Pemeriksaan checksum pertama pada profil Qt dimulai sebelum penyalinan selesai dan gagal. Setelah proses perakitan berakhir, pemeriksaan ulang SHA-256, integritas XZ dan perbandingan byte lulus.
- Qt Test melalui QEMU user mencatat enam hasil lulus, termasuk inisialisasi dan pembersihan. Empat skenario mencakup Beranda tanpa terminal, informasi perangkat, gestur dan panel sistem. Plugin linuxfb dan evdev lulus pemeriksaan dependensi. Rendering memakai CPU.
- Pada QEMU `virt` dengan kernel pembanding ORCA, arsip konsol eksternal mencapai OpenRC `default`. Pengujian pertama terhenti saat pembaca log memotong pesan. Uji ulang membaca pesan utuh dan mengonfirmasi penolakan device tree virtual sebelum pemberian akses grafis.
- Pembaca `unpack_bootimg.py` AOSP revisi `808ecd09666f` memulihkan Image konsol dari kontainer v4 yang dirakit lokal menggunakan [hasil CI sebelumnya](INTEGRATION.md#kernel-konsol-topaz-29-desember-2026).

[Image konsol dari GitHub Actions](INTEGRATION.md#kernel-konsol-topaz-29-desember-2026) lulus verifikasi lokal. [Pemeriksaan Fastboot 29 Desember 2026](BOOT.md#batas-pengujian-fisik) mengonfirmasi bootloader unlocked dan kedua partisi boot berukuran 128 MiB, meskipun properti Android melaporkan locked. Percobaan berikutnya dengan paket Qt menghasilkan bootloop dan perubahan status slot. Pada percobaan tersebut Android kembali berjalan setelah pemulihan slot semula. Boot kernel ORCA belum terkonfirmasi pada tahap itu. DT aktif dan framebuffer tidak dapat dibaca melalui ADB shell biasa. Pengujian berikutnya mencapai Beranda sebagaimana dicatat pada status terkini. Sentuhan dan periferal masih memerlukan verifikasi. DTB probe tidak memuat peta memori fisik yang tervalidasi. [Ketentuan uji fisik](RELEASE.md#prasyarat-uji-fisik) tetap berlaku.

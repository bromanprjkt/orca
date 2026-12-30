# Keputusan arsitektur

Catatan ini memuat keputusan teknis dengan pembaruan sampai 30 Desember 2026. Setiap keputusan berlaku pada lingkup yang disebutkan. [Status pengembangan](ROADMAP.md) mencatat implementasi dan hasil verifikasinya.

## D1. Varian perangkat

Target port adalah Redmi Note 12 4G NFC `topaz`, Khaje ID 518. [Inventaris Android](HARDWARE.md) mencocokkan model, SKU, properti boot dan pengendali ST21 pada SE4 di `0x08`. Nama vendor `tapas` dapat muncul pada unit tersebut. Profil kompilasi menggunakan kandidat `topaz-sm5602`. Pemilihan overlay fisik menunggu bukti panel, board aktif, RAM dan area cadangan.

## D2. Kernel

Gunakan [Linux 7.3.11](../build/kernel/linux.json) dengan konfigurasi serta patch ORCA. Semua profil menghasilkan identitas rilis `7.3.11-orca`. Profil `virt` menyediakan Image untuk QEMU. Profil `topaz` menguji port sumber GPL terpilih. Profil `topaz-userdebug` memakai sumber dan rangkaian patch Topaz yang sama dengan konfigurasi boot tersendiri. Kernel Xiaomi, CodeLinaro, Google dan Zepharo 5.15 menjadi [referensi pembandingan](TOPAZ.md). Modul biner dari kernel Android tidak masuk ke profil ORCA.

## D3. Sistem dasar

Rakit [Alpine ARM64](ALPINE_PACKAGES.md) dari paket terkunci dengan musl, BusyBox init, OpenRC dan apk. Minirootfs standar tidak menyertakan OpenRC. Susunan layanan eksplisit memungkinkan pemeriksaan runlevel dan dependensi sebelum boot. Profil [Topaz userdebug](USERDEBUG.md) menempatkan rootfs ext4 pada partisi GPT `userdata` di UFS internal. Kernel memasangnya langsung dalam mode baca saja. PID 1 memeriksa asal perangkat sebelum meminta akses tulis. Partisi berlaku untuk kedua slot Android. Penggantian isinya menghapus data Android.

## D4. Grafis

Gunakan Qt Quick sebagai klien. [Uji grafis](SHELL.md) mencakup linuxfb di QEMU dan Wayland dengan Weston. Tunda pemilihan [compositor produksi](ARCHITECTURE.md#pemilihan-compositor) hingga akses DRM/KMS, input, lisensi, daya dan resume dapat dinilai pada perangkat.

Profil grafis Topaz mempertahankan handoff framebuffer ABL pada 1080 × 2400 dengan rasterisasi Qt melalui CPU. Unit uji memakai panel IPS pengganti. Port GPU memakai jalur DRM MSM dan Mesa Freedreno sebagai kandidat yang sudah tercantum dalam arsitektur. Dukungan keluarga Adreno 610 belum menetapkan kecocokan PLL, speedbin atau rail Khaje. Port GPUCC dikompilasi terpisah sebelum integrasi runtime. Pemilihan compositor produksi dan konfigurasi panel tetap terbuka.

## D5. Aplikasi Android

Pertahankan boot dan aplikasi native tanpa ketergantungan pada container. Integrasi [Waydroid](ANDROID.md) menunggu dukungan namespace, transaksi Binder, isolasi layanan dan pasangan image dengan asal serta izin yang jelas. Nilai tiap aplikasi menurut versi dan fungsi yang diuji.

## D6. Infrastruktur build

Gunakan [GitHub Actions](BUILD.md) pada runner standar x86_64 untuk kompilasi silang ARM64. Validasi ringan berjalan otomatis. Pekerjaan besar berjalan manual dengan batas waktu dan retensi terpisah. Verifikasi ulang manifes dan checksum setelah transfer. Pisahkan bukti kompilasi, hasil emulasi dan persetujuan [rilis](RELEASE.md).

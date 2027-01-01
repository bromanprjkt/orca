# Keputusan arsitektur

Catatan ini memuat keputusan teknis dengan pembaruan sampai 1 Januari 2027. Setiap keputusan berlaku pada lingkup yang disebutkan. [Status pengembangan](ROADMAP.md) mencatat implementasi dan hasil verifikasinya.

## D1. Varian perangkat

Target port adalah Redmi Note 12 4G NFC `topaz`, Khaje ID 518. [Inventaris Android](HARDWARE.md) mencocokkan model, SKU, properti boot dan pengendali ST21 pada SE4 di `0x08`. Nama vendor `tapas` dapat muncul pada unit tersebut. Profil kompilasi menggunakan kandidat `topaz-sm5602`. Pemilihan overlay fisik menunggu bukti panel, board aktif, RAM dan area cadangan.

## D2. Kernel

Gunakan [Linux 7.3.11](../build/kernel/linux.json) dengan konfigurasi serta patch ORCA. Semua profil menghasilkan identitas rilis `7.3.11-orca`. Profil `virt` menyediakan Image untuk QEMU. Profil `topaz` menguji port sumber GPL terpilih. Profil `topaz-userdebug` memakai sumber dan rangkaian patch Topaz yang sama dengan konfigurasi boot tersendiri. Kernel Xiaomi, CodeLinaro, Google dan Zepharo 5.15 menjadi [referensi pembandingan](TOPAZ.md). Modul biner dari kernel Android tidak masuk ke profil ORCA.

## D3. Sistem dasar

Rakit [Alpine ARM64](ALPINE_PACKAGES.md) dari paket terkunci dengan musl, BusyBox init, OpenRC dan apk. Minirootfs standar tidak menyertakan OpenRC. Susunan layanan eksplisit memungkinkan pemeriksaan runlevel dan dependensi sebelum boot. Profil [Topaz userdebug](USERDEBUG.md) menempatkan rootfs ext4 pada partisi GPT `userdata` di UFS internal. Kernel memasangnya langsung dalam mode baca saja. PID 1 memeriksa asal perangkat sebelum meminta akses tulis. Partisi berlaku untuk kedua slot Android. Penggantian isinya menghapus data Android.

## D4. Grafis

Sesi `userdebug` diarahkan ke Wayland untuk menjalankan shell dan aplikasi Linux dalam proses terpisah. Qt Quick tetap menjadi antarmuka ORCA. Implementasi compositor memakai API publik Qt Wayland Compositor dan XDG Shell di dalam proses shell yang menguasai layar. Penguncian harus menahan tampilan serta input seluruh klien dan berlaku sebelum aplikasi dapat terlihat setelah boot. Kegagalan compositor harus memutus klien. Pengujian lintas proses masih diperlukan sebelum sesi dinyatakan terintegrasi.

Weston tetap dipakai pada pengujian Wayland yang sudah ada. Pemilihan ini tidak bergantung pada protokol penguncian privat desktop-shell Weston. Modul Qt Wayland Compositor memiliki ketentuan GPLv3 atau lisensi komersial yang dicatat pada [ketentuan komponen](NOTICE.md). Lisensi umum ORCA dan kesiapan distribusi belum ditetapkan.

Topaz mempertahankan framebuffer ABL 1080 × 2400 pada panel IPS pengganti. Backend tampilan compositor dapat memakai EGLFS melalui DRM MSM dan Mesa Freedreno, dengan simpledrm untuk presentasi. Jalur perangkat lunak tetap memerlukan pengujian pemetaan buffer aplikasi. Identitas server Wayland, backend layar dan renderer dilaporkan terpisah. Penerimaan compositor produksi menunggu pengujian DRM/KMS, input, lisensi, penguncian, daya dan resume pada perangkat.

## D5. Aplikasi Android

Pertahankan boot dan aplikasi native tanpa ketergantungan pada container. Integrasi [Waydroid](ANDROID.md) menunggu dukungan namespace, transaksi Binder, isolasi layanan dan pasangan image dengan asal serta izin yang jelas. Nilai tiap aplikasi menurut versi dan fungsi yang diuji.

## D6. Infrastruktur build

Gunakan [GitHub Actions](BUILD.md) pada runner standar x86_64 untuk kompilasi silang ARM64. Validasi ringan berjalan otomatis. Pekerjaan besar berjalan manual dengan batas waktu dan retensi terpisah. Verifikasi ulang manifes dan checksum setelah transfer. Pisahkan bukti kompilasi, hasil emulasi dan persetujuan [rilis](RELEASE.md).

## D7. Tanda tangan metadata lab

Gunakan ML-DSA-87 melalui OpenSSL resmi yang mendukung ML-DSA, dengan metadata skema 2 dan konteks tetap `ORCA-lab-rootfs-v2`. Pemeriksa mengikat algoritme, target, nomor urut, ukuran dan digest artefak. Kunci publik diperiksa sebagai SubjectPublicKeyInfo ML-DSA-87 dengan sidik jari PEM yang diberikan melalui jalur tepercaya. Kunci lama serta skema lain ditolak tanpa jalur cadangan. Pengujian memakai kunci sementara dalam memori.

Alat native Linux x86_64 dapat disiapkan secara privat dari paket Alpine resmi yang versi, lisensi, asal dan checksum-nya dikunci. Kebijakan ini berlaku pada validasi metadata lab `virt-aarch64`. Integrasi pembaruan produksi, penyimpanan urutan tepercaya, penandatanganan boot Topaz dan pengelolaan kunci rilis tetap memerlukan implementasi serta pengujian tersendiri.

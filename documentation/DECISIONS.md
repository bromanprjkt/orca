# Keputusan arsitektur

Catatan ini memuat keputusan teknis dengan pembaruan sampai 1 Januari 2027. Setiap keputusan berlaku pada lingkup yang disebutkan. [Status pengembangan](ROADMAP.md) mencatat implementasi dan hasil verifikasinya.

## D1. Varian perangkat

Target port adalah Redmi Note 12 4G NFC `topaz`, Khaje ID 518. [Inventaris Android](HARDWARE.md) mencocokkan model, SKU, properti boot dan pengendali ST21 pada SE4 di `0x08`. Nama vendor `tapas` dapat muncul pada unit tersebut. Profil kompilasi menggunakan kandidat `topaz-sm5602`. Pemilihan overlay fisik menunggu bukti panel, board aktif, RAM dan area cadangan.

## D2. Kernel

Gunakan [Linux 7.3.11](../build/kernel/linux.json) dengan konfigurasi serta patch ORCA. Semua profil menghasilkan identitas rilis `7.3.11-orca`. Profil `virt` menyediakan Image untuk QEMU. Profil `topaz` menguji port sumber GPL terpilih. Profil `topaz-userdebug` memakai sumber dan rangkaian patch Topaz yang sama dengan konfigurasi boot tersendiri. Kernel Xiaomi, CodeLinaro, Google dan Zepharo 5.15 menjadi [referensi pembandingan](TOPAZ.md). Modul biner dari kernel Android tidak masuk ke profil ORCA.

## D3. Sistem dasar

Sistem dasar target dirakit dari sumber dengan resep dan inventaris ORCA. OpenRC dipertahankan sebagai pengelola layanan awal. musl, BusyBox dan komponen upstream lain tetap dapat dipakai dengan sumber serta lisensi yang dicatat. Cabang `alpine` mempertahankan implementasi Alpine, sedangkan `main` mengembangkan migrasi independen menurut [D8](#d8-platform-independen). Resep profil sumber konsol dan pemeriksaan konfigurasi tersedia. Kompilasi penuh serta boot masih diperlukan. Paragraf berikut menjelaskan kontrak transisi yang masih dipakai.

Rakit [Alpine ARM64](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/documentation/ALPINE_PACKAGES.md) dari paket terkunci dengan musl, BusyBox init, OpenRC dan apk. Minirootfs standar tidak menyertakan OpenRC. Susunan layanan eksplisit memungkinkan pemeriksaan runlevel dan dependensi sebelum boot. Profil [Topaz userdebug](USERDEBUG.md) menempatkan rootfs ext4 pada partisi GPT `userdata` di UFS internal. Kernel memasangnya langsung dalam mode baca saja. PID 1 memeriksa asal perangkat sebelum meminta akses tulis. Partisi berlaku untuk kedua slot Android. Penggantian isinya menghapus data Android.

## D4. Grafis

Target grafis adalah ORCA Graphics, compositor dan ORCA UI Toolkit dengan API native ORCA. Wayland/XWayland menjadi lapisan kompatibilitas Linux opsional. Implementasi `userdebug` saat ini memakai Qt Quick serta API publik Qt Wayland Compositor dan XDG Shell di dalam proses shell. Ini merupakan jalur transisi dan belum memenuhi target compositor serta toolkit independen. Penguncian harus menahan tampilan serta input seluruh klien dan berlaku sebelum aplikasi dapat terlihat setelah boot. Kegagalan compositor harus memutus klien. Pengujian lintas proses masih diperlukan sebelum sesi dinyatakan terintegrasi.

Aplikasi eksternal memakai seluruh area kerja di antara status sistem dan gestur bawah. Compositor meminta jendela maximized serta dekorasi server, tanpa menggambar bingkai, tombol jendela atau toolbar navigasi tambahan. Firefox mempertahankan antarmuka browsernya sendiri. Beranda dan aplikasi terbaru diakses melalui gestur ORCA. Papan ketik muncul ketika klien mengaktifkan text-input-v3 dan mengirim masukan langsung ke klien. Aplikasi desktop yang meminta lebar minimum lebih besar dipetakan utuh ke area kerja. Pemetaan ini belum mengubah antarmuka desktop Firefox menjadi antarmuka ponsel.

XWayland direncanakan sebagai lapisan kompatibilitas untuk aplikasi X11. Aplikasi Linux dengan dukungan Wayland memakai koneksi Wayland. Compositor Qt yang dikunci belum menyediakan integrasi XWM pada ORCA, sehingga pemasangan executable XWayland saja belum menjadi dukungan aplikasi X11. Integrasi jendela, fokus, clipboard, penguncian dan siklus proses perlu diterapkan serta diuji sebelum XWayland diaktifkan. Jalur ini belum diimplementasikan dan tidak menjadi prasyarat Firefox Wayland.

Weston tetap dipakai pada pengujian Wayland yang sudah ada. Pemilihan ini tidak bergantung pada protokol penguncian privat desktop-shell Weston. Modul Qt Wayland Compositor memiliki ketentuan GPLv3 atau lisensi komersial yang dicatat pada [ketentuan komponen](NOTICE.md). Lisensi umum ORCA dan kesiapan distribusi belum ditetapkan.

Topaz mempertahankan framebuffer ABL 1080 × 2400 pada panel IPS pengganti. Backend tampilan compositor dapat memakai EGLFS melalui DRM MSM dan Mesa Freedreno, dengan simpledrm untuk presentasi. Jalur perangkat lunak tetap memerlukan pengujian pemetaan buffer aplikasi. Identitas server Wayland, backend layar dan renderer dilaporkan terpisah. Penerimaan compositor produksi menunggu pengujian DRM/KMS, input, lisensi, penguncian, daya dan resume pada perangkat.

## D5. Aplikasi Android

Pertahankan boot dan aplikasi native tanpa ketergantungan pada container. Integrasi [Waydroid](ANDROID.md) menunggu dukungan namespace, transaksi Binder, isolasi layanan dan pasangan image dengan asal serta izin yang jelas. Nilai tiap aplikasi menurut versi dan fungsi yang diuji.

## D6. Infrastruktur build

Gunakan [GitHub Actions](BUILD.md) pada runner standar x86_64 untuk kompilasi silang ARM64. Validasi ringan berjalan otomatis. Pekerjaan besar berjalan manual dengan batas waktu dan retensi terpisah. Verifikasi ulang manifes dan checksum setelah transfer. Pisahkan bukti kompilasi, hasil emulasi dan persetujuan [rilis](RELEASE.md).

## D7. Tanda tangan metadata lab

Gunakan ML-DSA-87 melalui OpenSSL resmi yang mendukung ML-DSA, dengan metadata skema 2 dan konteks tetap `ORCA-lab-rootfs-v2`. Pemeriksa mengikat algoritme, target, nomor urut, ukuran dan digest artefak. Kunci publik diperiksa sebagai SubjectPublicKeyInfo ML-DSA-87 dengan sidik jari PEM yang diberikan melalui jalur tepercaya. Kunci lama serta skema lain ditolak tanpa jalur cadangan. Pengujian memakai kunci sementara dalam memori.

Alat native Linux x86_64 dapat disiapkan secara privat dari paket Alpine resmi yang versi, lisensi, asal dan checksum-nya dikunci. Kebijakan ini berlaku pada validasi metadata lab `virt-aarch64`. Integrasi pembaruan produksi, penyimpanan urutan tepercaya, penandatanganan boot Topaz dan pengelolaan kunci rilis tetap memerlukan implementasi serta pengujian tersendiri.

## D8. Platform independen

Arahan produk 1 Januari 2027 menetapkan ORCA sebagai sistem operasi independen berbasis Linux dengan enam lapisan Kernel, Core, Framework, UI System, Runtime dan Applications. Kernel beserta patch serta integrasi perangkat dipelihara ORCA. OpenRC dipakai pada tahap awal. Framework menyediakan API native sendiri. UI System mencakup ORCA UI Toolkit, ORCA Graphics, compositor dan System UI. Wayland/XWayland menjadi kompatibilitas Linux opsional. Android Runtime + Framework environment berjalan terisolasi dan tidak menjadi prasyarat aplikasi native.

Cabang `alpine` mempertahankan jalur berbasis Alpine. Cabang `main` menjadi jalur pengembangan independen. Paket Alpine dan Qt yang masih ada dinyatakan sebagai implementasi transisi. Memindahkan cabang atau mengganti identitas tidak membuktikan kemandirian sistem dasar. Pemisahan dimulai dari Core dan Framework, diikuti bootstrap sumber, runtime, UI serta integrasi kompatibilitas sesuai [rencana migrasi](PLATFORM_MIGRATION.md).

API daya awal memakai C11, header yang dapat dipakai dari C/C++, validitas bidang eksplisit dan akses sysfs baca saja. Versi 1 masih eksperimental. Runtime proses, transport permukaan AF_UNIX/memfd, compositor CPU serta toolkit C berikutnya tersedia untuk pengujian laboratorium. Daemon, izin IPC produksi, format paket produksi dan ABI SDK stabil belum tersedia. Runtime Android belum diimplementasikan.

Bootstrap awal memakai Buildroot terkunci sebagai alat perakit dari sumber. Sistem target memakai musl, BusyBox dan OpenRC 0.64.3. ORCA menyediakan external tree, init, runlevel, identitas dan paket native. Alat host uji dapat memakai bundel QEMU APK x86_64 terkunci secara privat, dengan asal dicatat. Paket host tersebut tidak masuk target. Pustaka raster C menjadi implementasi Graphics awal, diikuti compositor CPU dengan output fbdev atau berkas headless. Backend GPU dan penerimaan compositor produksi tetap memerlukan pekerjaan berikutnya.

## D10. Pemisahan dependensi main

Arahan 1 Januari 2027 untuk melepas basis distribusi berlaku pada userspace target dan alat privat yang disediakan pipeline main. Resolver APK, sysroot paket distribusi, shell Qt dan workflow rakitan lama dikeluarkan dari main. Compiler kernel memakai helper sumber umum. QEMU dan OpenSSL dibangun dari sumber upstream melalui Buildroot terkunci. Riwayat Git dan cabang alpine mempertahankan implementasi lama.

Keputusan ini memperbarui kontrak transisi dalam D3, D4 dan penyiapan alat dalam D7. Kebijakan ML-DSA-87, konteks metadata dan kunci tepercaya tetap berlaku. OpenRC, musl, BusyBox dan Buildroot tetap merupakan komponen upstream. Kompatibilitas Wayland/XWayland dan Android tetap opsional serta belum diimplementasikan pada profil native.

Pemisahan dependensi tidak menyatakan keamanan aplikasi, GPU, fitur multimedia, driver radio atau distribusi produksi telah selesai. Hasil fisik lama tetap memiliki revisi dan lingkup aslinya. Tidak ada penulisan ponsel dalam perubahan ini.

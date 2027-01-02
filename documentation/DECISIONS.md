# Keputusan arsitektur

Catatan ini memuat keputusan teknis dengan pembaruan sampai 1 Januari 2027. Setiap keputusan berlaku pada lingkup yang disebutkan. [Status pengembangan](ROADMAP.md) mencatat implementasi dan hasil verifikasinya.

## D1. Varian perangkat

Target port adalah Redmi Note 12 4G NFC `topaz`, Khaje ID 518. [Inventaris Android](HARDWARE.md) mencocokkan model, SKU, properti boot dan pengendali ST21 pada SE4 di `0x08`. Nama vendor `tapas` dapat muncul pada unit tersebut. Profil kompilasi menggunakan kandidat `topaz-sm5602`. Pemilihan overlay fisik menunggu bukti panel, board aktif, RAM dan area cadangan.

## D2. Kernel

Gunakan [Linux 7.3.11](../build/kernel/linux.json) dengan konfigurasi serta patch ORCA. Semua profil menghasilkan identitas rilis `7.3.11-orca`. Profil `virt` menyediakan Image untuk QEMU. Profil `topaz` menguji port sumber GPL terpilih. Profil `topaz-userdebug` memakai sumber dan rangkaian patch Topaz yang sama dengan konfigurasi boot tersendiri. Kernel Xiaomi, CodeLinaro, Google dan Zepharo 5.15 menjadi [referensi pembandingan](TOPAZ.md). Modul biner dari kernel Android tidak masuk ke profil ORCA.

## D3. Sistem dasar

Sistem dasar target dirakit dari sumber dengan resep dan inventaris ORCA. OpenRC dipertahankan sebagai pengelola layanan awal. musl, BusyBox dan komponen upstream lain tetap dapat dipakai dengan sumber serta lisensi yang dicatat. Cabang `alpine` mempertahankan implementasi sebelumnya. Kontrak main mengikuti [D8](#d8-platform-independen) serta [D10](#d10-pemisahan-dependensi-main). Build userspace ARM64 pertama yang lengkap tercatat pada run 53154212619. Status boot dan pengujian lanjutan mengikuti [laporan integrasi](INTEGRATION.md).

Profil [native Topaz](NATIVE_TOPAZ.md) menempatkan rootfs ext4 pada partisi GPT `userdata` di UFS internal. Kernel memasangnya langsung dalam mode baca saja. PID 1 memeriksa board, profil, partisi dan pengendali sebelum meminta akses tulis. Partisi berlaku untuk kedua slot Android. Penggantian isinya menghapus data Android. Perakit image bekerja pada berkas biasa dan tidak menulis ponsel.

## D4. Grafis

Target grafis adalah ORCA Graphics, compositor dan ORCA UI Toolkit dengan API native ORCA. Implementasi pada main memakai C++20 sesuai D11, raster CPU, permukaan memfd, transport AF_UNIX serta input evdev. Output tersedia melalui fbdev dan berkas headless untuk pengujian. System UI dan aplikasi berjalan sebagai proses terpisah. Toolkit masih memakai ASCII dan tidak menyediakan styling, aksesibilitas atau animasi produksi.

Compositor mengatur fokus, layar pembuka dan gestur Home. Aplikasi menggunakan seluruh permukaan. Layar pembuka belum menyediakan autentikasi atau PIN. Seluruh aplikasi masih memakai UID sesi yang sama. Penerimaan keamanan produksi memerlukan identitas, izin serta isolasi aplikasi tersendiri.

Wayland/XWayland menjadi lapisan kompatibilitas Linux opsional. Lingkungan tersebut belum tersedia pada compositor native. Firefox belum dibangun untuk profil sumber. Integrasi protokol, pengelolaan jendela, clipboard, papan ketik dan penguncian lintas proses memerlukan implementasi serta pengujian aplikasi nyata.

[Implementasi Qt sebelumnya](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/documentation/DECISIONS.md#d4-grafis) disimpan dalam riwayat dan cabang alpine. Hasil fisik Adreno pada sistem tersebut tetap berlaku pada revisi asal. Backend [komposisi Adreno](NATIVE_GPU.md) eksperimental memakai GLES2, DMA-BUF dan fallback CPU. Raster aplikasi tetap CPU. Uji fisik backend, Unicode, aksesibilitas, frame pacing dan penerimaan compositor native masih diperlukan.

## D5. Aplikasi Android

Pertahankan boot dan aplikasi native tanpa ketergantungan pada container. Integrasi [Waydroid](ANDROID.md) menunggu dukungan namespace, transaksi Binder, isolasi layanan dan pasangan image dengan asal serta izin yang jelas. Nilai tiap aplikasi menurut versi dan fungsi yang diuji.

## D6. Infrastruktur build

Gunakan [GitHub Actions](BUILD.md) pada runner standar x86_64 untuk kompilasi silang ARM64. Validasi ringan berjalan otomatis. Pekerjaan besar berjalan manual dengan batas waktu dan retensi terpisah. Verifikasi ulang manifes dan checksum setelah transfer. Pisahkan bukti kompilasi, hasil emulasi dan persetujuan [rilis](RELEASE.md).

## D7. Tanda tangan metadata lab

Gunakan ML-DSA-87 melalui OpenSSL resmi yang mendukung ML-DSA, dengan metadata skema 2 dan konteks tetap `ORCA-lab-rootfs-v2`. Pemeriksa mengikat algoritme, target, nomor urut, ukuran dan digest artefak. Kunci publik diperiksa sebagai SubjectPublicKeyInfo ML-DSA-87 dengan sidik jari PEM yang diberikan melalui jalur tepercaya. Kunci lama serta skema lain ditolak tanpa jalur cadangan. Pengujian memakai kunci sementara dalam memori.

OpenSSL resmi untuk host Linux x86_64 dibangun privat dari sumber upstream terkunci melalui resep Buildroot. Versi, digest sumber, inventaris payload dan kemampuan provider diperiksa sebelum digunakan. Kebijakan tanda tangan ini berlaku pada validasi metadata lab `virt-aarch64`. Integrasi pembaruan produksi, penyimpanan urutan tepercaya, penandatanganan boot Topaz dan pengelolaan kunci rilis tetap memerlukan implementasi serta pengujian tersendiri.

## D8. Platform independen

Arahan produk 1 Januari 2027 menetapkan ORCA sebagai sistem operasi independen berbasis Linux dengan enam lapisan Kernel, Core, Framework, UI System, Runtime dan Applications. Kernel beserta patch serta integrasi perangkat dipelihara ORCA. OpenRC dipakai pada tahap awal. Framework menyediakan API native sendiri. UI System mencakup ORCA UI Toolkit, ORCA Graphics, compositor dan System UI. Wayland/XWayland menjadi kompatibilitas Linux opsional. Android Runtime + Framework environment berjalan terisolasi dan tidak menjadi prasyarat aplikasi native.

Cabang `alpine` mempertahankan jalur berbasis Alpine. Cabang `main` menjadi jalur pengembangan independen. Implementasi Alpine dan Qt terdahulu tetap tersimpan di cabang tersebut serta riwayat Git. Kemandirian sistem dasar dibuktikan melalui resep sumber, artefak dan pengujian. Pemisahan dimulai dari Core dan Framework, diikuti bootstrap sumber, runtime, UI serta integrasi kompatibilitas sesuai [rencana migrasi](PLATFORM_MIGRATION.md).

API daya awal memakai C11, header yang dapat dipakai dari C/C++, validitas bidang eksplisit dan akses sysfs baca saja. Versi 1 masih eksperimental. Runtime proses Rust, transport permukaan AF_UNIX/memfd, compositor CPU serta toolkit C++20 tersedia untuk pengujian laboratorium. Daemon, izin IPC produksi, format paket produksi dan ABI SDK stabil belum tersedia. Runtime Android belum diimplementasikan.

Bootstrap awal memakai Buildroot terkunci sebagai alat perakit dari sumber. Sistem target memakai musl, BusyBox dan OpenRC 0.64.3. ORCA menyediakan external tree, init, runlevel, identitas dan paket native. QEMU dan OpenSSL host dibangun dari sumber upstream terkunci pada job terpisah. Manifes host terpisah dari manifes target ARM64. Pustaka raster C menjadi implementasi Graphics awal dan kini dimigrasikan ke C++20 sesuai D11, diikuti compositor CPU dengan output fbdev atau berkas headless. Backend GPU eksperimental tersedia dengan batas yang dijelaskan dalam [kontrak GPU native](NATIVE_GPU.md). Penerimaan compositor produksi tetap memerlukan pengujian lanjutan.

## D10. Pemisahan dependensi main

Arahan 1 Januari 2027 untuk melepas basis distribusi berlaku pada userspace target dan alat privat yang disediakan pipeline main. Resolver APK, sysroot paket distribusi, shell Qt dan workflow rakitan lama dikeluarkan dari main. Compiler kernel memakai helper sumber umum. QEMU dan OpenSSL dibangun dari sumber upstream melalui Buildroot terkunci. Riwayat Git dan cabang alpine mempertahankan implementasi lama.

Keputusan ini memperbarui kontrak transisi dalam D3, D4 dan penyiapan alat dalam D7. Kebijakan ML-DSA-87, konteks metadata dan kunci tepercaya tetap berlaku. OpenRC, musl, BusyBox dan Buildroot tetap merupakan komponen upstream. Kompatibilitas Wayland/XWayland dan Android tetap opsional serta belum diimplementasikan pada profil native.

Pemisahan dependensi tidak menyatakan keamanan aplikasi, GPU, fitur multimedia, driver radio atau distribusi produksi telah selesai. Hasil fisik lama tetap memiliki revisi dan lingkup aslinya. Tidak ada penulisan ponsel dalam perubahan ini.

## D11. Pembagian bahasa implementasi

Persetujuan produk 1 Januari 2027 menetapkan C untuk kernel Linux serta driver perangkat, C++ modern untuk UI Toolkit, compositor dan rendering, Rust untuk Core serta pengelolaan aplikasi, dan C ABI untuk antarmuka Framework. Implementasi awal C++ memakai C++20. Rust memakai edition 2021 dengan versi compiler yang dikunci. Aplikasi C tetap menjadi konsumen ABI untuk menguji interoperabilitas.

Migrasi menjaga struktur publik, kode kesalahan, batas masukan serta kontrak proses yang telah diuji. Bagian sesudah fork dan adaptor layout libc/Linux dapat memakai shim C kecil agar jalur exec tetap tidak memakai allocator atau runtime bahasa. Rust memakai panic=abort agar unwinding tidak melewati C ABI. C++ memakai -fno-exceptions serta -fno-rtti pada implementasi awal. Kegagalan panic tetap menghentikan proses dan harus diperiksa sebagai cacat.

Compiler Rust host serta standard library target memakai arsip resmi Rust yang versi dan digest-nya cocok dengan resep Buildroot terkunci. Compiler Rust tidak dikompilasi ulang oleh profil ini. Resep C/C++, musl, BusyBox, OpenRC dan kode ORCA tetap dibangun dari sumber. Bootstrap tersebut dicatat terpisah agar klaim asal komponen tetap akurat. Tidak ada crate eksternal pada migrasi awal.

Keputusan bahasa tidak mengubah status GPU, styling, sandbox atau kompatibilitas. Penerimaan memerlukan uji ABI C/C++, perilaku negatif, kompilasi ARM64, boot guest serta pengujian perangkat yang sesuai. Core dan runtime belum menyediakan layanan perangkat lengkap. Parser protokol baru diarahkan ke Rust, sedangkan transport permukaan yang sudah ada tetap mempertahankan format ABI-nya selama migrasi.

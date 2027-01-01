# Migrasi platform independen

Arahan produk pada 1 Januari 2027 menetapkan enam lapisan [arsitektur ORCA](ARCHITECTURE.md). `alpine` mempertahankan implementasi berbasis Alpine. `main` menjadi jalur pengembangan platform independen. Nama cabang tidak menyatakan migrasi dependensi telah selesai. Pekerjaan mempertahankan sumber serta hasil pengujian sistem transisi.

## Kontrak platform

- Kernel Linux, konfigurasi perangkat dan patch dikelola dalam rilis ORCA. Pemeliharaan mencakup pembaruan upstream, perbaikan keamanan dan pengujian regresi perangkat.
- Sistem dasar produksi dirakit dengan resep sumber dan inventaris dependensi yang dikendalikan ORCA. OpenRC dipertahankan untuk tahap awal. Penggunaan musl atau BusyBox tetap diperbolehkan sebagai komponen upstream.
- API publik Framework memiliki versi, perilaku kegagalan dan batas izin yang terdokumentasi. Tipe Qt, format basis data apk dan antarmuka internal shell tidak menjadi kontrak aplikasi ORCA.
- ORCA UI Toolkit dan ORCA Graphics memiliki implementasi serta pengujian sendiri. System UI memakai API tersebut. Aplikasi berjalan dalam proses tersendiri.
- Wayland dan XWayland dapat diaktifkan sebagai kompatibilitas Linux. Android Runtime + Framework environment terisolasi dan dapat dinonaktifkan tanpa menghalangi boot native.

## Tahapan dan penerimaan

| Tahap | Hasil yang harus tersedia | Pengujian penerimaan | Status saat penetapan |
|---|---|---|---|
| 1 | Pemisahan Core dan Framework dari shell | Modul C/C++ tanpa Qt atau resolver Alpine, API terukur dan uji negatif. | Modul telemetri daya pertama tersedia. Layanan, IPC dan izin lengkap belum tersedia. |
| 2 | Profil sistem dasar ORCA dari sumber | Dua build yang dapat dicocokkan, inventaris lisensi, ELF ARM64 dan dua siklus boot QEMU sampai OpenRC. | Resep Buildroot terkunci, paket Core dan konfigurasi ARM64 tersedia. Kompilasi penuh serta boot belum diuji. |
| 3 | Runtime aplikasi dan SDK native | Metadata aplikasi, identitas proses, pemasangan, izin, kegagalan, restart serta penghentian teruji. | Supervisor C dan metadata terbatas lulus uji proses host. Sandbox, identitas per aplikasi dan pemasangan paket belum tersedia. |
| 4 | Graphics, compositor dan UI Toolkit ORCA | Klien terpisah menampilkan beberapa frame, menerima sentuh/teks, kehilangan fokus saat terkunci dan pulih saat klien gagal. Core dan UI native dapat dibangun tanpa Wayland/XWayland. | Raster, compositor AF_UNIX/memfd dan toolkit C lulus uji host. Input teks masih ASCII, GPU dan compositor produksi belum tersedia. |
| 5 | System UI dan aplikasi ORCA | Layar kunci muncul pertama, Beranda dan Setelan memakai layanan Core, aplikasi terpisah tanpa toolbar pembungkus tambahan. | System UI awal, Setelan daya dan Kalkulator terpisah lulus uji host. Lock belum memiliki autentikasi. Styling, fitur dan aplikasi Qt belum seluruhnya dipindahkan. |
| 6 | Kompatibilitas Linux dan Android | Peluncuran, fokus, clipboard, input, izin, isolasi dan siklus aplikasi diuji per lingkungan. | Wayland tersedia pada transisi. XWayland dan lingkungan Android belum terintegrasi. |
| 7 | Penerimaan Topaz dan distribusi | Driver, pengisian aman, radio, multimedia, suspend/resume, pemulihan dan pembaruan dinilai pada perangkat. | Hasil fisik parsial dicatat di laporan integrasi. |

Tahap dapat dikerjakan paralel jika kontrak dependensinya tersedia. Perubahan arsitektur tidak meniadakan regresi driver atau kegagalan aplikasi yang sudah tercatat.

## Bootstrap dari sumber

Perakit saat ini memasang 22 APK dasar. Pemeriksa rootfs memvalidasi basis data apk dan hash arsip. Profil grafis menambah paket perangkat, browser serta runtime Qt privat. Menghapus nama Alpine dari identitas sistem tidak mengubah dependensi tersebut.

Profil sumber pertama dibatasi pada konsol `virt`. Resep perlu mengunci sumber musl, BusyBox, OpenRC dan dependensi build/runtime yang dipilih, termasuk libcap ketika konfigurasi OpenRC memerlukannya. ORCA harus menyediakan baselayout, akun terkunci, direktori, fstab, inittab, runlevel dan layanan sendiri. Nomor versi tidak diganti hanya untuk menyesuaikan contoh upstream.

Loader `/lib/ld-musl-aarch64.so.1`, SONAME libc dan metode pemasangan musl upstream perlu kontrak tersendiri. Pemeriksa lama mengharuskan bentuk berkas serta nama pustaka paket Alpine. Profil sumber perlu pemeriksa baru dan uji negatif, tanpa melonggarkan validasi artefak lama. ABI aplikasi pihak ketiga dan kebutuhan glibc/Bionic dinilai terpisah.

Image Topaz grafis yang masih memakai APK tetap diberi status transisi dalam manifes dan dokumentasi. Penggantian backend baru dilakukan setelah pengujian sesuai target. Asal paket, resep, tanda tangan, teks lisensi dan kewajiban distribusi dipertahankan. Format paket ORCA produksi serta kebijakan pembaruan aplikasi belum dipilih.

## API daya tahap awal

[Header Framework](../framework/include/orca/power.h) menyediakan snapshot daya versi eksperimental 1. [Core](../core/power/power_supply.c) membaca sysfs dengan batas ukuran atribut dan jumlah entri. Persentase ambigu, angka tidak sah, atribut symlink dan pembacaan gagal ditolak. Entri symlink kelas sysfs tetap didukung karena dipakai Linux. Tidak ada penulisan ke perangkat.

[Adaptor Qt](../ui/shell/Battery.h) hanya mengatur worker, notifikasi perubahan dan terjemahan. Modul C yang sama dapat dibangun menjadi `liborca-core.a` dan alat `orca-power` melalui [Makefile Core](../core/Makefile). Perakitan Qt ARM64 mengompilasi modul C ini dengan sysroot target dan mencatatnya dalam hash sumber.

Pemisahan ini belum menyediakan daemon daya, autentikasi IPC, pengaturan charging atau layanan suspend. ABI masih eksperimental. Pemeliharaan kontrak dan pengujian lintas bahasa mendahului pembekuan SDK.

## Profil sumber awal

[Resep source-base](../build/native/source-base.json) mengunci Buildroot 2026.11 sebagai alat bootstrap. Compiler target, musl, BusyBox, libcap, ncurses dan OpenRC dibangun dari sumber. Konfigurasi serta paket Core disediakan oleh external tree ORCA. Paket target Alpine dan Qt tidak masuk profil ini. Versi sumber beserta hash paket mengikuti arsip Buildroot yang dikunci dan override ORCA.

OpenRC tetap versi 0.64.3. Seri patch Buildroot untuk OpenRC 0.56 tidak diterapkan karena beberapa hunk sudah tidak cocok. ORCA menyediakan opsi Meson versi 0.64.3 serta mempertahankan patch sysctl BusyBox yang masih berlaku. PID 1 memakai BusyBox dan inittab ORCA. Pengaturan `uucp_group=root` dan penonaktifan getty dipilih untuk profil konsol pengujian dengan akun root terkunci.

```sh
python3 -B scripts/build/native_base.py out/native-config --configure-only
python3 -B scripts/build/native_base.py out/native-source --jobs 2
```

Perintah kedua merupakan kompilasi toolchain dan sistem dasar penuh untuk runner CI. Pengembangan lokal memakai perintah pertama dan uji unit. Output build penuh mencakup rootfs tar, initramfs gzip, pustaka/header Framework, konfigurasi, manifes dan daftar checksum. `licenses.tar` menyertakan inventaris, teks lisensi, arsip sumber, patch yang diterapkan, resep Buildroot dan sumber native ORCA. Kernel dibangun dalam job tersendiri. Hasil ini belum dapat dipasang sebagai pengganti image grafis Topaz.

Workflow native berjalan untuk `main`. Build sumber penuh dipicu manual atau penanda commit `[build-native]`. Workflow APK grafis dan probe musl terdahulu dibatasi ke cabang `alpine`. Sumber transisi tetap dipertahankan selama penggantinya belum teruji. Tidak ada force push, penghapusan cabang atau penulisan perangkat dalam pemisahan ini.

Lisensi umum kode userspace ORCA masih terbuka. Resep Core mencatat `NOASSERTION` agar status tersebut terlihat pada inventaris. Build laboratorium tidak menyatakan kesiapan redistribusi. Ketentuan upstream tetap mengikuti [pemberitahuan komponen](NOTICE.md).

## Graphics referensi

[API Graphics](../framework/include/orca/graphics.h) versi eksperimental 1 memakai piksel RGBA8 premultiplied, stride eksplisit dan penyimpanan milik pemanggil. [Raster C](../graphics/raster.c) memvalidasi luapan, kapasitas buffer, clipping dan overlap sebelum menulis. Fill serta blit mendukung SOURCE dan SOURCE_OVER dengan pembulatan integer yang ditetapkan dalam header. Blit antarpenyimpanan bertumpang tindih ditolak.

Kelima belas uji host mencakup konsumen C++, batas memori, oracle geometri dan pembulatan. Fixture C menjalankan 2.000 kasus geometri serta 65.536 pasangan kanal/alpha di ASan dan UBSan. Hasil itu hanya berlaku untuk raster CPU host. Belum ada scaling, roundrect, teks, layout, backend DRM, compositor atau akselerasi GPU dalam pustaka ini.

Paket native mengompilasi pustaka statis dan header ke staging pengembangan ARM64. `framework.tar` berisi lima header dan lima pustaka untuk daya, raster, aplikasi, permukaan serta UI. Artefak itu belum menjadi SDK aplikasi produksi. Pengujian boot konsol menjalankan `orca-power` serta memeriksa OpenRC `default`. Uji QEMU memakai alat host terkunci, yang asal paketnya dicatat terpisah dari sistem target.

## Runtime dan UI eksperimental

[Supervisor aplikasi](../runtime/application.c) membuka metadata serta executable dari bundle tepercaya, menerapkan lingkungan terbatas, menutup descriptor, menetapkan `no_new_privs` dan membatasi sumber daya proses. pidfd dipakai untuk menunggu serta memberi sinyal tanpa mengandalkan penggunaan ulang PID. Anak tetap memakai UID/GID dan akses sistem berkas/jaringan pemanggil. Proses turunan tidak diisolasi atau dikendalikan seluruhnya. Root memerlukan flag laboratorium eksplisit. Format metadata belum menyediakan pemasangan paket, izin produksi, pembaruan atau sandbox.

[Compositor](../graphics/native/compositor.c) mengalokasikan buffer memfd berukuran tetap dan memvalidasi peer sesama UID, ukuran pesan, descriptor serta premultiplikasi alpha. Hanya channel System UI yang diwariskan compositor dapat mengubah lock atau fokus. Aplikasi tersembunyi tidak menerima input. Kegagalan System UI menghitamkan output dan menyembunyikan aplikasi. Model ini masih memerlukan pemisahan identitas, pembatasan akses node perangkat, watchdog dan penilaian keamanan sebelum dipakai sebagai batas produksi.

[Toolkit dan System UI](../ui/native/README.md) menggambar panel, teks serta tombol lewat API C. Kalkulator memakai proses dan bundle terpisah. Clock memakai libc lokal. Baterai dibaca worker melalui Core tanpa perubahan perangkat. Teks awal memakai glyph orisinal 5×7 untuk ASCII, sehingga belum setara dengan fitur teks, aksesibilitas, styling dan animasi Qt. Layar pembuka menyatakan keterbatasan lock tanpa PIN di layar.

[Uji UI ARM64](../scripts/build/native_ui_boot.py) mengaktifkan grafis hanya pada VM `virt` tanpa disk/jaringan melalui `orca.native_ui_lab=1`. Sesi laboratorium tersebut memakai aplikasi root eksplisit. Harness mengirim sentuhan QMP ke perangkat virtio, memeriksa frame lock, Home, Kalkulator, hasil 1+2 dan Setelan. Screenshot harus berbeda, dan piksel hasil digit 3 diperiksa. Hasil host atau fixture parser tidak menggantikan hasil boot QEMU tersebut. Profil native belum menghasilkan image grafis Topaz.

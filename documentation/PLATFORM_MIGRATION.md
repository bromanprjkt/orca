# Migrasi platform independen

Arahan produk 1 Januari 2027 menetapkan enam lapisan ORCA dan sistem dasar dari sumber. Main mempertahankan kernel, Core, Framework, runtime, compositor, UI Toolkit serta aplikasi native. Alur rakitan distribusi dan shell Qt dikeluarkan dari checkout main. Sumber sebelumnya tetap tersimpan dalam riwayat Git dan cabang alpine.

## Pemisahan dependensi

| Bagian | Jalur main |
|---|---|
| Sistem dasar | Compiler target, musl, BusyBox, OpenRC serta dependensi dikompilasi dari sumber. |
| Resep dan identitas | External tree ORCA menyediakan os-release, inittab, akun terkunci, layanan serta konfigurasi. Buildroot menjadi alat bootstrap terkunci. |
| Bootstrap Rust | Compiler host serta standard library target resmi Rust, dengan versi dan hash yang cocok dengan Buildroot. Kode ORCA dikompilasi dari sumber tanpa crate eksternal. |
| Compiler kernel | Compiler host terkunci tanpa mengimpor resolver APK atau sysroot paket distribusi. |
| Alat emulasi | QEMU privat dibangun dari sumber upstream melalui resep host tersendiri. |
| Verifikasi metadata | OpenSSL resmi dibangun dari sumber dengan provider ML-DSA-87. Tidak ada implementasi algoritme buatan ORCA. |
| UI | Toolkit C++20, System UI, raster dan compositor ORCA. Tidak ada dependensi Qt pada target native. |
| Aplikasi | Kalkulator dan Terminal terpisah melalui runtime ORCA. Terminal menolak root. Aplikasi lain masih perlu dibangun. |
| Kompatibilitas | Wayland/XWayland dan lingkungan Android belum diimplementasikan pada jalur native. |

Pemeriksa rootfs menolak identitas distribusi, basis data apk, dependensi Qt, ABI libc yang keliru, akun terbuka serta metadata tidak cocok. Pengujian penolakan tetap menyebut payload lama agar ketergantungan tersebut tidak masuk kembali.

## Tahapan dan penerimaan

| Tahap | Implementasi | Bukti yang diperlukan |
|---|---|---|
| Core dan Framework | Core dan runtime Rust, Graphics/UI C++20 serta C ABI tersedia untuk integrasi. | Uji host, ABI C/C++, batas memori dan masukan rusak. |
| Sistem sumber | Resep dan build ARM64 tersedia. Run 53154212619 telah menghasilkan artefak userspace lengkap. Pengemasan metadata tar memakai salinan dangkal yang lulus uji Python. | Artefak lengkap, inventaris lisensi, checksum dan dua boot native. |
| Runtime | Metadata tepercaya, pidfd, execveat, lingkungan serta rlimit tersedia. | Identitas per aplikasi, sandbox, paket dan pembaruan produksi masih diperlukan. |
| UI System | Compositor, input evdev, UI awal serta Kalkulator dan Terminal terpisah tersedia. | Uji guest ARM64, GPU, Unicode, aksesibilitas dan styling produksi masih diperlukan. |
| Topaz | [Kernel dan perakit image native](NATIVE_TOPAZ.md) memakai port driver yang dipertahankan serta sesi non-root eksperimental. | Integrasi userspace native dengan UFS, tampilan, daya, radio serta multimedia pada perangkat. |
| Kompatibilitas | Kontrak arah tersedia. | Implementasi dan uji aplikasi Linux/Android. |
| Distribusi | Sumber serta lisensi upstream dikumpulkan. | Lisensi umum ORCA, pemulihan, penandatanganan dan kebijakan pembaruan. |

Pemisahan dependensi tidak menyatakan semua fitur ponsel sudah bekerja. Hasil build dan boot dicatat pada [integrasi](INTEGRATION.md). [Roadmap](ROADMAP.md) mencatat pekerjaan produk yang tersisa.

## Batas native saat ini

Runtime mempertahankan UID/GID dan akses sistem berkas/jaringan pemanggil. Ia belum mengisolasi semua proses turunan. Layar pembuka tidak memakai PIN. Toolkit memakai ASCII dan raster CPU. Pengujian grafis root dibatasi ke flag laboratorium pada VM tanpa disk atau jaringan. Profil tersebut belum disetujui untuk data pribadi atau distribusi.

Lisensi umum userspace masih terbuka dan tercatat NOASSERTION. Nama ORCA pada identitas tidak menggantikan kewajiban lisensi, sumber atau pengujian komponen upstream.

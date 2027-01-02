# Spesifikasi teknis

## Arah platform

Main menargetkan [enam lapisan ORCA](ARCHITECTURE.md). Kernel, sistem dasar, Framework, runtime, compositor, UI Toolkit dan aplikasi dibangun melalui resep serta sumber yang dikelola ORCA. OpenRC dipakai pada tahap awal. Wayland/XWayland dan lingkungan Android merupakan kompatibilitas opsional yang belum diimplementasikan pada profil native.

## Kontrak implementasi native

| Bagian | Kontrak |
|---|---|
| CPU | AArch64 little-endian. Host build Linux x86_64. |
| ABI | ELF AArch64 PIE, loader /lib/ld-musl-aarch64.so.1 dan SONAME libc.so dari musl upstream. Tidak ada RPATH atau RUNPATH target. |
| Sistem dasar | Toolchain, musl, BusyBox, OpenRC dan dependensi dibangun dari sumber dengan Buildroot terkunci dan external tree ORCA. |
| Init | BusyBox PID 1 membaca inittab ORCA dan menjalankan OpenRC sysinit, boot serta default. Root terkunci, tanpa getty. |
| Core | Pustaka Rust dengan C ABI membaca power_supply dengan batas ukuran, validasi atribut dan status tidak tersedia yang eksplisit. |
| Runtime | Rust memvalidasi metadata dan mengelola proses. Shim C menyediakan execveat, pidfd, lingkungan terbatas, no_new_privs dan rlimit. Identitas per aplikasi serta sandbox produksi belum tersedia. |
| Permukaan | AF_UNIX SOCK_SEQPACKET, memfd berukuran tetap, snapshot RGBA8 premultiplied, fokus tunggal dan channel System UI yang diwariskan. |
| Tampilan | Compositor C++20 dengan backend CPU ke fbdev 32-bit atau berkas RGBA untuk uji. Backend Adreno eksperimental mengomposisi snapshot CPU melalui GLES2 dan DMA-BUF ke simpledrm, dengan fallback CPU. Eksekusi GPU native fisik belum diuji. |
| Input | evdev, posisi absolut/multitouch utama dan gestur Home. Teks toolkit awal ASCII. |
| Aplikasi | Kalkulator dan Terminal terpisah, Beranda serta Setelan daya baca saja. Lock awal tidak memakai autentikasi. |

Compiler host Rust dan standard library target memakai arsip biner resmi dengan versi serta digest yang dikunci. Compiler Rust tidak dibangun ulang pada profil ini. Kode ORCA tetap dikompilasi dari sumber tanpa crate eksternal. [D11](DECISIONS.md#d11-pembagian-bahasa-implementasi) mencatat pembagian bahasa dan batas bootstrap.

API masih eksperimental. Batas ini mencegah klaim bahwa supervisor proses sudah menjadi sandbox atau layar pembuka sudah menjadi batas keamanan.

## Artefak

Rootfs menghasilkan rootfs.tar, rootfs.cpio.gz, framework.tar, licenses.tar, buildroot.config, build.log, manifest.json dan SHA256SUMS. Pemeriksa menilai kepemilikan, mode, symlink, akun, layanan, dependensi ELF dan isi Framework. licenses.tar mempertahankan sumber, resep dan ketentuan upstream. Lisensi umum userspace ORCA belum ditetapkan.

Kernel menghasilkan konfigurasi efektif, hash objek, manifes dan Image jika diminta. Konfigurasi tertanam dan header ARM64 harus cocok. Profil driver Topaz/Tapas tidak menyatakan board tersebut sudah boot dengan userspace native.

Alat host QEMU/OpenSSL dibangun terpisah dari sumber. Setiap executable dan pustaka privat terikat pada inventaris hash dan mode. Paket alat ini bergantung pada ABI host CI dan tidak menjadi bagian target ARM64.

## Emulasi

Profil virt menjalankan mesin ARM64 diskless tanpa NIC. Harness konsol memerlukan satu boot kernel, BusyBox PID 1, alat Core dan OpenRC default pada masing-masing dua cold boot. Penghentian dilakukan dari host dan tidak membuktikan shutdown atau reboot guest.

Uji UI memakai GPU dan tablet virtio virtual, framebuffer 720 × 1600 serta masukan QMP. Log kesiapan, transisi frame dan piksel hasil Kalkulator diperiksa. Grafis guest tetap raster CPU. Sesi aplikasi root hanya diaktifkan secara eksplisit pada VM laboratorium.

## Perangkat fisik

Driver Linux serta device tree ORCA dipertahankan dalam sumber. Bukti fisik sebelumnya dicatat di [integrasi](INTEGRATION.md) dengan revisinya. Radio, audio, kamera, sensor, proteksi charging, suspend/resume dan pemulihan masih memerlukan pekerjaan serta uji Topaz. Image native tidak boleh dinyatakan siap fisik berdasarkan keberhasilan fixture atau VM.

## Profil native Topaz

[Perakit Topaz](NATIVE_TOPAZ.md) memasangkan sistem sumber dan kernel dari revisi
yang sama. Image ext4 dibuat sebagai berkas biasa dan diperiksa tanpa mount.
Akun orca 1000 memiliki home privat dan login terkunci. Helper root memeriksa
board, UFS userdata, framebuffer serta perangkat input sebelum memberi akses
terbatas dan melepas UID/GID compositor. Penguncian masih tanpa autentikasi.
Raster aplikasi memakai CPU. Backend komposisi GPU serta fallback dijelaskan
dalam [kontrak GPU native](NATIVE_GPU.md). Profil belum membuktikan GPU native,
radio, multimedia atau kompatibilitas aplikasi bekerja pada perangkat fisik.

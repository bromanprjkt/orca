# Build ORCA dari sumber

Cabang main membangun sistem dasar dari sumber upstream dengan external tree ORCA. [Resep sumber](../build/native/source-base.json) mengunci Buildroot, OpenRC dan header Linux. Compiler target, musl, BusyBox, libcap serta ncurses mengikuti resep dalam arsip Buildroot yang diperiksa checksum-nya. Tidak ada resolver paket distribusi pada jalur ini.

Compiler Rust host dan standard library target berasal dari rilis resmi Rust yang dipin dalam [manifes bootstrap](../build/toolchain/rust.json). Compiler Rust belum dibangun ulang pada profil ini. Core dan runtime ORCA dikompilasi dari sumber Rust, sementara Graphics dan UI memakai C++20 dengan C ABI. Tidak ada crate eksternal.

## Uji lokal

Jalankan sebagai pengguna biasa di Linux x86_64 dengan Python 3.12 atau lebih baru, GCC, G++ C++20, compiler Rust privat, make, Git dan readelf. Penyiapan Rust dijelaskan pada [lingkungan pengembangan](DEVELOPMENT_ENVIRONMENT.md#compiler-rust-privat).

~~~sh
python3 -B -m unittest discover -s tests/unit
make -C core BUILD_DIR=/var/tmp/orca-core
make -C graphics BUILD_DIR=/var/tmp/orca-graphics
python3 -B scripts/build/native_base.py out/native-config --configure-only
~~~

Gunakan direktori keluaran baru. Pengembangan lokal mengutamakan uji unit dan konfigurasi. Kompilasi toolchain, userspace serta kernel lengkap dijalankan di runner standar GitHub Actions.

## Pipeline native

[Workflow native](../.github/workflows/native-platform.yml) memakai kompilasi silang x86_64 ke ARM64. Penanda commit [build-native] pada main atau workflow_dispatch mengaktifkan pekerjaan penuh.

| Job | Hasil |
|---|---|
| core | Uji host Core, Graphics, runtime, compositor dan UI. |
| source-base | Rootfs tar, initramfs gzip, pustaka/header Framework, inventaris lisensi dan sumber. |
| host-tools | QEMU dan OpenSSL dari sumber upstream melalui resep Buildroot yang sama. Alat dijalankan privat pada host CI. |
| kernel | Image Linux ARM64 virt, konfigurasi tertanam, hash objek dan manifes. |
| topaz-kernel | Port Linux Topaz untuk root UFS dan sesi native, dengan konfigurasi serta hash objek driver. |
| boot | Dua boot konsol sampai OpenRC default, lalu uji input dan layar native serta Kalkulator terpisah. |
| topaz-bundle | Perakitan ext4 dan kontainer boot Topaz sebagai berkas biasa, diikuti pemeriksaan seluruh isi image. |

Komponen target dan alat host memiliki manifes berbeda. Alat host tidak dimasukkan ke rootfs ARM64. Artefak hanya dipertahankan satu hari. Unduhan antarjob diperiksa ulang melalui checksum, revisi dan hash sumber sebelum dipakai.

Perintah berikut menjelaskan tahap CI dan bukan alur kompilasi lokal utama.

~~~sh
python3 -B scripts/build/native_base.py out/native --jobs 2
python3 -B scripts/build/kernel.py out/kernel --target virt --image
python3 -B scripts/build/host_tools.py out/host-tools --jobs 2
ORCA_HOST_TOOLS="$PWD/out/host-tools" python3 -B scripts/build/native_boot.py out/native out/kernel out/native-boot
ORCA_HOST_TOOLS="$PWD/out/host-tools" python3 -B scripts/build/native_ui_boot.py out/native out/kernel out/native-ui-boot
~~~

## Verifikasi keluaran

~~~sh
python3 -B scripts/build/native_base.py out/native --verify
python3 -B scripts/build/kernel.py out/kernel --target virt --image --verify
python3 -B scripts/build/native_boot.py out/native out/kernel out/native-boot --verify
python3 -B scripts/build/native_ui_boot.py out/native out/kernel out/native-ui-boot --verify
~~~

Jalankan pemeriksa dari revisi sumber yang menghasilkan artefak. Perakit menolak sumber, header, rootfs dan kernel yang tidak cocok. Rootfs diperiksa sebagai ELF AArch64 dengan loader musl upstream, dependensi dinamis yang lengkap, akun terkunci, hak akses serta daftar layanan yang sesuai. Framebuffer dan kalkulator baru dianggap diuji emulasi sesudah VM sungguhan menghasilkan log dan frame yang diterima pemeriksa.

## Kernel perangkat

[Workflow kernel](../.github/workflows/build-kernel.yml) menyediakan profil virt, topaz dan tapas secara manual. Driver, sumber Android pembanding dan patch ORCA tetap berada pada main. Image hasil kompilasi tidak membuktikan fungsi driver pada ponsel. [Profil native Topaz](NATIVE_TOPAZ.md) menyediakan root UFS, helper sesi non-root serta image offline. Pemeriksaan akun, board, pengendali UFS, framebuffer dan input berjalan sebelum sesi perangkat dimulai. Boot fisik, pemulihan, jalur ioctl serta fungsi periferal profil baru belum diuji.

Build berbasis distribusi terdahulu tersedia dalam riwayat Git dan cabang alpine. Perintah serta artefak lama tidak dipakai sebagai pengganti hasil build native.

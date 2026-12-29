# Build ARM64

ORCA memisahkan validasi, kompilasi silang, perakitan rootfs dan pengujian kernel. Pilih pekerjaan di [GitHub Actions](https://github.com/bromanprjkt/orca/actions) sesuai perubahan. Jalankan dari revisi yang sama jika satu tahap memakai keluaran tahap lain.

## Workflow

| Workflow | Pemicu | Batas waktu | Hasil |
|---|---|---|---|
| [Validate ORCA](../.github/workflows/validate.yml) | Pull request, push ke `main` atau `userland`, manual | 5 menit | Lint workflow, uji unit dan pemeriksaan tautan. |
| [ORCA ARM64 musl probe](../.github/workflows/arm64-probe.yml) | Manual | 10 menit | Dua build ELF, pemeriksaan ulang setelah unduhan. |
| [ORCA Alpine ARM64 rootfs](../.github/workflows/build-rootfs.yml) | Manual | 10 menit | Dua rakitan, pemeriksaan tar dan uji siklus paket. Manifes dan log tersedia di job. |
| [ORCA ARM64 Linux kernel](../.github/workflows/build-kernel.yml) | Manual | 75 menit untuk kompilasi, 30 menit untuk boot | Konfigurasi, manifes, log dan checksum. DTB uji untuk profil ponsel. Image ARM64 opsional. |
| [ORCA ARM64 Linux kernel, sesi Topaz](../.github/workflows/build-kernel.yml) | Manual pada cabang `userland` untuk `topaz` dengan `image=true` | 10 menit untuk rootfs, 30 untuk userland, 75 untuk kernel dan 8 untuk pengemasan | Alpine, initramfs konsol atau Qt, Image dan kontainer v4 tanpa tanda tangan untuk inspeksi luring. |

Runner `ubuntu-24.04` x86_64 menggunakan izin `contents: read`. Workflow mematikan penyimpanan kredensial checkout dan mengunci revisi [checkout](https://github.com/actions/checkout/tree/3d3c42e5aac5ba805825da76410c181273ba90b1), [upload-artifact](https://github.com/actions/upload-artifact/tree/cf430e030ddbb5b0abf93d22962f4752f3646cd9) dan [download-artifact](https://github.com/actions/download-artifact/tree/9000827ccba6bdab643e8b6fd33ac0654aef8333). Retensi artefak satu hari. Periksa [batas runner](https://docs.github.com/en/actions/reference/workflows-and-actions/workflow-syntax), [kuota eksekusi](https://docs.github.com/en/actions/reference/limits), [penyimpanan](https://docs.github.com/en/billing/concepts/product-billing/github-actions) serta [kebijakan keamanan](https://docs.github.com/en/actions/reference/security/secure-use) sebelum memperluas build. Gunakan runner standar dalam kuota gratis.

## Memilih profil kernel

Pada cabang `userland`, kombinasi `target=topaz` dan `image=true` memilih [sesi native](USERLAND.md#build-di-github-actions). Opsi `qt` hanya berlaku pada kombinasi ini. Nilai bawaan `false` memilih konsol. Gunakan `true` untuk merakit dan menguji klien grafis. Tabel berikut berlaku untuk kombinasi lain dan cabang `main`.

| `target` | `image` | Cakupan |
|---|---|---|
| `virt` | `false` | Kompilasi objek ARM64 untuk mesin virtual. |
| `virt` | `true` | Buat Image, periksa konfigurasi tertanam, rakit rootfs sementara dan uji dua boot di QEMU. |
| `topaz` | `false` | Periksa patch, objek driver dan DTB uji. Arsip hanya memuat bukti kompilasi. |
| `tapas` | `false` | Periksa objek dan DTB uji profil Khaje tanpa NFC. |
| `topaz` atau `tapas` | `true` | Tambahkan Image ARM64 mentah. Periksa arsitektur, rilis dan konfigurasi tertanam. Pengujian boot tidak dijalankan. |

Default workflow adalah `topaz` dengan `image=false`. [Perakit kernel](../scripts/build/kernel.py) memakai [sumber Linux](../build/kernel/linux.json) dan [alat Ubuntu](../build/kernel/ubuntu-24.04.json) yang dikunci. Kompilasi Image memerlukan 8 GiB ruang kosong dan memakai dua pekerjaan paralel. Untuk profil `virt`, job `boot` mengambil Image dari nomor run dan percobaan yang sama. Ulangi kedua job bersama jika perlu mengulang tahap itu. Hanya job `topaz-boot` yang mengemas `boot.img` untuk inspeksi. Belum ada image instalasi.

Bandingkan ukuran dan digest ZIP dengan [metadata GitHub](https://api.github.com/repos/bromanprjkt/orca/actions/artifacts) sebelum ekstraksi. Periksa `SHA256SUMS` dan manifes setelah ekstraksi. [Panduan QEMU](QEMU.md) mencakup perakitan antarmuka secara terpisah.

## Program uji musl

[Program C](../tests/arm64/probe.c) memanggil `puts` agar linker memerlukan libc target. [Sysroot](../scripts/build/alpine_sysroot.py) berisi header, objek awal PIE dan loader dari `musl` serta `musl-dev` 1.2.6-r7. Pencarian header host dinonaktifkan. Profil CI memerlukan [Clang](https://packages.ubuntu.com/noble-updates/amd64/clang-18/download) dan [LLD](https://packages.ubuntu.com/noble-updates/amd64/lld-18/download) 18.1.3 sesuai [manifes toolchain](../build/toolchain/arm64-musl.json).

```sh
python3 -B scripts/build/arm64_probe.py build out/probe --profile ubuntu-24.04
python3 -B scripts/build/arm64_probe.py verify out/probe
(cd out/probe && sha256sum --check SHA256SUMS)
```

Dua build bersih harus menghasilkan ELF AArch64 identik dengan interpreter `/lib/ld-musl-aarch64.so.1`, satu dependensi libc dan tanpa RPATH atau RUNPATH. Bandingkan hash ELF dalam satu profil. Identitas run dan log dapat berbeda.

## Rootfs Alpine

Siapkan [lingkungan pengembangan](DEVELOPMENT_ENVIRONMENT.md). Gunakan direktori keluaran baru. Untuk memeriksa arsip yang sudah tersedia, mulai dari perintah kedua.

```sh
python3 -B scripts/build/rootfs.py build out/rootfs
python3 -B scripts/build/rootfs.py verify out/rootfs
(cd out/rootfs && sha256sum --check SHA256SUMS)
python3 -B tests/rootfs/reject_changes.py out/rootfs
python3 -B tests/rootfs/package_lifecycle.py out/rootfs
```

[Perakit](../scripts/build/rootfs.py) memeriksa hash dan tanda tangan `apk.static`, lalu memverifikasi QEMU user dan 22 paket [Alpine ARM64](ALPINE_PACKAGES.md). Instalasi berlangsung di direktori sementara tanpa hak root, jaringan atau skrip paket. Kedua tar harus identik. [Pemeriksa arsip](../scripts/build/rootfs_check.py) memeriksa tautan, mode, akun root terkunci, basis data apk, dependensi ELF dan runlevel OpenRC tanpa mengekstrak tar.

Opsi `--offline DIR` untuk `build` memerlukan kedua kunci publik, dua paket host dan semua paket target dengan nama aslinya. Untuk uji siklus paket, tambahkan [jq dan oniguruma](../tests/rootfs/packages.json) ke direktori yang sama dan berikan opsi tersebut ke `package_lifecycle.py`.

Uji harus menolak jq tanpa `libonig.so.5`. Simulasi dengan dependensi harus menjaga basis data tetap utuh. Instalasi pada salinan sementara menambah dua paket. Setelah jq membaca hash rootfs dari manifes, penghapusan kedua paket harus memulihkan daftar awal dan `world`. Lihat [hasil integrasi](INTEGRATION.md) untuk ukuran dan hash pembanding.

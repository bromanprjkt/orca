# GPU compositor native

Profil native mengaktifkan `BR2_PACKAGE_ORCA_NATIVE_GPU`. Resep compositor
meneruskan `ORCA_GPU=1` serta wrapper pkg-config target Buildroot. Modul yang
ditautkan adalah `egl`, `glesv2`, `gbm` dan `libdrm`. Build host dengan opsi
tersebut dinonaktifkan tetap memakai jalur CPU.

Mesa serta libdrm dibangun dari resep dan checksum dalam arsip Buildroot 2026.11
yang dikunci oleh [manifes sumber](../build/native/source-base.json). Versi Mesa
adalah 26.2.8 dan versi libdrm adalah 2.4.134. Konfigurasi memilih Gallium Freedreno
dengan kernel driver `msm`, EGL, OpenGL ES serta GBM. Resep tidak memilih LLVM,
Vulkan, OpenCL, X11, Wayland atau driver perangkat lain. Jalur CPU ORCA tetap
tersedia sehingga software renderer Mesa tidak diperlukan.

Buildroot merekam sumber, hash, patch dan teks lisensi setiap dependensi melalui
`legal-info`, kemudian ORCA menyertakannya dalam `licenses.tar`. Lisensi Mesa
mengikuti metadata upstream MIT, SGI dan Khronos, sedangkan libdrm memakai MIT.
LVM2 2.03.31 menyediakan `dmsetup` dan libdevmapper dengan opsi instalasi LVM
penuh dinonaktifkan. OpenSSL 3.5.10 menyediakan libcrypto bagi pemeriksaan
metadata partisi oleh helper. LVM2 mengikuti ketentuan GPL-2.0 serta LGPL-2.1 dan
OpenSSL mengikuti Apache-2.0. Keduanya memakai sumber serta checksum resep
Buildroot yang sama. Penemuan firmware perangkat berjalan baca saja. Otorisasi
firmware aman tetap dijalankan oleh firmware perangkat.

Pemeriksaan lokal membatasi pekerjaan pada konfigurasi Buildroot bersih serta
pengujian kontrak resep. Hasil konfigurasi tidak membuktikan kompilasi Mesa,
eksekusi ARM64 atau akselerasi GPU pada Topaz. Kompilasi sumber penuh dijalankan
di CI. Setelah artefak tersedia, verifikasi dependensi ELF, libgallium-26.2.8.so yang ditautkan oleh EGL/GBM, inventaris lisensi serta batas image ext4 256 MiB sebelum pengujian
perangkat.

## Jalur frame

Aplikasi dan System UI menghasilkan snapshot RGBA8 melalui raster CPU yang
sudah tersedia. Pada Topaz, helper sesi memeriksa identitas render node Adreno
610 dan kartu simpledrm yang terkait framebuffer ABL. Node yang ambigu atau
tidak cocok membuat compositor memilih fbdev. Hak akses node sementara mengikuti
UID/GID sesi orca dan dipulihkan ketika sesi berakhir.

Backend GPU memeriksa driver msm, renderer FD610 atau Adreno 610, dukungan EGL
serta DMA-BUF sebelum memakai GLES2 untuk komposisi. Buffer scanout linear memakai
pitch yang dibulatkan ke 64 byte. simpledrm masih menyalin hasilnya ke framebuffer
ABL melalui CPU. Implementasi produksi tidak melakukan glReadPixels.

Kegagalan inisialisasi atau presentasi mencoba memulihkan framebuffer semula,
lalu menggambar frame yang sama lewat CPU. Penantian fence EGL dan event page flip
masing-masing dibatasi satu detik. Jika pemulihan framebuffer gagal, compositor
melaporkan ORCA_NATIVE_GPU_FALLBACK_FAILED dan menghentikan presentasi. Panggilan
EGL, ioctl atau teardown driver masih dapat tertahan di kernel. Perilaku tersebut
memerlukan uji langsung pada Topaz.

## Firmware

SQE a630_sqe.fw mengikuti versi, digest dan lisensi dalam
[manifes firmware](../build/firmware/topaz.json). ZAP khusus perangkat dibaca
langsung dari modem atau vendor perangkat dengan mount baca saja serta noexec,
nodev dan nosuid. Pemetaan vendor memakai dm-linear readonly. Parser metadata
mengikuti [acuan format terkunci](../build/firmware/native-tools.json), memeriksa
checksum serta batas extent, dan hanya menerima metadata liblp 10.0 sampai 10.2
pada satu backing super. Snapshot serta layout multi-device belum didukung.

Layanan penemuan firmware dimulai setelah debug dan dibatasi 20 detik. Kegagalan
penemuan tetap mengizinkan boot UI CPU. Binary ZAP tidak disertakan dalam artefak
atau disalin ke komputer. Autentikasi shader tetap melalui kernel/PAS.

## Cakupan pengujian

Enam tes host memeriksa kebijakan perangkat, penolakan software renderer,
pergantian build CPU/GPU, fallback pada frame yang sama, batas tunggu dan shader
produksi. Shader diuji memakai EGL software terisolasi, termasuk alpha, orientasi
serta tekstur setinggi 2.400 baris. Tes tidak membuka node DRM perangkat.
Delapan belas regresi compositor serta pengulangan GPU ASan/UBSan lulus.
Parser dan layanan firmware mempunyai 17 tes host, termasuk delapan tes parser
yang juga lulus ASan/UBSan. Fixture tidak melakukan mount atau pemetaan perangkat
host. Kompilasi ARM64 penuh, akses firmware perangkat, akselerasi Adreno serta
pemulihan fallback di Topaz tetap memerlukan build dan uji fisik berikutnya.

Audit arsip sumber Mesa 26.2.8 mencocokkan SHA-256 dengan resep Buildroot,
kemudian memeriksa target Gallium, loader, EGL dan backend GBM. Pada versi ini,
EGL/GBM menautkan libgallium-26.2.8.so. Verifier rootfs memeriksa pustaka tersebut,
arsitektur ARM64 dan seluruh dependensi ELF-nya. Pemeriksaan ini tidak memerlukan
tautan driver msm_dri.so dari layout Mesa terdahulu.

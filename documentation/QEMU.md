# QEMU ARM64 native

Main menyediakan pengujian sistem dasar dan UI native pada mesin virt ARM64. Sesi tidak memasang disk host dan tidak memiliki NIC. Grafis memakai framebuffer virtio dengan raster CPU. Hasil ini tidak membuktikan GPU atau driver fisik Topaz.

## Menyiapkan artefak

Unduh rootfs, kernel dan alat host dari satu run [pipeline native](../.github/workflows/native-platform.yml), periksa checksum arsip dan gunakan checkout dari revisi yang sama. [Panduan build](BUILD.md) menjelaskan artefak serta batasnya.

~~~sh
python3 -B scripts/build/host_tools.py out/host-tools --unpack out/host/host-tools.tar.gz
./orca-qemu out/native out/kernel out/native-boot --host-tools out/host-tools
./orca-qemu out/native out/kernel out/native-ui --ui --host-tools out/host-tools
~~~

Perintah pertama memeriksa isi bundel sebelum alat dijalankan. Dua perintah berikut menjalankan pengujian headless, menyimpan log dan menghentikan VM setelah kriteria harness selesai. Direktori keluaran harus baru. Versi alat host dan sumbernya terikat pada manifes. Bundel host bergantung pada ABI Linux runner yang membangunnya.

## Membaca hasil

Uji konsol memerlukan dua cold boot sampai OpenRC default serta alat Core yang benar. Uji UI memakai masukan sentuh QMP untuk membuka layar awal, Beranda, Kalkulator, hasil 1+2 dan Setelan. Lima berkas PPM menjadi tangkapan layar guest sesungguhnya. Parser fixture pada tes unit tidak dihitung sebagai hasil emulasi.

~~~sh
./orca-qemu out/native out/kernel out/native-boot --verify
./orca-qemu out/native out/kernel out/native-ui --ui --verify
~~~

Layar pembuka belum memakai autentikasi. Aplikasi dalam pengujian ini memakai root melalui flag laboratorium eksplisit pada VM tanpa data. Jangan memakai profil laboratorium ini untuk dokumen pribadi atau sebagai sandbox aplikasi.

## Bukti terdahulu

Pratinjau Qt dan pengujian layanan dari sistem terdahulu tersimpan dalam riwayat Git dan [laporan integrasi](INTEGRATION.md). Keberhasilan sistem itu tidak menggantikan boot profil native.

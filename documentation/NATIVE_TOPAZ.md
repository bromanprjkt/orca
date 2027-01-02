# Native Topaz

Profil ini menghubungkan sistem dasar dari sumber dengan port Linux Topaz yang
dipelihara ORCA. Hasilnya berupa image laboratorium offline. Tidak ada operasi
USB, mount host, penulisan partisi atau flashing dalam pipeline ini.

## Susunan

| Bagian | Kontrak |
|---|---|
| Kernel | Port Topaz yang sama, konfigurasi root UFS ext4 dan prasyarat memfd serta PTY. Firmware GPU mengikuti manifes terpisah. |
| Boot | Kontainer v4 tanpa tanda tangan. DTB aktif berasal dari ABL. DTB fixture dipakai untuk pemeriksaan build. |
| Rootfs | ext4 256 MiB dengan identitas ORCA, OpenRC dan userspace ARM64 dari sumber. |
| Akun | Root terkunci. Akun orca 1000 dengan GID 1000, home 0700 dan login dinonaktifkan. |
| Tampilan | Compositor C++20 mencoba komposisi Adreno melalui GLES2 dan DMA-BUF. Raster aplikasi tetap CPU. fbdev menjadi fallback. |
| Status | Build 53290198865 mencapai root rw pada pengujian fisik. Run 53303771607 lulus CI tetapi berhenti sebelum rootfs dan mengalami reset berulang di Topaz. Koreksi UART FIFO dan penanda probe menunggu uji ulang. |

Kernel mengaktifkan orca.native_topaz_lab=1 secara eksplisit. Init memeriksa
board Khaje 518, varian NFC, partisi userdata, pengendali UFS serta root ext4
baca saja sebelum remount. Nama node DT boleh mempertahankan nama downstream.
Identitas perangkat dan alamat supplier tetap diperiksa. Pemindaian board dibatasi
1.024 entri untuk mencakup device tree downstream Khaje yang besar sekaligus
menolak duplikat ST21.

Nomor perangkat root dicocokkan melalui mountinfo, sysfs, partisi userdata,
pengendali ufshcd-qcom dan stat pada root. Pemeriksa menerima penomoran SCSI
legacy serta nomor dinamis partisi, termasuk major 259. Nomor major tetap
tidak dipakai sebagai bukti identitas pengendali.

Helper sesi memilih framebuffer simpledrm 1080 × 2400 dan input yang cocok
dengan driver serta DT-nya. Registrasi platform-data topaz-bootfb tidak memiliki
of_node. Helper memeriksa binding serta resource 0x5c000000–0x5cefffff melalui
/proc/iomem. Perangkat platform tidak menyediakan atribut sysfs resource.
Hak node diberikan sementara sebagai root:orca. Framebuffer bermode 0660,
input 0440. Render node Adreno dan kartu simpledrm yang lolos identifikasi
memakai mode 0660 selama sesi. Kegagalan identifikasi GPU tetap mengizinkan
jalur CPU. Pemulihan izin memakai descriptor yang dipin. Helper menurunkan
semua UID/GID ke 1000, menghapus grup tambahan dan memakai no_new_privs sebelum
menjalankan compositor. Akun sesi tidak menjadi pemilik node perangkat.

Pesan PROCESS_STARTED hanya mencatat peluncuran proses. Keberhasilan tampilan
memerlukan frame System UI dan pengujian langsung. Lock awal tidak memakai PIN,
semua aplikasi memakai UID sesi yang sama, dan aplikasi belum memiliki sandbox.

## Build dan pemeriksaan

Kompilasi penuh dijalankan oleh [workflow native](../.github/workflows/native-platform.yml).
Tahap topaz-kernel serta topaz-bundle terpisah dari kernel virt dan uji QEMU.
Gunakan checkout yang sama dengan artefak ketika memeriksa ulang input.

~~~sh
python3 -B scripts/build/native_topaz_kernel.py out/topaz-kernel --verify
python3 -B scripts/build/native_topaz.py out/console/native out/topaz-kernel out/topaz --verify
(cd out/topaz && sha256sum --check SHA256SUMS)
~~~

Perakitan menghasilkan userdata.ext4, boot.img, filesystem.json, manifest.json
dan SHA256SUMS. Pemeriksa mencocokkan seluruh nama direktori, kepemilikan, mode,
tujuan symlink serta digest berkas dalam ext4. e2fsck baca saja memeriksa
konsistensinya. Image boot harus berisi Image kernel yang cocok dan masih berada
dalam batas memori konservatif ABL. Pemeriksaan format tidak memberi izin boot.

Uji ringan dapat dijalankan tanpa ponsel.

~~~sh
python3 -B -m unittest discover -s tests/unit -p 'test_native_topaz*.py'
python3 -B -m unittest discover -s tests/unit -p test_native_terminal.py
~~~

Fixture read-only memeriksa parser board, akun, UFS, framebuffer dan input.
Image ext4 kecil dibuat sebagai berkas biasa untuk menguji pemeriksa isi serta
penolakan manipulasi. Fixture tidak menjalankan ioctl perangkat atau membuktikan
sesi pada ponsel. Lihat [definisi hasil](TESTING.md#status) dan
[laporan integrasi](INTEGRATION.md).

## Batas hardware

Objek driver GPU, radio, audio dan sensor yang ada tetap dikompilasi dan dicatat.
Hal tersebut belum membuat perangkat tersedia bagi aplikasi native.
[Backend GPU native](NATIVE_GPU.md) serta fallback CPU sudah diimplementasikan
dan diuji pada host. Penemuan ZAP perangkat memakai mount baca saja setelah
debug dimulai, dengan tenggat 20 detik. SQE bersama disertakan berdasarkan
checksum dan lisensi terkunci. Autentikasi ZAP tetap melalui kernel/PAS.
Eksekusi GPU native dan pemulihan boot pada Topaz masih memerlukan uji fisik.
Worker modem memakai firmware perangkat yang dipasang baca saja, validator
MDT64 dan autentikasi kernel/PAS. Worker ini terpisah dari startup UI dan
dibatasi 45 detik. Pengikatan modem dan hasil start setelah koreksi masih
memerlukan uji fisik. Layanan Wi-Fi/Bluetooth, ALSA, kamera, sensor, kompatibilitas
Wayland/XWayland serta Android belum diaktifkan pada profil native.
Hasil fisik Qt lama tetap dicatat pada revisi asalnya.

UART Bluetooth memakai mode FIFO khusus Topaz karena adaptor input menghapus
pemetaan IOMMU wrapper QUP. Port tetap non-console ttyHS dengan flow control.
Mode DMA upstream tetap tersedia untuk compatible UART lain. Jalur FIFO
membaca byte biner meskipun konsol serial tidak dikompilasi. Penanda probe
Bluetooth dan UART ditulis sebelum rootfs untuk membantu menelusuri kegagalan
boot. Koreksi ini belum membuktikan reset fisik teratasi.

## Diagnosis sebelum OpenRC

Jika init menolak board atau root, penanda ORCA_NATIVE_TOPAZ_INIT_FAILED menyebut
stage yang tetap. Root yang ditolak tetap baca saja. PID 1 mencoba menyiapkan
tmpfs /run dan menjalankan protokol USB lab yang sama tanpa shell interaktif.
Penanda diulang ke konsol dan ring kernel setiap sepuluh detik. Daemon protokol
berjalan sebelum snapshot sehingga pembacaan sysfs yang tertahan tidak menahan
HELLO. STATUS serta SNAPSHOT dapat melaporkan belum tersedia sampai pekerja
selesai. Kegagalan proc, sysfs, executable atau transport masih dapat menghalangi
diagnosis. Pengujian fixture tidak membuktikan transport USB fisik pulih.

Koreksi setelah uji fisik 53281242535 menambahkan reason tetap untuk profil,
board, mountinfo, filesystem, nomor perangkat, jalur UFS, driver, partisi dan
stat root. Init menyalin hanya hasil helper yang dikenali ke ring kernel dan
mengulang alasan saat gagal. Path, isi properti serta pesan loader tidak disalin.
BusyBox stat dengan format -c dan timeout disertakan secara eksplisit. Layanan
orca-native-check menguji metadata executable, jalur sukses timeout dan
penghentian sleep sebelum menandai Core siap. Uji boot ARM64 menjalankan
applet sebenarnya. Uji shell host memakai fixture perintah dan memiliki
lingkup verifikasi terpisah.

Kegagalan preflight sesi disimpan dalam log sebelum daemon dibuat. USB
melaporkan alasan pemeriksaan, penanda OpenRC dari layanan tetap, hasil
penemuan ZAP dan tahap worker modem. Penanda started adalah keadaan OpenRC.
Fungsi perangkat tetap memerlukan bukti tersendiri. Log ini tidak memberikan
shell atau endpoint untuk menjalankan perintah arbitrer.

# Pengujian dan kriteria penerimaan

> Bagian yang menyebut shell Qt, APK atau perintah rakitan lama merupakan catatan sistem transisi. Implementasi itu sudah dikeluarkan dari main. Gunakan [build sumber](BUILD.md), [QEMU native](QEMU.md) dan [rencana migrasi](PLATFORM_MIGRATION.md) untuk alur aktif. Hasil terdahulu tetap berlaku pada revisi yang dicatat.

Setiap hasil menyebutkan target, revisi sumber, versi alat, konfigurasi dan jenis uji. [Laporan integrasi](INTEGRATION.md) memisahkan hasil kompilasi, emulasi dan observasi perangkat.

## Fondasi native

Uji ini membedakan Core serta raster referensi dari UI Qt transisi. Jalankan sebagai pengguna biasa.

```sh
python3 -B -m unittest discover -s tests/unit -p test_orca_power.py
python3 -B -m unittest discover -s tests/unit -p test_orca_graphics.py
python3 -B -m unittest discover -s tests/unit -p 'test_native_*.py'
make -C core
make -C graphics
python3 -B scripts/build/native_base.py out/native-config --configure-only
python3 -B scripts/build/native_base.py out/native-config --verify
```

Konfigurasi saja tidak mengompilasi toolchain atau program ARM64. Kompilasi penuh berada pada [workflow native](../.github/workflows/native-platform.yml). Pemeriksaan artefak menilai ELF PIE ARM64, loader serta closure musl, akun root terkunci, runlevel, header dan simbol pustaka Framework. Fixture ELF unit hanya menguji struktur parser dan tidak dieksekusi.

Setelah artefak sumber serta kernel dari revisi yang sama tersedia, uji boot memakai dua cold boot `virt` tanpa disk atau jaringan.

```sh
python3 -B scripts/build/native_boot.py out/native out/kernel out/native-boot
python3 -B scripts/build/native_boot.py out/native out/kernel out/native-boot --verify
```

Harness memeriksa keterikatan isi tar/CPIO dan menunggu eksekusi Core serta penanda OpenRC `default`. VM dihentikan dari host. Hasil ini belum menilai reboot/shutdown tamu, UI, akselerasi GPU atau driver ponsel. Log gagal tetap disimpan. `framework.tar` belum menjadi SDK lengkap dan `rootfs.cpio.gz` merupakan media uji sementara. [Profil native Topaz](NATIVE_TOPAZ.md) menyediakan perakitan ext4 UFS offline tersendiri. Boot fisik dan penerimaan profil tersebut masih memerlukan pengujian.

Uji grafis native memakai executable sumber yang sama, virtio-gpu, virtio-tablet serta QMP. Setelah dua boot konsol lulus, jalankan `python3 -B scripts/build/native_ui_boot.py out/native out/kernel out/native-ui-boot`. Harness memeriksa presentasi lock pertama, sentuh unlock, proses Kalkulator terpisah, hasil 1+2, gesture Home dan Setelan. Lima screenshot harus memuat warna UI serta transisi yang sesuai. Piksel hasil digit 3 diperiksa terhadap glyph native. Konsol, hash input, hash screenshot serta batas sesi root laboratorium disimpan. Pengujian ini memakai raster CPU dan tidak membuktikan GPU atau keamanan produksi.

## Native Topaz dan Terminal

Uji `test_native_topaz.py` membuat image ext4 kecil sebagai berkas biasa. Pemeriksa membandingkan nama entri, isi, symlink, pemilik dan mode, lalu menolak perubahan payload, akun serta entri tersembunyi. Fixture `test_native_topaz_session.py` hanya membaca pohon uji untuk kontrak board, NFC, UFS, framebuffer dan input. Fixture tidak memberi akses perangkat atau menjalankan penurunan hak pada ponsel.

Uji Terminal menjalankan shell PTY nyata pada host non-root. Kasus mencakup pengetikan, Ctrl-C, foreground process group, penghentian dan reaping serta penolakan root. Pengujian launcher memeriksa perpindahan Kalkulator, Home dan Terminal memakai proses terpisah. Uji ARM64 grafis awal memakai sesi root laboratorium sehingga tidak menjalankan Terminal. Terminal tetap menolak root pada seluruh profil.

## Status

Laporkan satu status implementasi dan satu status verifikasi untuk setiap fungsi. Gunakan `NOT_STARTED` saat pekerjaan belum dimulai, `IN_PROGRESS` selama pengembangan, `IMPLEMENTED` saat lingkup kode terpenuhi, atau `BLOCKED` bila suatu prasyarat menghalangi pekerjaan.

| Verifikasi | Bukti minimum |
|---|---|
| `NOT_TESTED` | Belum ada uji yang berlaku untuk target tersebut. |
| `COMPILED` | Kompilasi target berhasil dan keluaran sesuai format. |
| `UNIT_TESTED` | Uji fungsi atau modul terisolasi lulus. |
| `INTEGRATION_TESTED` | Interaksi antarkomponen memenuhi kontrak yang diuji. |
| `EMULATOR_TESTED` | Fungsi berjalan di lingkungan emulasi yang disebutkan. Bedakan QEMU user dan QEMU system. |
| `PHYSICAL_DEVICE_TESTED` | Uji dilakukan pada unit fisik yang teridentifikasi. Sertakan hasil lulus atau gagal. |
| `VERIFIED` | Seluruh kriteria penerimaan untuk fungsi dan target itu terpenuhi. |

Untuk riset perangkat, tandai sumber tertulis sebagai `VERIFIED_SOURCE`, pembacaan unit sebagai `OBSERVED_ON_DEVICE`, dan build dengan log serta artefak yang diperiksa sebagai `BUILD_VERIFIED`. Gunakan `PHYSICAL_DEVICE_VERIFIED` setelah uji fungsi fisik lulus. Bedakan dugaan `HYPOTHESIS`, kekurangan data `UNKNOWN` dan hambatan `BLOCKED`.

## Pemeriksaan dasar

```sh
python3 -B -m unittest discover -v -s tests/unit
actionlint .github/workflows/*.yml
shellcheck tests/boot/*.sh system/hardware/inventory.sh system/userdebug/*.sh
shellcheck -s sh scripts/validation/topaz_boot.sh
git diff --check
```

[Uji dokumentasi](../tests/unit/test_docs.py) memeriksa tujuan tautan relatif, judul bagian dan pasangan pagar blok kode. [Panduan build](BUILD.md) memuat pemeriksaan ELF dan rootfs. Verifikasi arsip asli sebelum menilai hasil uji negatif. Pertahankan log kegagalan saat ada perbedaan checksum atau konfigurasi.

## Rootfs Topaz pada UFS

Jalankan [verifikasi artefak](USERDEBUG.md#verifikasi-artefak) untuk satu revisi, nomor run dan percobaan. Uji negatif mencakup konfigurasi initramfs, partisi atau pengendali berbeda, direktori profil dengan pemilik keliru dan pasangan artefak yang tidak sesuai. Pemeriksaan libfdt memakai data uji untuk mengubah clock, regulator, IRQ dan jalur DMA satu per satu.

Sebelum root tersedia, periksa [ringkasan konsol](USERDEBUG.md#diagnosis-sebelum-openrc) dari `ORCA Topaz pre-init` hingga `ORCA UFS DT`. Jika muncul `overlay applied`, periksa registrasi RPM, PM6125, SMMU, jalur interconnect serta perangkat SCSI. Jika muncul kode kesalahan, catat nama pemeriksaan yang gagal dan pesan `deferred probe pending` terkait. Kernel menjadwalkan laporan probe tertunda setelah 10 detik. Batas `rootwait` untuk penemuan partisi adalah 30 detik.

Pada penolakan jumlah SMMU, cocokkan `ORCA SMMU DT` dengan jumlah efektif pada log driver. Uji libfdt harus menerima properti override hilang dan satu sel positif, serta menolak nilai nol, properti kosong dan beberapa sel. Uji pembatas memastikan nilai efektif tidak melampaui jumlah perangkat keras, override atau batas akses port. Pemeriksaan MMIO, IRQ, jalur interconnect, endpoint SDE dan bank aktif tetap wajib. `unknown-block(0,0)` tanpa disk SCSI terdaftar menunjukkan bahwa kernel belum menemukan perangkat root. Penghapusan ext4 tidak memperbaiki tahap enumerasi ini.

Uji pemilihan log memeriksa pesan gagal, probe tertunda, pesan normal, endpoint USB dan salinan diagnosis sendiri. Setelah boot gagal, ringkasan probe serta kesalahan penyedia harus tetap terbaca menjelang panic. Pembatas laju DWC3 hanya mengurangi pengulangan pesan. Ia tidak menjadi bukti perbaikan enumerasi USB atau DMA.

Uji overlay penyimpanan menjalankan DTBO yang dibuat dari sumber produksi pada fixture libfdt. Node konteks SDE vendor harus nonaktif setelah penerapan, sementara deskripsi stream layar tetap utuh. Host UFS, USB dan SMMU harus tetap aktif dengan referensi IOMMU semula. Jalankan juga validator handoff untuk memastikan entri layar yang dipertahankan tetap tidak dapat dialokasikan ulang. Kelulusan fixture belum membuktikan registrasi SMMU atau transfer UFS pada perangkat.

Bukti boot fisik harus mencakup penemuan host UFS, tabel GPT, pemasangan ext4 pada `/`, penanda `ORCA userdebug | root=PARTLABEL=userdata | ext4 rw` dan OpenRC `default`. Untuk menerima persistensi, periksa kembali berkas uji setelah reboot pada sistem yang sama. Pengujian ini memerlukan persiapan pemulihan dan persetujuan perangkat tersendiri.

## Antarmuka dan kegagalan boot

Siapkan [paket QEMU](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/documentation/QEMU.md#merakit-pratinjau). Gunakan direktori baru untuk tiap pengujian. Pemeriksaan `--verify` membaca hasil yang sudah ada.

```sh
python3 -B tests/integration/qemu_preview_test.py out/qemu-orca out/preview-test --gtk
python3 -B tests/integration/qemu_preview_test.py out/qemu-orca out/preview-test --gtk --verify
python3 -B tests/integration/qemu_preview_test.py out/qemu-orca out/preview-network --network
python3 -B tests/integration/qemu_preview_test.py out/qemu-orca out/preview-network --network --verify
python3 -B tests/integration/qemu_boot_failure.py out/qemu-orca out/failure-test
```

[Uji gestur](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/integration/qemu_preview_test.py) mengirim input melalui QMP privat dan memeriksa log serta sembilan tangkapan layar, termasuk layar kunci sebelum usapan pertama. Opsi `--network` menambah tiga tangkapan layar saat Ethernet dinonaktifkan, tersambung lewat DHCP dan dinonaktifkan kembali. Log serial harus membuktikan urutan dan penerimaan lease. [Uji kegagalan](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/integration/qemu_boot_failure.py) memakai media Qt sementara yang kosong dan baca saja. Konsol serta layar harus menunjukkan kegagalan pemasangan SquashFS. Pemeriksa boot normal harus menolak log tersebut.

## Interval frame antarmuka

Halaman Tentang ponsel membaca CPU online dari sysfs dan API rendering dari Qt. Setelah navigasi, gestur tepi dan scroll, periksa jumlah sampel, median, P95 serta jumlah interval melebihi 16,67 ms. Pengumpul menyimpan maksimal 240 interval `frameSwapped` dan 240 durasi fase render Qt. Scroll yang masih bergerak sesudah jari dilepas tetap diukur. Jeda antargerakan tidak masuk ke sampel. Data hilang ketika shell berakhir.

Durasi render memakai sinyal `beforeRendering` sampai `afterRendering`. Pemakaian CPU proses membandingkan waktu CPU dengan waktu nyata selama pengumpulan. Nilai 100% berarti pemakaian satu inti penuh dan dapat melebihi 100% bila beberapa thread berjalan. Waktu salin framebuffer, scanout panel, frekuensi CPU dan suhu perlu dinilai melalui bukti tersendiri.

Pada jalur Adreno, pengumpul fase Qt dipasang sebelum callback presenter. Dua baris `ORCA present` melaporkan median serta P95 untuk penyerahan GL, tunggu GPU, ioctl KMS dan tunggu event flip. Sampel pertama yang mengalokasikan buffer tidak masuk statistik. Penyerahan GL mencakup eksekusi perintah scene Qt yang tertunda. Tunggu GPU mencakup scene serta blit, dan tunggu flip dapat mencakup penyalinan simpledrm. Masing-masing fase dibatasi 240 sampel saat gerakan aktif. Angka ini belum mengukur scanout panel. Pada build 53116858329, urutan callback lama membuat nilai render turut mencakup seluruh presenter.

Sesi Topaz mengaktifkan `--performance-cores`. Pemilihan membaca `cpu_capacity` untuk setiap CPU dalam affinity yang diizinkan scheduler. Hanya CPU berkapasitas tertinggi yang dipilih ketika seluruh nilai tersedia dan heterogen. Data hilang, kapasitas seragam atau penolakan scheduler mempertahankan affinity semula. Bandingkan sesi dengan dan tanpa opsi ini pada image yang sama sebelum menyimpulkan perbaikan. Tidak ada perubahan governor, frekuensi atau tegangan oleh opsi tersebut.

`frameTiming` pada Qt Test memeriksa statistik, penerimaan sinyal frame dan penghentian pengumpulan. `previewWithoutTerminal` memeriksa ukuran sumber wallpaper dalam koordinat logis, termasuk ketika pengujian memakai skala 3. `navigationSample` menjalankan sepuluh siklus buka-tutup dan melaporkan RSS serta interval. Hasil offscreen berlaku pada target dan backend pengujian.

`keyboardEditing` menguji penggantian seleksi, Shift, hapus berulang, clipboard, batas kolom dan pembuatan folder pada jendela sempit. `motionChoreography` memeriksa titik awal aplikasi, pelepasan papan ketik dan opsi pengurangan gerakan. `deviceKeys` menguji penahanan tombol serta perampingan indikator volume. `displayControls` memakai direktori backlight sementara dan objek mixer uji untuk memeriksa pembacaan kembali, penolakan nilai di luar rentang, slider vertikal dan keadaan tidak tersedia. Fixture tersebut tidak mengubah perangkat keras komputer dan tidak membuktikan driver audio atau backlight Topaz. Kasus yang sama masuk pengujian silang ARM64 pada Wayland.

Penerimaan 60 Hz memerlukan pengukuran fisik yang berulang pada Topaz, termasuk animasi, scrolling, latensi sentuhan, kondisi suhu dan beban aplikasi. `frameSwapped` tidak mengukur waktu scanout, latensi sentuhan hingga piksel atau tearing. Nilai refresh yang dilaporkan Qt saja tidak cukup untuk menyatakan 60 Hz stabil.

## Log USB Topaz

Profil pengembangan memakai CDC ACM dan protokol ORCA sendiri. Klien host mengutamakan terminal CDC ACM. Jika terminal belum tersedia, mode `auto` mencoba USBFS Linux melalui pustaka standar Python dan ioctl USBDEVFS. Transport USBFS tidak memerlukan modul `cdc_acm` pada host. Target tidak menjalankan shell atau layanan ADB.

```sh
./orca-debug devices
./orca-debug
./orca-debug report --wait 60 --output /var/tmp/orca-report.log
./orca-debug status --wait 120
./orca-debug snapshot --output /var/tmp/orca-snapshot.log
./orca-debug logs --follow 60 --output /var/tmp/orca-kernel.log
./orca-debug frames
./orca-debug input
./orca-debug status --transport usbfs --wait 120
./orca-debug status --transport tty --port /dev/ttyACM0
```

`report` meminta `STATUS`, `SNAPSHOT`, `KERNEL`, `FRAMES` dan `INPUT` melalui satu koneksi setelah `HELLO`. Bagian `UFS root` pada `SNAPSHOT` memuat mode pemasangan ext4 dan nama driver pengendali serta PHY jika tersedia. Klien memeriksa penanda awal dan akhir snapshot, lalu menampilkan dan menyimpan laporan setelah kelima balasan lengkap. Layanan memperbarui berkas diagnostik setiap lima detik. Dua bagian laporan dapat merekam waktu yang berbeda.

Tanpa argumen, klien menjalankan `report` dengan waktu tunggu awal 30 detik. Percobaan koneksi ulang berlaku pada kedua transport dan seluruh perintah diagnosis sebelum hasil pertama selesai. Snapshot menyertakan kebijakan CPUFreq, waktu sistem dan waktu shutdown tersimpan. Waktu tersimpan pada image baru hanya batas awal perkiraan, bukan bukti sinkronisasi NTP.

Saat USBFS terputus atau izin udev belum tersedia, klien membuang laporan parsial dan mengulang dari `HELLO` selama batas `--wait`. Gunakan `--wait 0` untuk satu percobaan. Batas `--timeout` berlaku per permintaan. Kesalahan validasi protokol langsung menghentikan proses. Pada `--follow`, pengulangan koneksi hanya berlaku sebelum laporan pertama selesai.

Kesalahan sementara `EAGAIN` saat penemuan atau perebutan akses awal juga memakai batas `--wait`. Transfer control dan bulk USBFS mengulang `EAGAIN` dengan tenggat permintaan semula. Balasan `UNAVAILABLE` selama laporan pertama belum lengkap mengulang negosiasi sampai tenggat penemuan. Ini memungkinkan daemon menjawab `HELLO` sebelum berkas diagnosis pertama selesai dibuat. Balasan `ERROR` dan pelanggaran format tetap langsung gagal. Kunci akses eksklusif tetap berlaku dan laporan parsial tidak dipublikasikan.

Klien memerlukan antarmuka `0525:a4a7` dan izin akses terminal atau node USB host. `--port` memilih transport terminal dan menonaktifkan fallback USBFS. USBFS memerlukan tepat satu kandidat perangkat karena klien tidak menampilkan nomor bus, alamat perangkat atau nomor seri untuk memilih unit. Penolakan izin baca/tulis dilaporkan tanpa memuat modul atau mengubah izin secara otomatis. Berkas keluaran harus baru dan dibuat dengan mode `0600`. Jangan menyimpan dump mentah atau identitas unit. Layanan belum diautentikasi dan hanya ditujukan untuk image pengembangan.

Pada host dengan systemd-logind dan sesi lokal aktif, [aturan udev sementara](../scripts/validation/70-orca-usb-session.rules) memberi akses USBFS kepada pengguna sesi tersebut. Aturan mencocokkan ID dan pasangan antarmuka CDC ACM. Perangkat lain dengan karakteristik yang sama juga dapat cocok. Jika akses ditolak, tinjau aturan, jalankan perintah berikut lalu sambungkan kembali kabel. Aturan di `/run` hilang saat host dimulai ulang.

```sh
sudo install -D -m 0644 scripts/validation/70-orca-usb-session.rules /run/udev/rules.d/70-orca-usb-session.rules
sudo udevadm control --reload-rules
```

USBFS memeriksa konfigurasi aktif, descriptor CDC ACM, union control/data, endpoint notifikasi dan pasangan bulk. Descriptor serta alternate setting dibaca ulang saat koneksi dibuka. Klien mengklaim interface yang bebas, menaikkan DTR untuk koneksi diagnostik dan melepaskannya saat selesai. Klien tidak melepas driver kernel, mengganti konfigurasi atau alternate setting, mereset USB, maupun meminta reboot perangkat. Handshake `HELLO` wajib cocok sebelum perintah diagnosis dikirim melalui kedua transport. ID USB saja belum membuktikan identitas layanan ORCA.

Uji unit menjalankan daemon C dan klien Python melalui terminal virtual. Fixture descriptor dan mock ioctl memeriksa framing, batas waktu, transfer parsial, perangkat terputus, driver yang sudah menguasai interface, izin serta ketidakcocokan descriptor dan `HELLO`. Struktur ctypes dan nomor ioctl dibandingkan dengan header Linux host. Uji ini tidak membuktikan enumerasi atau komunikasi USBFS pada ponsel. Error `device descriptor read/64, error -71` terjadi sebelum pemilihan transport dan tetap memerlukan pemeriksaan koneksi serta jalur USB target.

Keberhasilan memerlukan enumerasi fisik, handshake `HELLO` yang cocok, serta balasan `STATUS` dan `SNAPSHOT` tanpa error transfer. `ORCA_USB_LOG_BEGIN` dan `ORCA_USB_LOG_END` membatasi isi snapshot. Untuk layar, cocokkan `presentation drm-dumb`, ikatan simpledrm dan statistik render. Untuk input, cocokkan perangkat PMIC, IRQ dan penghitung FTS dengan gerakan serta penekanan fisik. Kenaikan penghitung atau nilai refresh Qt belum membuktikan 60 Hz maupun scanout tanpa tearing.

## Layanan perangkat dan layar kunci

Jalankan [uji D-Bus](https://github.com/bromanprjkt/orca/blob/de619145cc845f82a56502ae8b1727c87e7738fb/tests/ui/mobile_bus.cpp) dari root repositori dengan Qt 6, `qmake6` dan `dbus-run-session`. Alamat sistem hanya diganti untuk proses uji di bus privat. Endpoint pengujian memeriksa bentuk pesan, profil jaringan sementara, konfirmasi Bluetooth, pembatalan dan respons sidik jari.

```sh
mkdir -p out/mobile-test
(
    set -e
    cd out/mobile-test
    qmake6 ../../tests/ui/mobile_bus.pro
    make -j2
    dbus-run-session -- sh -c 'export DBUS_SYSTEM_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"
        exec ./orca-mobile-test'
)
```

Untuk pengujian fisik setelah [prasyarat](RELEASE.md#prasyarat-uji-fisik) terpenuhi, periksa setiap fungsi secara terpisah.

1. Sesudah log boot, pastikan Beranda, daftar notifikasi dan Pusat Kontrol tidak dapat diakses sebelum membuka kunci. Uji PIN keliru, jeda, PIN benar dan persistensi setelah reboot. Coba sidik jari sesudah autentikasi PIN pertama hanya jika sensor tersedia.
2. Bandingkan tanggal, jam dan notifikasi pada `Asia/Jakarta`, `Asia/Kathmandu`, zona dengan waktu musiman serta offset negatif. Uji format 12 dan 24 jam.
3. Bandingkan `./orca-debug snapshot` dengan jumlah adaptor yang terlihat di Setelan. Untuk Wi-Fi pisahkan deteksi, asosiasi, DHCP dan akses jaringan. Untuk seluler periksa SIM, registrasi dan koneksi data dengan izin operator. Untuk Bluetooth uji penolakan kode, persetujuan, pembatalan saat terkunci dan penyambungan ulang. Hindari pencatatan alamat radio atau identitas SIM.
4. Cocokkan persentase, tegangan, siklus, daya USB dan fase pengisian dengan pembacaan independen. Verifikasi batas arus dan proteksi suhu secara terpisah sebelum menguji pengisian berkepanjangan.

## Verifikasi akselerasi GPU Topaz

Uji libfdt GPU memakai clock KGSL dari referensi Khaje dan menolak indeks GCC yang keliru. Kompilasikan fixture serta overlay dari sumber produksi yang sama sebelum menjalankan `topaz_gpu_fdt_test.c`. Uji mencakup reservasi ZAP yang dipindahkan ABL, ketiadaan simbol, mutasi resource dan penonaktifan konteks KGSL lama. Menjalankan fixture baru dengan DTBO lama dapat gagal sebelum tahap yang diuji.

`test_firmware_tools.py` memeriksa keluaran tabel liblp dan argumen pemanggilan pemetaan vendor. Uji pemanggilan menjalankan potongan shell produksi dengan fungsi pengganti yang membaca berkas tabel posisi. Uji ini berjalan tanpa akses perangkat blok. Keberhasilan `dmsetup`, pemasangan vendor serta autentikasi shader tetap diperiksa langsung pada Topaz.

Uji tambahan memeriksa opsi tanpa sinkronisasi udev pada alat privat, tenggat perintah, pembersihan resource milik layanan dan urutan USB sebelum pencarian firmware. Uji hanya melepaskan mount serta pemetaan buatan fixture. Untuk kasus boot tertahan, cocokkan penanda `USB diagnostics started`, `Device firmware discovery started` dan hasil pencarian dalam bagian Boot laporan USB. Pembacaan kernel saja belum membuktikan OpenRC atau Qt telah dimulai.

Snapshot mencatat jumlah antarmuka termal, IIO, ALSA, radio, RPMsg serta SoundWire, status remoteproc yang diizinkan dan ikatan supplier pada alamat board tetap. Setiap kategori dibatasi 16 entri dan penanda `limited` menunjukkan daftar yang dibatasi. Suhu hanya dibaca dari driver termal yang diizinkan. Penghitung kesalahan kernel dibatasi 16 per kategori dan bernilai `unknown` jika sumber log tidak dapat dibaca. Jumlah tersebut menggambarkan pesan yang masih tersimpan dalam ring buffer. Baris `hardware_probe` meneruskan kategori, alasan dari daftar tetap dan errno numerik. Duplikat dihapus dengan batas empat kombinasi per subsistem. Baris ring buffer mentah, jalur firmware, kalibrasi, nama perangkat radio dan pengenal unit tidak disertakan.

Bagian `GPU frequency` membaca devfreq hanya dari Adreno pada alamat board `5900000`, dengan pemeriksaan supplier tunggal. Frekuensi saat ini, batas minimum/maksimum, governor dan status runtime dibaca tanpa menulis kebijakan. Supplier hilang, tidak terikat atau ambigu dilaporkan terpisah. Atribut yang memuat teks bebas atau angka di luar format ditolak.

Bagian `Thermal control` membaca zona virtual berdasarkan daftar nama Khaje, Bengal dan PM6125 yang dikunci. Suhu, trip, hysteresis serta pemetaan ke cooling device hanya menerima nilai teknis terbatas. Maksimum 16 zona, 16 trip dan 16 pemetaan per zona, dengan anggaran keseluruhan 32 trip dan 32 pemetaan, menjaga ukuran balasan protokol. State hanya dibaca dari cooling CPU0 dan CPU4. Fixture maksimum memeriksa keluaran di bawah 12 KiB, dan fixture FIFO memastikan atribut selain berkas sysfs biasa dilewati. Referensi vendor meminta state 7 untuk CPU0 pada trip 0 PM6125. Error fisik `-22` masih memerlukan pencocokan `max_state` pada perangkat sebelum batas cooling diubah. Tidak ada suhu trip atau proteksi yang dinonaktifkan.

Supervisor menjalankan daemon sebelum pekerja snapshot tunggal. Uji fixture memblokir pekerja pada FIFO, memastikan `HELLO` tetap menerima balasan dan `SNAPSHOT` melaporkan `UNAVAILABLE`, serta memeriksa tidak ada daemon atau pekerja ganda pada beberapa putaran supervisor. Bukti ini berlaku pada proses native uji dan belum membuktikan stabilitas transport USB fisik.

Bagian `Battery and charging` mencatat binding SE1 `0x04a84000` dan dua client pada bus itu tanpa bergantung pada nomor adaptor Linux. Antarmuka `power_supply` yang hilang mendapat status `absent`. Atribut yang ada tetapi gagal dibaca atau berada di luar batas mendapat status `unreadable`. Hanya kapasitas, tegangan, jumlah siklus, daya USB dan status pengisian yang diteruskan. Fixture menolak client dari SE2, status vendor bebas, angka di luar batas dan alamat yang ambigu. Nomor seri serta kalibrasi tidak dibaca. Hasil `Charging` perlu pengukuran fisik tersendiri untuk menetapkan arus pengisian serta proteksi suhu.

Profil `userdebug` memilih DRM MSM dan GPUCC. Pemeriksaan objek serta pemuatan pustaka ARM64 tidak mengukur eksekusi GPU. Kumpulkan bukti berikut.

1. Cocokkan GPUCC Zonda/Lucid, clock GCC, domain CX/GX, rail CX/MX, interconnect, IOMMU serta speedbin dengan Khaje. Pertahankan konfigurasi panel IPS pengganti selama jalur panel belum dikenal.
2. Verifikasi asal, checksum dan lisensi firmware SQE serta ZAP sebelum menambahkannya ke payload. Periksa kembali anggaran pemuatan ABL sesudah setiap perubahan runtime.
3. Pastikan driver `msm` menyediakan node render dan dapat mengirim pekerjaan GPU melalui Mesa Freedreno. Rekam nama renderer, hasil rendering dan penyelesaian pekerjaan GPU. Keberadaan node saja belum membuktikan pekerjaan berhasil.
4. Jalankan shell memakai jalur EGL/GLES yang telah diuji. Log `ORCA graphics` mencatat API Qt serta string vendor, renderer dan versi dari implementasi GLES aktif bila tersedia. Renderer `llvmpipe`, `softpipe` atau software perlu dilaporkan sebagai rendering CPU.
5. Ukur interval frame, presentasi panel, latensi input, suhu dan daya pada gerakan berulang. Nilai pengujian render dan pengujian panel secara terpisah.

Hasil kompilasi GPUCC berstatus `COMPILED`. Akselerasi GPU dan 60 Hz stabil memerlukan pengujian fisik yang lengkap.

## Identitas perangkat

Pemeriksaan ini opsional untuk pengembangan di QEMU. Gunakan hanya pada satu perangkat USB yang sudah mengizinkan ADB dan memiliki persetujuan pemeriksaan. [Pemeriksa Topaz](../scripts/validation/topaz_unit.py) membaca properti terpilih, fitur NFC, ikatan driver dan konfigurasi yang tersedia dengan `adb -d`.

```sh
python3 -B scripts/validation/topaz_unit.py --adb
```

Tambahkan `--comparison out/topaz-variants/comparison.json` jika tersedia [hasil pembandingan](TOPAZ.md), atau `--reference DIR` untuk sumber [Zepharo R10](../device/xiaomi/redmi-note-12-4g/kernel/zepharo-r10.json) yang sesuai. Kode 0 berarti profil cocok. Kode 1 menunjukkan galat baca. Kode 2 berarti data tidak lengkap atau profil berbeda. Pertahankan `UNKNOWN` untuk data yang tidak dapat diakses.

Opsi `--boot` menjalankan [inventaris tambahan](../scripts/validation/topaz_boot.sh) dengan koneksi yang sama. Periksa status kunci dan verifikasi dari properti Android, indeks DTB dan DTBO, geometri `fb0` serta ringkasan RAM, reservasi dan framebuffer dari properti DT terpilih. Nilai `UNKNOWN` menunjukkan properti yang tidak dapat disimpulkan. Pemeriksa tidak mengambil `bootargs`, nomor seri, isi partisi atau data event. Alamat mentah tidak masuk ke laporan. Keadaan framebuffer Android tidak membuktikan tampilan saat boot ORCA.

```sh
python3 -B scripts/validation/topaz_unit.py --adb --boot --comparison out/topaz-variants/comparison.json
python3 -B scripts/validation/topaz_dtb.py "$DTB"
```

[Pemeriksa luring](../scripts/validation/topaz_dtb.py) menerima satu DTB hingga 2 MiB setelah overlay. Gunakan binding Python `libfdt` dari dtc, diuji dengan 1.8.1. Pemeriksaan meliputi ID, ST21, PSCI, GIC, RAM 64-bit tanpa tumpang tindih, area cadangan, framebuffer `reg` atau `memory-region`, GENI dan driver sentuh. Kode 0 menandakan pemeriksaan statis lulus, kode 1 menandakan input rusak atau dependensi hilang, dan kode 2 menandakan prasyarat belum lengkap. Skrip tidak mengubah DTB atau menyetujui boot fisik.

Cocokkan model, SKU, properti boot, jalur pengendali dan ikatan ST21. Nama pada partisi vendor saja tidak cukup untuk menentukan varian. Laporkan hasil Android dalam [matriks perangkat](HARDWARE.md). Prosedur ini tidak memerlukan pembacaan isi partisi, pergantian slot atau reboot.

## Penerimaan perangkat fisik

Uji boot fisik memerlukan validasi [format boot dan pemulihan](BOOT.md) serta persetujuan tersendiri. Log harus mencakup kernel, initramfs, rootfs Alpine, PID 1, OpenRC dan layanan dasar. Nilai reboot, shutdown, tampilan, input, renderer, suhu, daya dan resume secara terpisah. Hentikan uji jika identitas tidak cocok, suhu atau daya tidak aman, atau jalur log dan pemulihan hilang.

Rekam waktu, model dan SKU, versi OS, hash DTB dan artefak, build ID, langkah, ekspektasi, hasil serta keterbatasan. Hapus pengenal unik dan informasi sensitif sebelum membagikan bukti. Ikuti [aturan keamanan](SECURITY.md).

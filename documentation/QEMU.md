# Menjalankan ORCA di QEMU

Gunakan sesi desktop Linux x86_64 dan akun biasa. Untuk checkout baru, [rakit pratinjau](#merakit-pratinjau) terlebih dahulu. Paket lokal berada di `out/` dan tidak disimpan di Git.

```sh
./orca-qemu --bundle out/qemu-orca --check
./orca-qemu --bundle out/qemu-orca
```

Perintah pertama memeriksa integritas berkas, sumber, asal kernel dan dukungan GTK. Perintah kedua membuka jendela 360 × 640 dengan satu CPU ARM64 virtual serta RAM 384 MiB. Boot pertama dapat memakan waktu beberapa menit. Jika direktori proyek tidak mengizinkan eksekusi langsung, panggil `python3 -B orca-qemu` dengan opsi yang sama.

## Memeriksa sesi

1. Tunggu pesan `ORCA starting Qt Quick on linuxfb (tty1)`. Setelah Qt memuat shell, animasi boot menampilkan ringkasan log. Ketuk untuk melewatinya.
2. Buka **Setelan → Tentang ponsel**. Periksa versi kernel, model `QEMU virt` dan board `linux,dummy-virt`. Gulir untuk membaca kembali log boot.
3. Gunakan tombol kiri untuk menyeret dari tepi layar. Coba [gestur shell](SHELL.md#navigasi), Berkas, PIN layar, Pusat Kontrol dan Notifikasi. Kamera dan peramban memerlukan [profil aplikasi](SHELL.md#profil-aplikasi-arm64) serta perangkat atau sesi yang mendukungnya.
4. Tutup jendela untuk mengakhiri sesi. Sistem berjalan di RAM tanpa disk fisik. Qt menggunakan SquashFS baca saja. Perubahan sesi hilang ketika VM berhenti.

### Ethernet virtual

Pratinjau berjalan tanpa adaptor jaringan secara default. Aktifkan adaptor virtio untuk menguji interaksi DHCP di guest.

```sh
./orca-qemu --bundle out/qemu-orca --network
```

Buka **Jaringan** dari Pusat Kontrol atau Setelan. Ketuk **Sambungkan** untuk mengaktifkan `eth0` dan meminta alamat dari DHCP QEMU. Setelah terhubung, halaman menampilkan `10.0.2.15`. **Putuskan** menonaktifkan antarmuka dan melepas alamat itu. Log serial merekam setiap perubahan sebagai `ORCA network`.

Guest memakai jaringan QEMU yang terisolasi, tanpa rute default, penerusan port atau akses internet. Peluncur tidak mengubah jaringan host. Model `virt` tidak menyediakan radio Wi-Fi atau Bluetooth.

### Memilih kernel

| Paket | Perintah | Kernel |
|---|---|---|
| ORCA | `./orca-qemu --bundle out/qemu-orca` | `7.3.11-orca` dari workflow kernel, profil `virt`. |
| Pembanding | `./orca-qemu` | Jalur bawaan `out/qemu-local`. Resep pembanding menggunakan [linux-virt](../tests/boot/virt.json) `7.3.11-0-virt` dari Alpine. |

Kedua paket memakai mesin virtual `virt`. Model ini tidak meniru panel, GPU Adreno, sentuhan, baterai atau modem Topaz. [Hasil integrasi](INTEGRATION.md) mencatat cakupan pengujian setiap paket.

## Merakit pratinjau

Siapkan [dependensi pengembangan](DEVELOPMENT_ENVIRONMENT.md). Di [workflow kernel](../.github/workflows/build-kernel.yml), pilih `target=virt` dan `image=true`. Setelah job `compile` dan `boot` lulus, unduh `orca-kernel-virt-<run>-<attempt>` dari run tepercaya dan [periksa digest](BUILD.md). Ekstrak langsung ke `out/kernel` sehingga `out/kernel/Image` dan `out/kernel/manifest.json` berada dalam direktori yang sama.

Gunakan revisi sumber yang sesuai dan direktori keluaran baru. Lewati tahap perakitan rootfs atau klien jika hasil yang cocok sudah tersedia.

```sh
export TMPDIR=/var/tmp
python3 -B scripts/build/kernel.py out/kernel --target virt --image --verify
python3 -B scripts/build/rootfs.py build out/rootfs
python3 -B scripts/build/shell_arm64.py out/shell-arm64 --fetch --test-rootfs out/rootfs
python3 -B scripts/build/qemu_preview.py out/rootfs out/shell-arm64 out/qemu-orca --kernel out/kernel
./orca-qemu --bundle out/qemu-orca --check
```

Perakit mencocokkan hash, konfigurasi kernel tertanam, versi dan manifes. Opsi `--reuse out/qemu-local` pada perintah `qemu_preview.py` memakai ulang Qt dan QEMU dari paket pembanding yang cocok. Driver virtio dan SquashFS profil ORCA sudah tertanam dalam Image. Hindari mencampur modul dari kernel lain.

Untuk menguji perubahan shell secara lokal, `--kernel-reference out/kernel` dapat menggantikan `--kernel out/kernel` apabila artefak cocok dengan [pin Image sebelumnya](../build/kernel/virt-reference.json). Perakit tetap memeriksa checksum, konfigurasi virt, dan identitas build. Opsi ini tidak berlaku di CI. Manifes mencatat asal `orca-reference` agar hasil UI tidak dianggap sebagai build kernel baru.

Untuk merakit pembanding, atur `LINUX_VIRT_APK` ke lokasi [paket Alpine yang dikunci](../tests/boot/virt.json).

```sh
python3 -B scripts/build/qemu_preview.py out/rootfs out/shell-arm64 out/qemu-local --kernel-apk "$LINUX_VIRT_APK"
./orca-qemu --check
```

Untuk build luring, sediakan `--base-inputs DIR` dan `--packages DIR` pada tahap klien dan pratinjau. Hilangkan `--fetch` dan tambahkan `--host-packages DIR` pada tahap pratinjau. Opsi `--reuse` tidak dapat digabung dengan direktori paket.

## Uji layanan tanpa tampilan

Uji ini memakai RAM 256 MiB dan dua NIC virtio pada hub internal tanpa akses ke host atau internet. [Pengujian](../tests/boot/virt_services.py) menjalankan satu siklus hingga reboot dan satu lagi hingga shutdown. Perintah kedua dapat memeriksa bukti yang sudah ada tanpa menyalakan VM.

```sh
python3 -B tests/boot/virt_services.py out/rootfs out/virt-run --kernel out/kernel
python3 -B scripts/validation/check_services.py out/rootfs out/virt-run --kernel out/kernel
```

Untuk pembanding [Alpine LTS](../tests/boot/lts.json), ganti `--kernel out/kernel` pada perintah pertama dengan `--alpine-lts "$LINUX_LTS_APK"` dan hilangkan opsi kernel pada perintah kedua. Gunakan direktori keluaran terpisah.

## Diagnosis boot

[Peluncur](../orca-qemu) mencetak jalur log saat VM mulai. Setiap sesi memiliki berkas `boot-*.log` di `$XDG_STATE_HOME/orca` atau `$HOME/.local/state/orca`. Log memuat kernel, OpenRC, Qt serta pesan QEMU. Ringkasan guest di `/run/orca/boot.log` hanya bertahan selama sesi.

| Gejala | Pemeriksaan |
|---|---|
| `sumber berubah, rakit ulang preview` | Peluncur berhenti sebelum QEMU berjalan. Rakit ulang tahap yang berubah ke direktori baru dan gunakan `--bundle` untuk memilihnya. Pertahankan manifes lama sebagai pembanding. |
| `Failed to open tty (Permission denied)` | Periksa pilihan paket dan [startup guest](../tests/boot/preview.sh). Proses Qt berjalan sebagai `nobody` dengan akses terbatas ke `/dev/tty1`, framebuffer dan tablet virtio di dalam guest. |
| Layar kosong | Cari tahap terakhir yang berhasil di log serial. Periksa pemuatan kernel, init, OpenRC dan pemasangan `qt.sfs` secara berurutan. |
| Kegagalan mount Qt | Cocokkan checksum berkas dan jalankan [uji kegagalan boot](TESTING.md#antarmuka-dan-kegagalan-boot) pada salinan uji. |
| Ethernet tidak tersedia | Pastikan paket saat ini dijalankan dengan `--network`. Periksa pemuatan virtio dan pesan `ORCA network` pada log. |

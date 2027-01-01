# ORCA System UI

System UI native memakai API C ORCA Framework, UI Toolkit dan transport permukaan ORCA. Sumbernya berada di [ui/native](../ui/native/README.md). Aplikasi berjalan sebagai proses terpisah dan mengirim frame melalui memfd ke compositor.

## Tampilan awal

- Layar pembuka menyatakan bahwa autentikasi belum tersedia.
- Beranda meluncurkan Kalkulator sebagai aplikasi layar penuh.
- Setelan membaca snapshot baterai melalui Core dan menampilkan data tidak tersedia jika perangkat tidak menyediakan atributnya.
- Gestur bawah kembali ke Beranda. Tombol power mengembalikan fokus ke layar pembuka.

Compositor membatasi fokus aplikasi tersembunyi. Jika System UI berhenti, compositor menghitamkan layar dan menutup akses tampilan aplikasi. Model sesama UID ini belum menjadi batas keamanan produksi.

## Batas implementasi

Renderer awal memakai CPU dan font ASCII 5 × 7. Unicode, input method, aksesibilitas, tema kaca, animasi produksi, notifikasi, pengaturan radio, file manager dan browser native belum tersedia. Fitur UI terdahulu disimpan dalam riwayat dan harus dipindahkan dengan kontrak layanan serta pengujian baru.

## Terminal

Terminal native belum tersedia. Supervisor aplikasi mendukung proses terpisah dan lingkungan terbatas. Pseudo-terminal, izin perintah, input teks dan integrasi UI terminal masih perlu diimplementasikan. Tidak ada shell tersembunyi atau perintah root yang dibuka melalui UI.

[Pengujian QEMU](QEMU.md) menghasilkan tangkapan layar serta log dari guest ARM64. Build baru harus lulus pemeriksa sebelum statusnya dinaikkan menjadi diuji emulasi.

# Pedoman kerja ORCA

## Ruang lingkup

ORCA menargetkan sistem operasi seluler independen berbasis Linux ARM64 pada Redmi Note 12 4G NFC (`topaz`, SM6225). Enam lapisan target adalah ORCA Kernel, Core, Framework, UI System, Runtime dan Applications. Cabang `alpine` mempertahankan jalur Alpine, sedangkan `main` mengembangkan platform independen. Implementasi transisi masih memakai paket Alpine dan Qt Quick. OpenRC dipertahankan pada tahap awal. Wayland/XWayland serta lingkungan Android menjadi kompatibilitas opsional. Baca [rencana migrasi](documentation/PLATFORM_MIGRATION.md) untuk membedakan implementasi yang tersedia dari target. Profil `virt` menguji sistem di QEMU dan profil `topaz` menguji driver serta device tree.

Baca [persyaratan produk](documentation/PRD.md), [spesifikasi teknis](documentation/TECHNICAL_SPECIFICATION.md) dan [lingkungan pengembangan](documentation/DEVELOPMENT_ENVIRONMENT.md) sebelum mengubah berkas. Periksa [status komponen](documentation/ROADMAP.md) dan [keputusan arsitektur](documentation/DECISIONS.md) untuk konteks perubahan. [Hasil integrasi](documentation/INTEGRATION.md) mencatat bukti terakhir.

## Batas operasi

- Periksa repositori dan `git status --short --branch` sebelum mengedit. Pertahankan perubahan yang sudah ada. Jangan menghapus atau menimpa berkas tanpa memeriksa isinya.
- Jangan melakukan commit atau push otomatis, force push, reset atau operasi destruktif. Jelaskan risiko dan tunggu persetujuan eksplisit sebelum tindakan berisiko. Hentikan pekerjaan yang memerlukan keputusan arsitektur baru sampai keputusan tersedia.
- Jangan memasang sistem di ponsel, melakukan flashing, mengubah kunci bootloader, menulis slot, memformat atau mengubah partisi. Batasi pemeriksaan perangkat yang diizinkan pada [inventaris baca saja](documentation/TESTING.md#identitas-perangkat).
- Jangan menyimpan rahasia, kunci privat, token, identitas unit, data kalibrasi atau dump mentah. Periksa hak penggunaan dan distribusi firmware sebelum mengambil berkas. Patuhi [ketentuan komponen](documentation/NOTICE.md).

## Implementasi

1. Tentukan tujuan dan batas perubahan. Periksa dependensi, lisensi, risiko dan pengujian terkait.
2. Gunakan antarmuka Linux standar dan komponen upstream. Tambahkan layanan atau abstraksi hanya jika ada kebutuhan yang terukur. Beri setiap modul tanggung jawab dan antarmuka yang jelas.
3. Gunakan bahasa Inggris untuk nama direktori dan berkas. Ikuti gaya upstream untuk C, C++, QML, shell dan sistem build. Simpan sumber, versi, commit, checksum dan batasan dependensi pada manifes terkait.
4. Uji perubahan terkecil yang menyelesaikan masalah. Jalankan `python3 -B -m unittest discover -s tests/unit` dan [uji yang relevan](documentation/TESTING.md). Periksa diff, perbarui dokumentasi dan laporkan berkas, hasil serta keterbatasan.

## Build dan CI

Utamakan penyuntingan, Git, lint dan uji ringan di lingkungan lokal. Hindari kompilasi penuh kernel, Qt, image Android atau emulasi berat sebagai alur lokal utama. Gunakan runner standar GitHub Actions sesuai kuota gratis. Periksa izin, ruang, waktu dan retensi sebelum memulai pekerjaan besar. Jangan menambahkan layanan berbayar.

Gunakan kompilasi silang x86_64 ke ARM64. Kunci revisi action dan dependensi, beri izin minimum dan lindungi log. Pisahkan validasi, rootfs, kernel, Qt, perakitan image dan rilis. Perubahan dokumentasi cukup menjalankan validasi ringan. Periksa manifes dan checksum setelah transfer. Artefak CI bersifat sementara.

## Pelaporan

Pisahkan status implementasi dan verifikasi sesuai [definisi pengujian](documentation/TESTING.md#status). Nyatakan target dan lingkup setiap hasil. Pertahankan kegagalan tes sebagai bukti. Jika dependensi kritis tidak tersedia, jelaskan dampaknya, bukti kegagalan, alternatif dan keputusan yang diperlukan. Jangan mengganti hasil dengan simulasi atau mengklaim fitur dari placeholder. Klaim boot fisik, fungsi driver, akselerasi GPU dan kompatibilitas aplikasi memerlukan pengujian langsung pada target yang sesuai.

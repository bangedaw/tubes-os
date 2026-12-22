# Rencana: game FPS retro untuk tapOS

Judul kerja: **RING 0: Tahan Posisi** (nama program: `ring0`)

Dokumen ini merencanakan game FPS **orisinal** yang ditulis dari nol. Genrenya sama dengan Doom
(FPS 2.5D era 90-an, 320x200, 256 warna), tetapi nama, karakter, seni, level, HUD, dan musiknya
milik tapOS sendiri. Teknik rendering-nya (DDA raycasting, texture mapping, billboard sprite,
z-buffer per kolom) adalah teknik umum.

---

## 1. Konsep game

| Aspek | Isi |
| :--- | :--- |
| Latar | Bagian dalam mesin yang rusak: ruang server, jalur bus, menara CPU |
| Tujuan | Naik dari ring 3 ke ring 0, satu level per tahap |
| Ciri khas | **Tahan Posisi**: diam 1,5 detik mengisi tembakan berikutnya (damage 3x), jadi pemain memilih antara bergerak aman atau bertahan untuk menyerang keras |
| Kunci pintu | Bit izin `r`, `w`, `x` |
| Status pemain | RAM (nyawa), Cache (pelindung), Cycle (amunisi) |
| Palet | Teal, amber, dan ungu di atas abu-abu kebiruan |

**Musuh**

| Nama | Perilaku |
| :--- | :--- |
| Orphan | Lambat, menyerang jarak dekat |
| Forker | Saat mati pecah menjadi dua versi kecil (hanya satu generasi) |
| Dangling Pointer | Melayang, menembak proyektil, berpindah tempat setelah kena |
| The Bloatware (bos) | Membesar dan melambat seiring waktu, memanggil Orphan |

**Senjata:** `poke` (jarak dekat), `interrupt` (tembakan tunggal), `burst` (tembakan menyebar).

**Level:** `Userland` (ring 3), `Jalur Bus` (ring 1), `Ring 0` (bos).

---

## 2. Kondisi tapOS sekarang

### Sudah bisa dipakai

- Program ring 3 terpisah, dijalankan dari shell dengan mengetik namanya. Tidak perlu mengubah dispatcher shell.
- `SYSCALL_UPTIME_MS` dan `SYSCALL_SLEEP_MS` dengan timer 1000 Hz, cukup untuk frame pacing.
- File sampai sekitar 8 MiB di EXT2. Disk 16 MB baru terpakai sekitar 1,6 MB oleh data Bad Apple.
- Alamat fisik `0xA0000` (memori VGA grafis) sudah ter-map di kernel pada `0xC00A0000`, jadi paging tidak perlu diubah untuk grafis.
- Pointer dari user sudah divalidasi, dan crash program user tidak menjatuhkan kernel.

### Yang kurang

| # | Masalah | Lokasi | Akibat bagi game |
| :- | :--- | :--- | :--- |
| 1 | Hanya ada mode teks 80x25 | `src/framebuffer.c` | Tidak bisa menggambar piksel |
| 2 | Keyboard hanya mencatat tombol ditekan, tidak dilepas | `src/keyboard.c`, `keyboard_isr` | Tidak bisa tahan W sambil berbelok |
| 3 | `speaker_tone` menidurkan pemanggil selama nada berbunyi | `src/driver/speaker.c` | Game berhenti setiap ada suara |
| 4 | Program + `.bss` maksimal 1 MiB, tanpa heap | `src/user-linker.ld`, `process.h` | Tekstur dan sprite tidak muat dengan leluasa |
| 5 | Semua kode dikompilasi tanpa `-O` | `Makefile`, `CFLAGS` | Renderer lambat |
| 6 | Tidak ada pembagian 64-bit (`__divdi3`) karena libgcc tidak di-link | terbukti saat uji kompilasi | Pembagian fixed-point gagal di-link |
| 7 | FPU tidak dipakai (`-mgeneral-regs-only`) | `Makefile` | Semua matematika harus fixed-point |
| 8 | Test hanya membaca layar teks | `tests/qemu_harness.py` | Grafis belum bisa diuji |

---

## 3. Arsitektur

```
 ring 3   ring0 (game)
          +- game loop 40 Hz -> logika -> renderer -> frame[320*200]
          +- event tombol       +- suara    +- aset dari ring0.dat
 ---------------------- int 0x30 ---------------------------------
 ring 0   video.c      keyboard.c     speaker.c     paging.c
          mode 13h     antrean event  nada async    halaman 4 MiB
```

Keputusan utama:

1. **VGA mode 13h (320x200x256).** Diprogram lewat register, tidak butuh BIOS atau perubahan bootloader. Framebuffer linear dan pas 64.000 byte.
2. **Game menggambar ke buffer sendiri, lalu kernel menyalinnya ke VGA.** VGA tidak di-map ke ring 3, sehingga isolasi proses tetap utuh.
3. **Renderer raycasting berbasis grid.** Peta mudah ditulis sebagai teks dan tidak butuh compiler level. Renderer disembunyikan di balik `render_world()`, jadi bisa diganti ke sector/portal (tinggi lantai bervariasi) di tahap lanjutan.
4. **Fixed-point 16.16** dengan tabel sin/cos yang dihasilkan saat build.
5. **Logika tetap 40 Hz (25 ms).** Kecepatan game tidak bergantung pada kecepatan render.

---

## 4. Pekerjaan kernel

### Syscall baru

| No | Nama | Argumen | Fungsi |
| :- | :--- | :--- | :--- |
| 27 | `VIDEO_SET_MODE` | ebx = 0 teks / 1 grafis, ecx = `int8_t*` hasil | Mengambil atau melepas layar. Gagal jika dimiliki proses lain |
| 28 | `VIDEO_BLIT` | ebx = `uint8_t[64000]` | Menyalin frame ke VGA |
| 29 | `VIDEO_PALETTE` | ebx = `uint8_t[768]` | Mengatur 256 warna (6 bit per kanal) |
| 30 | `KEYBOARD_RAW` | ebx = 0/1, ecx = `int8_t*` hasil | Mengaktifkan mode event |
| 31 | `KEY_EVENT` | ebx = `uint16_t*` | Mengambil satu event, 0 jika kosong |
| 32 | `SPEAKER_SET` | ebx = frekuensi, 0 = diam | Mengubah nada tanpa menunggu |
| 33 | `PAGE_ALLOC` | ebx = `uint32_t*` alamat, 0 jika gagal | Menambah 4 MiB memori berisi nol |

Format event: bit 0-6 scancode, bit 7 tombol extended (`0xE0`), bit 8 bernilai 1 saat ditekan.
Nilai 0 aman dipakai sebagai "kosong" karena scancode 0 tidak dipakai tombol apa pun.

### K1. Driver video (`src/driver/video.c`, `header/driver/video.h`)

- [ ] Tabel register untuk mode 13h dan mode teks 03h: Misc, Sequencer, CRTC, Graphics, Attribute.
- [ ] `video_set_mode()`. Buka proteksi CRTC (register `0x11` bit 7) sebelum menulis.
- [ ] Simpan **font** (plane 2, 256 x 32 byte) dan **palet DAC** sebelum masuk mode grafis, lalu pulihkan saat kembali. Mode 13h menimpa keduanya; tanpa ini teks shell menjadi rusak.
- [ ] `video_blit()` dengan `rep movsd`, karena `memcpy` sekarang menyalin per byte.
- [ ] Catat PID pemilik layar. Syscall 28 dan 29 dari proses lain diabaikan.

### K2. Shadow buffer teks (`src/framebuffer.c`, `src/kernel.c`)

- [ ] Semua output teks ditulis ke buffer 4000 byte di RAM, dan diteruskan ke `0xB8000` hanya saat mode teks.
- [ ] Ubah `scroll_screen` di `kernel.c`, yang sekarang mengakses memori VGA langsung.
- [ ] Saat kembali ke mode teks, salin shadow ke layar.

Dengan ini isi terminal kembali seperti semula, `clock` di background tidak mengganggu game, dan
pesan "Process killed" yang dicetak saat mode grafis tetap terbaca sesudahnya.

### K3. Keyboard mode event (`src/keyboard.c`)

- [ ] Antrean 128 event. Tombol ditekan **dan** dilepas dicatat, termasuk panah.
- [ ] Saat mode ini aktif, ASCII tidak dimasukkan ke buffer lama, supaya "wwwaaa" tidak muncul di prompt setelah keluar.
- [ ] Status Ctrl dan Shift tetap dilacak. Ctrl+C tetap menghentikan game.
- [ ] Reset status modifier dan kosongkan antrean saat berpindah mode.

### K4. Speaker tanpa menunggu (`src/driver/speaker.c`)

- [ ] `SPEAKER_SET` memanggil `speaker_play_sound` atau `speaker_nosound`, lalu langsung kembali.
- [ ] Tolak frekuensi di bawah 20 Hz, seperti pada `speaker_tone`.

### K5. Halaman memori tambahan (`src/interrupt.c`, `src/process/process.c`)

- [ ] Map frame 4 MiB mulai alamat `0x00400000`, isi nol, lalu catat di `virtual_addr_used`.
- [ ] Batasi dengan `PROCESS_PAGE_FRAME_COUNT_MAX` (8).

`free_address_space` dan `user_page_owned` sudah membaca daftar yang sama, jadi pembebasan memori
dan validasi pointer ikut bekerja tanpa kode tambahan.

### K6. Pembersihan saat proses berakhir (`src/process/process.c`)

- [ ] `process_exit` melepas layar, mode keyboard, dan speaker milik PID tersebut.
- [ ] `kernel_panic` memaksa mode teks sebelum mencetak pesan.

Ini berlaku untuk semua jalur keluar: normal, Ctrl+C, `kill`, dan crash. **K6 wajib selesai
bersama K1**, karena tanpa itu satu crash membuat terminal tidak bisa dipakai.

---

## 5. Pekerjaan game

```
src/ring0/
  main.c      game loop, menu, perpindahan level
  fixed.h     fixed-point, tabel trigonometri
  render.c    dinding, lantai, langit-langit, sprite
  world.c     peta, pintu, tabrakan, line of sight
  actor.c     musuh dan proyektil
  player.c    gerak, senjata, Tahan Posisi
  hud.c       status bar, font, menu
  sound.c     efek suara dan musik
  assets.c    pembaca ring0.dat
tools/ring0/
  mkassets.py pembuat ring0.dat
  maps/*.txt  peta level
  art/        sumber gambar
```

### G1. Fondasi

- [ ] Target `ring0` di `Makefile` dengan `-O2 -fno-tree-loop-distribute-patterns`. Target lain tidak diubah.
- [ ] `user-linker.ld`: tambahkan `.text.*`, `.data.*`, dan `.bss.*`. Dengan `-O2`, `main` dipindahkan GCC ke `.text.startup`, yang belum disebut di linker script.
- [ ] `fx_mul` lewat `int64_t`; `fx_div` lewat instruksi `idivl` dengan pemeriksaan pembagi nol dan overflow.
- [ ] Game loop 40 Hz dengan batas maksimal 4 langkah logika per frame.

### G2. Renderer

- [ ] Dinding: DDA per kolom, jarak tegak lurus (tanpa efek fisheye), tekstur 64x64.
- [ ] Lantai dan langit-langit: digambar per baris.
- [ ] Sprite: diurutkan dari jauh ke dekat, dipotong dengan z-buffer 320 kolom.
- [ ] Cahaya: tabel 32 tingkat x 256 warna, semakin jauh semakin gelap.
- [ ] Pintu geser dan sprite senjata pemain.
- [ ] Area pandang 320x168, HUD 320x32.

### G3. Dunia dan gameplay

- [ ] Tabrakan per sumbu, supaya pemain meluncur di sepanjang dinding.
- [ ] Musuh: diam, mengejar, menyerang, kesakitan, mati. Aktif saat melihat atau mendengar pemain.
- [ ] Tembakan hitscan dan proyektil.
- [ ] Pickup, kunci `r/w/x`, tombol keluar, statistik akhir level.
- [ ] Mekanik Tahan Posisi beserta indikatornya di HUD.
- [ ] Menu, jeda, layar kalah, layar menang.

### G4. Aset

- [ ] `mkassets.py` memakai library standar Python saja, karena CI tidak memasang Pillow.
- [ ] Tekstur dibuat prosedural (panel, jalur sirkuit, ventilasi). Sprite dari grid piksel berbasis teks.
- [ ] Format `ring0.dat`: magic, versi, jumlah entri, tabel (nama, offset, ukuran), lalu data. Offset dan ukuran diperiksa saat dibaca.
- [ ] Peta berupa teks, contohnya:

```
################
#P...#....r....#
#....D....o....#
#....#....###w##
################
P pemain   D pintu   o Orphan   r kunci r   w pintu terkunci w
```

- [ ] Validasi saat build: peta tertutup dinding, tepat satu `P`, dan jalan keluar bisa dicapai dengan kunci yang tersedia.

### G5. Suara

- [ ] PC speaker hanya punya satu suara, jadi pakai prioritas: efek penting menimpa efek biasa, dan efek menimpa musik.
- [ ] Melodi orisinal pendek per level, maju satu langkah tiap tick logika.

### Kontrol

| Tombol | Fungsi |
| :--- | :--- |
| `W` `S` | Maju, mundur |
| `A` `D` | Geser kiri, kanan |
| `←` `→` | Berputar |
| `Spasi` | Menembak |
| `E` | Membuka pintu |
| `1` `2` `3` | Memilih senjata |
| `Esc` | Jeda dan menu |

Ctrl sengaja tidak dipakai, supaya tidak tertukar dengan Ctrl+C.

---

## 6. Tahapan

Setiap tahap menghasilkan sesuatu yang bisa dijalankan. Ukuran bersifat relatif.

| Tahap | Isi | Ukuran | Selesai jika |
| :--- | :--- | :-: | :--- |
| **M1** Grafis | K1, K2, K6 | L | Program demo menampilkan gradasi 256 warna. Setelah keluar normal, Ctrl+C, atau crash, shell kembali utuh |
| **M2** Input, suara, memori | K3, K4, K5 | M | Dua tombol terbaca bersamaan, nada berbunyi tanpa menghentikan animasi, alokasi berulang tidak bocor |
| **M3** Ruang 3D | G1, dinding, tabrakan | L | Pemain bisa berjalan di peta dengan dinding bertekstur |
| **M4** Dunia lengkap | Sisa G2, G4 | L | Lantai, cahaya, pintu, dan sprite tampil dari `ring0.dat` |
| **M5** Bisa dimainkan | G3, HUD | L | Level 1 bisa dimenangkan dan dikalahkan |
| **M6** Konten | 3 level, bos, G5, menu | L | Game tamat dari awal sampai akhir |
| **M7** Penyelesaian | Test, README, tuning | M | CI hijau |
| **M8** Opsional | Mouse PS/2, simpan progres, renderer sector/portal | L | - |

Jika waktu terbatas, **M1 sampai M5 sudah menjadi game utuh** dengan satu level.

### Pembagian untuk 4 orang

| Jalur | Pekerjaan | Bergantung pada |
| :--- | :--- | :--- |
| A. Video | K1, K2, K6, lalu HUD | - |
| B. Kernel lain | K3, K4, K5, lalu suara dan test | - |
| C. Engine | G1, G2 | Bisa mulai di Linux dengan SDL atau keluaran PPM |
| D. Konten | Aset, peta, lalu G3 | Format `ring0.dat` disepakati dulu |

Sepakati nomor syscall dan format `ring0.dat` pada hari pertama supaya semua jalur bisa berjalan
bersamaan. Jalur A dan B sama-sama mengubah `interrupt.c` dan `syscall.h`, jadi gabungkan sering-sering.

---

## 7. Pengujian

**Di host (cepat, tanpa QEMU)**, dengan ASan dan UBSan seperti `test-fs`:

- [ ] Fixed-point, tabrakan, line of sight, dan logika musuh.
- [ ] Pembaca `ring0.dat` dengan file rusak atau terpotong.
- [ ] Render satu frame dari posisi tetap, bandingkan checksum-nya.

**Di QEMU**, menambah `tests/e2e.py`:

- [ ] `screendump` ke PPM. Sudah diuji: berfungsi dengan `-display none` di QEMU 8.2.2.
- [ ] Game tampil: ukuran gambar berubah dan jumlah warna unik melewati batas tertentu.
- [ ] Menahan `W` mengubah gambar (`sendkey` menerima durasi tahan).
- [ ] Setelah keluar lewat menu, Ctrl+C, dan crash: isi terminal sama seperti sebelumnya, dan font dibandingkan lewat `screendump`.
- [ ] Menjalankan game 20 kali tidak membocorkan memori.
- [ ] `clock` tetap berjalan di background dan tidak merusak layar game.

Harness membaca teks dari `0xB8000`, jadi `screen()` hanya berlaku saat mode teks.

---

## 8. Risiko

| Risiko | Penanganan |
| :--- | :--- |
| Teks rusak setelah game keluar | K1 menyimpan font dan palet, diperiksa otomatis di e2e |
| Crash saat mode grafis mengunci layar | K6 dikerjakan di M1, bukan di akhir |
| Frame rate rendah di QEMU tanpa KVM | Ukur di M3. Cadangan: render 160 kolom lalu digandakan, atau kecilkan area pandang |
| Pembagian overflow memicu exception dan menghentikan game | `fx_div` memeriksa batas, jarak minimum ke dinding dibatasi |
| Tombol "menempel" jika event lepas hilang | Kosongkan status tombol saat antrean penuh atau saat jeda |
| Membaca file mematikan interrupt sehingga timer tertinggal | Baca file hanya di pergantian level, lalu reset deadline frame |
| Cakupan melebar | Fitur baru masuk M8 sampai M6 selesai |

---

## 9. Langkah pertama

1. Buat branch `feat/graphics` dan kerjakan **K1 + K2 + K6** sebagai satu PR.
2. Tambahkan program demo kecil `gfxdemo` yang menampilkan 256 warna, sekaligus bahan test e2e.
3. Pastikan seluruh test lama tetap lulus sebelum lanjut ke M2.

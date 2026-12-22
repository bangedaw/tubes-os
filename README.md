# 🎌 tapOS - Tahan Posisi Operating System 🎌

![Credit: 朧月](tapOS.png)

<div align="center">

![Arch](https://img.shields.io/badge/Architecture-x86_32bit-darkblue?style=for-the-badge&logo=intel)
![Language](https://img.shields.io/badge/Language-C_%26_Assembly-blue?style=for-the-badge&logo=c)
![Status](https://img.shields.io/badge/Status-INVINCIBLE-red?style=for-the-badge)
![Gang](https://img.shields.io/badge/Team-TOMAN-magenta?style=for-the-badge)

**"Kekuatan sejati bukanlah tentang tidak pernah crash, tapi tentang seberapa kuat kau menahan state saat dunia runtuh di sekitarmu."**

</div>

---

## 👊 The Toman Founders (Kelompok)

**Kelompok: tapOS**

> *"Kita tidak bertarung sendirian. Kita membangun kernel ini bersama-sama!"*

| 🆔 NIM | 👤 Nama Anggota (Divisi 9) |
| :--- | :--- |
| **13524009** | Mikhael Benrael Tampubolon |
| **13524032** | Juan Oloando Simanungkalit |
| **13524036** | Edward David Rumahorbo |
| **13524056** | Reinhard Alfonzo Hutabarat |

---

## 📑 Daftar Isi
- [Deskripsi Singkat](#-deskripsi-singkat)
- [Lore & Misi](#lore)
- [Fitur Utama](#-fitur-yang-dibuat)
  - [Kernel & System](#-kernel--system)
  - [Filesystem](#-filesystem)
  - [User Shell](#-user-shell)
- [RING 0: Tahan Posisi](#-ring-0-tahan-posisi)
- [Cara Build & Run](#-cara-build--run)

---

## 🔥 Deskripsi Singkat

**tapOS** adalah sebuah sistem operasi sederhana namun tangguh berbasis arsitektur **x86 (32-bit)** yang dikembangkan sebagai Tugas Besar mata kuliah **IF2130 Sistem Operasi**. tapOS dirancang dari nol (scratch) dimulai dari *bootloader*, *kernel setup*, hingga *user space*. Nama "tapOS" diambil dari frasa "Tahan Posisi" yang menandakan Sistem Operasi ini merupakan benteng pertahanan terakhir untuk merebut tahta Ring 0 dan menjaga integritas memori dari kehancuran total..

Layaknya *Mikey* yang tak terkalahkan, OS ini memiliki **kernel** yang solid. Dilengkapi dengan fitur multitasking, manajemen memori virtual yang cerdas, filesystem EXT2 yang rapi (seperti *Draken* yang mengurus segalanya), dan antarmuka *command line* (Shell) yang interaktif dan responsif.

---

## 🔮 Lore
"Satu-satunya cara mengubah masa depan adalah dengan menimpa Memory Address masa lalu."

Semuanya bermula dari rumor perpustakaan itu. Jam 25:00. Lift Labtek V. Tombol lantai 5 yang seharusnya tidak ada.

Ketika **Mikhael**, **Juan**, **Edward**, dan **Alfonzo** menekan tombol itu, mereka tidak dibawa ke ruang sekretariat rahasia. Lift itu bergetar hebat, meluncur jatuh menembus batas realitas, bukan ke bawah, tapi *ke dalam*. Ke dalam *Kernel Space*.

Mereka mendarat di **Ganesha District 0x00**, sebuah *wasteland* digital yang hancur lebur. Langitnya berwarna *#0000FF* (Blue Screen of Death). Di sini, waktu tidak berjalan linear, melainkan berputar dalam *infinite loop* penderitaan. Ribuan *Process* tanpa tuan (Zombie Processes) berkeliaran, memangsa *resources* tanpa ampun. Sebuah rezim tiran bernama **"The Bloatware"** menguasai *Global Descriptor Table*, menindas *User Space* dengan alokasi memori yang tidak adil.

Di tengah kekacauan itu, Mikhael berdiri. Jubah hitamnya (yang entah kenapa sekarang memiliki bordiran `root@tapOS`) berkibar di tengah badai *Interrupt*.

"Oi," ucap Mikhael pelan, tapi suaranya bergema ke seluruh *Bus System*. "Kita tidak datang ke sini untuk menjadi *user*."

Juan, dengan tatapan dingin, membetulkan kacamatanya sembari menggenggam *File Descriptor* yang bersinar seperti katana. "Sistem file ini busuk sampai ke *inode*-nya. Kita harus memformat ulang... semuanya."

Edward melangkah maju, tubuhnya dikelilingi aura *Paging* yang tak tertembus. Ia adalah benteng pertahanan terakhir melawan *Segmentation Fault*. "Biar aku yang menahan beban memorinya. Kalian majulah."

Dan Alfonzo, sang *Driver Master*, menyeringai lebar sambil menghubungkan jiwanya langsung ke *Port I/O*. "Mesin ini... dia menangis, Mikhael. Dia memohon untuk dibebaskan."

Mereka bukan lagi mahasiswa biasa. Mereka adalah **Toman (TapOS Maniacs)**.

Mereka menyadari kebenaran yang mengerikan: Mereka terjebak dalam *Time Leap*. Setiap kali kode mereka *crash*, setiap kali *Kernel Panic* terjadi, mereka terlempar kembali ke masa lalu, ke baris pertama `main()`. Mereka telah mati ribuan kali. Mereka telah melihat *stack overflow* menenggelamkan dunia ini berulang kali.

Tapi kali ini berbeda.

"Dengar!" teriak Mikhael, menunjuk ke arah *CPU Core* yang menjulang tinggi seperti menara Babel. "Kita akan merebut tahta *Ring 0*. Kita akan menulis ulang takdir dunia ini, *byte* demi *byte*! Kita tidak akan berhenti sampai bendera **tapOS** berkibar di atas Hardware ini! Jika dunia ini menolak kita dengan Exception, KITA AKAN MENANGANI INTERRUPT-NYA SENDIRI!"

Malam itu, di bawah sorotan lampu neon biner, **The Four Kernel Kings** bersumpah. Bukan untuk lulus kuliah. Bukan untuk nilai A. Tapi untuk sebuah revolusi sistem operasi yang begitu indah, begitu cepat, dan begitu *bombastis*, hingga Tuhan sendiri mungkin akan melakukan sudo reboot untuk melihatnya.

Pertarungan menduduki *Memory Address 0x00100000* baru saja dimulai.

**Ini bukan sekadar OS. Ini adalah balas dendam kami terhadap dunia yang buggy.**

## ✨ Fitur yang Dibuat

Berikut adalah daftar fitur yang telah diimplementasikan dalam tapOS:

### 🧠 Kernel & System (The Leader)
> *Otak dari segalanya. Fondasi yang tak tergoyahkan.*
* **GDT & IDT**: Global Descriptor Table dan Interrupt Descriptor Table untuk menangani proteksi memori dan interupsi hardware.
* **Interrupt Handling**: Penanganan interupsi keyboard, timer, dan syscall.
* **Exception Isolation**: *Page fault*, *division by zero*, GPF, dll. dari program user hanya mematikan proses tersebut (dengan pesan), bukan seluruh OS. Exception di kernel menampilkan *kernel panic* beserta EIP/CR2.
* **Paging**: Manajemen memori virtual untuk isolasi alamat memori kernel dan user. Page directory diambil dari *pool* statis di kernel (4 KiB per proses, bukan 1 frame 4 MiB).
* **Scheduler**: Penjadwalan proses (*Multitasking*) dengan algoritma Round Robin dan timer 1000 Hz. Proses yang menunggu (`sleep`, `wait`, input keyboard) berstatus *BLOCKED* dan tidak dijadwalkan sama sekali; jika semua proses tidur, CPU di-`hlt` sampai ada interrupt.
* **Model Proses ala Unix**: Relasi *parent–child*, *exit code*, proses *zombie* sampai di-`wait` oleh parent-nya, *orphan*, serta proses *foreground* yang bisa dihentikan dengan Ctrl+C (exit code 130).
* **System Calls**: Interface penghubung antara user program dan kernel, di-*dispatch* lewat tabel syscall. Nomor syscall didefinisikan sekali di `src/header/stdlib/syscall.h` dan dipakai bersama kernel & semua program user. Setiap pointer dari user divalidasi agar program tidak bisa membuat kernel menulis ke memori kernel.
* **Serial Console (COM1)**: Seluruh output console dan log kernel (`klog`) juga dikirim ke serial port, sehingga bisa dibaca di terminal host.

* **Mode Grafis**: Driver VGA 320x200 dengan 256 warna. Terminal (teks, font, palet) dipulihkan otomatis saat program selesai, dihentikan Ctrl+C, maupun crash.
* **Input & Suara untuk Game**: Event tombol ditekan/dilepas, mouse PS/2, PC speaker tanpa menunggu, dan halaman memori tambahan 4 MiB. Semuanya dilepas kernel saat proses berakhir.

### 🗄️ Filesystem (The Vice-Leader)
> *Menjaga data tetap terorganisir dan aman.*
* **EXT2 Support**: Driver untuk membaca dan menulis filesystem EXT2 (8 *block group* x 4096 block, seluruh 16 MB disk terpakai).
* **File Besar**: Direct, *singly indirect*, dan *doubly indirect block* (maksimal ~8 MiB per file).
* **Direktori Besar**: Satu folder bisa tumbuh hingga 12 block (~380 file bernama pendek).
* **Rename**: `mv` memindahkan entri direktori secara instan tanpa menyalin data.
* **CRUD Operations**: Kemampuan membuat folder, menulis file, membaca direktori, dan menghapus file. Penghapusan membebaskan semua block (termasuk block indirect), dan penulisan yang gagal (disk/direktori penuh) di-*rollback* tanpa kebocoran.

### 💻 User Shell (The Partner)
> *Wajah dari tapOS. Tempat user berinteraksi.*
* **Command Line Interface**: Shell interaktif dengan *history* (panah atas/bawah), *autocomplete* (Tab), dan Ctrl+C untuk membatalkan baris.
* **Built-in Commands**: Utilitas dasar seperti `ls`, `cd`, `cat`, dll. Semua menerima path (`/folder1/x`, `../a`, `a/b`).
* **External Program Execution**: Mampu menjalankan program biner terpisah dari disk, cukup dengan mengetik namanya (dicari lewat `PATH`).

## 🎮 Command List

Berikut adalah senjata (command) yang bisa kamu gunakan di terminal **tapOS**:

### 📂 File Operations
| Command | 📝 Deskripsi |
| :--- | :--- |
| `ls [dir]` | Menampilkan daftar file dan folder (default: direktori saat ini). |
| `cd <path>` | Berpindah direktori (`..`, `/`, `a/b`, `/folder1`). |
| `mkdir <dir>` | Membuat markas (folder) baru. |
| `cat <file>` | Membaca isi surat/file teks. |
| `cp <src> <dst>` | Menyalin file atau folder (rekursif). |
| `mv <src> <dst>` | Memindahkan atau mengubah nama file/folder (instan, tanpa menyalin data). |
| `rm [-r] <path>` | Menghancurkan (menghapus) file atau folder. `-r` untuk folder yang berisi. |
| `find <name>` | Mencari jejak file secara rekursif. |
| `grep <pat> <file>` | Mencari pola teks tertentu di dalam file. |

### ⚙️ System Operations
| Command | 📝 Deskripsi |
| :--- | :--- |
| `ps` | Menampilkan daftar anggota (proses) yang sedang aktif beserta PPID dan statusnya (RUNNING / READY / SLEEPING / ZOMBIE). |
| `jobs` | Menampilkan proses yang berjalan di *background*. |
| `kill <pid>` | Menghentikan paksa proses pembangkang berdasarkan PID. |
| `[exec] <prog> [args] [&]` | Menjalankan program eksternal dari disk (dicari di `PATH`). `exec` boleh dihilangkan. Akhiri dengan `&` untuk menjalankannya di *background*. |
| `echo <teks>` | Mencetak teks. `$?` diganti dengan *exit code* program terakhir. |
| `export list\|add\|rm <dir>` | Mengatur Environment Variable (PATH) agar command lebih fleksibel. Tersimpan di `path.cfg`. |
| `clear` | Membersihkan layar terminal agar kembali bersih. |
| `clock` | Menampilkan waktu saat ini (CMOS) di pojok kanan bawah, berjalan di *background*. |
| `sh <file>` | Menjalankan *shell script* (satu perintah per baris). |
| `shutdown` | Mematikan sistem operasi (QEMU). |

### 🌟 Special Features (The Toman Spirit)
| Command | 📝 Deskripsi |
| :--- | :--- |
| `badapple` | 🍎 Memainkan animasi legendaris "Bad Apple" (ASCII Art), 799 frame sinkron dengan durasi lagu aslinya. Tekan `q` untuk berhenti. |
| `donut` | 🍩 Menampilkan animasi Donut 3D berputar menggunakan matematika *fixed-point*. Tekan `q` untuk keluar. |
| `music` | 🎵 Memutar lagu kebanggaan **"Imperial March"** menggunakan PC Speaker. Tekan `q` untuk berhenti. |
| `game` | 🎲 Game tebak angka 1-100. Ketik `q` untuk keluar. |
| `ring0 [level]` | 🔫 **RING 0: Tahan Posisi**, game FPS 3D orisinal. Lihat [RING 0](#-ring-0-tahan-posisi). |

### ⌨️ Shortcut Keyboard
| Tombol | 📝 Fungsi |
| :--- | :--- |
| `↑` / `↓` | Menelusuri *history* perintah (16 terakhir). |
| `←` / `→` | Menggeser kursor untuk mengedit di tengah baris. |
| `Tab` | *Autocomplete* nama command / file. |
| `Ctrl+C` | Menghentikan program yang sedang berjalan di *foreground*, atau membatalkan baris yang sedang diketik. |
| `Caps Lock` | Huruf kapital. |

---

## 🔫 RING 0: Tahan Posisi

Game *first-person shooter* orisinal yang ditulis dari nol untuk tapOS: tanpa library, tanpa FPU, dengan karakter, gambar, level, dan musik sendiri. Turun dari Ring 3 ke Ring 0 lewat tiga level, lalu hapus **The Bloatware**.

| Tombol | Fungsi |
| :--- | :--- |
| `W` `A` `S` `D` | Bergerak |
| `←` `→` / mouse | Berputar |
| `Spasi` / klik kiri | Menembak |
| `E` | Membuka pintu, memakai tombol keluar |
| `1` `2` `3` | Ganti alat: Poke, Interrupt, Burst |
| `Tab` | Peta |
| `M` | Musik mati/nyala |
| `Esc` | Jeda dan menu |

**Tahan Posisi**: diam selama 1,5 detik, dan tembakan berikutnya tiga kali lebih kuat.

Progres disimpan di `/ring0.sav` setiap mulai level baru. `ring0 2` langsung membuka level 2. `make run-nodbg` membuat ulang disk; setelah build pertama, pakai `make run-nodbg-persist` agar progres tidak hilang.

Kode game ada di `src/ring0/` (hanya `platform.c` yang memanggil tapOS). Gambar, font, dan peta ada di `tools/ring0/` dan dirakit menjadi `ring0.dat` saat build; peta berupa teks biasa sehingga mudah diubah.

---

## 🚀 Cara Build & Run

Pastikan Anda memiliki *dependencies* berikut: `gcc` (dengan dukungan `-m32`), `nasm`, `make`, `genisoimage`, `python3`, `qemu-img`, dan `qemu-system-i386`.

1.  **Clean System**

    Jika ingin membersihkan build sebelumnya:
    ```bash
    make clean
    ```

2.  **Jalankan OS**

    Lakukan kompilasi seluruh source code dan pembuatan image OS, serta jalankan tapOS menggunakan emulator QEMU:
    ```bash
    make run-nodbg
    ```

    `make run` menjalankan QEMU dengan `-s -S` sehingga OS **menunggu debugger GDB** terhubung di port 1234 (lihat konfigurasi `.vscode/launch.json`). Gunakan `make run-nodbg` untuk langsung menjalankan OS.

    Pada `make run-nodbg`, log kernel dan seluruh output console muncul di terminal (serial port COM1). Pada `make run`, log serial ditulis ke `bin/serial.log`.

3.  **Jalankan Test**

    ```bash
    make test-fs    # unit test filesystem di host (AddressSanitizer + UBSan)
    make test-ring0 # logika RING 0 di host; bot memainkan semua level sampai tamat
    make test-e2e   # boot tapOS di QEMU headless, ketik perintah, cek output (3 bagian paralel)
    make test       # semuanya
    ```

    Test yang sama dijalankan otomatis oleh GitHub Actions (`.github/workflows/ci.yml`) di setiap push ke `main` dan setiap pull request.

## 🎨 Maskot Kelompok

Berikut adalah maskot resmi kelompok kami yang melambangkan semangat tapOS kami:

![Mascot](mascot.jpg)

---
*Dibuat untuk memenuhi Tugas Besar IF2130 Sistem Operasi 2025/2026 - Institut Teknologi Bandung.*
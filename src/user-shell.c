/**
 * user-shell.c
 * * Program shell sederhana untuk IF2130 OS.
 * Berjalan di Ring 3 (User Mode).
 * Menggunakan syscall (int 0x30) untuk berinteraksi dengan kernel.
 */

#include <stdint.h>
#include <stddef.h> // Untuk NULL
#include "header/filesystem/ext2.h" // Untuk struct EXT2DriverRequest

// --- Konstanta ---
#define MAX_CMD_LEN 256
#define MAX_ARGS 16
#define MAX_PATH_LEN 256
#define MAX_LS_BUFFER (BLOCK_SIZE * 2) // Buffer 1KB untuk 'ls'
#define MAX_CAT_BUFFER (BLOCK_SIZE * 4) // Buffer 2KB untuk 'cat'

// Warna Framebuffer
#define FG_WHITE 0x07
#define FG_LIGHT_GREEN 0x0A
#define FG_LIGHT_CYAN 0x0B
#define FG_LIGHT_RED 0x0C
#define FG_YELLOW 0x0E

// --- Wrapper Syscall (User-Side) ---

/**
 * Wrapper untuk int 0x30
 * Menggunakan inline assembly untuk memanggil kernel.
 */
void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    // PENTING: Pindahkan register secara berurutan
    // EAX harus *terakhir* karena gcc mungkin menggunakannya untuk scratch.
    __asm__ volatile("mov %0, %%ebx" : /* <Empty> */ : "r"(ebx));
    __asm__ volatile("mov %0, %%ecx" : /* <Empty> */ : "r"(ecx));
    __asm__ volatile("mov %0, %%edx" : /* <Empty> */ : "r"(edx));
    __asm__ volatile("mov %0, %%eax" : /* <Empty> */ : "r"(eax));
    __asm__ volatile("int $0x30");
}

// Wrapper C untuk syscall
void sys_putchar(char c, uint8_t color) {
    syscall(5, (uint32_t)c, (uint32_t)color, 0);
}

void sys_puts(const char* str, uint8_t color) {
    syscall(6, (uint32_t)str, 0, (uint32_t)color); // ecx (len) diabaikan di kernel
}

char sys_getchar(void) {
    char c = 0;
    syscall(4, (uint32_t)&c, 0, 0);
    return c;
}

void sys_activate_keyboard(void) {
    syscall(7, 0, 0, 0);
}

int8_t sys_read(struct EXT2DriverRequest* req) {
    int8_t retcode;
    syscall(0, (uint32_t)req, (uint32_t)&retcode, 0);
    return retcode;
}

int8_t sys_readdir(struct EXT2DriverRequest* req) {
    int8_t retcode;
    syscall(1, (uint32_t)req, (uint32_t)&retcode, 0);
    return retcode;
}

int8_t sys_write(struct EXT2DriverRequest* req) {
    int8_t retcode;
    syscall(2, (uint32_t)req, (uint32_t)&retcode, 0);
    return retcode;
}

int8_t sys_delete(struct EXT2DriverRequest* req) {
    int8_t retcode;
    syscall(3, (uint32_t)req, (uint32_t)&retcode, 0);
    return retcode;
}


// --- Library String (User-Side) ---
// Kita butuh `strcmp` dan `strsplit` di user-mode juga.
// Karena `string.c` di-link ke user-shell (sesuai Makefile),
// kita cukup deklarasikan di sini.
extern int strcmp(const char *s1, const char *s2);
extern int strsplit(char *str, char delim, char *argv[]);
extern size_t strlen(const char *str);
extern char *strcpy(char *dest, const char *src);
extern char *strcat(char *dest, const char *src);


// --- Shell Globals ---
static char g_cwd_path[MAX_PATH_LEN];
static uint32_t g_cwd_inode;
static char g_ls_buffer[MAX_LS_BUFFER]; // Buffer untuk read_directory
static char g_cat_buffer[MAX_CAT_BUFFER]; // Buffer untuk read file

// --- Fungsi Utilitas Shell ---

/**
 * Print string sederhana ke layar
 */
void puts(const char* str) {
    sys_puts(str, FG_WHITE);
}

/**
 * Print string error ke layar
 */
void puts_err(const char* str) {
    sys_puts(str, FG_LIGHT_RED);
}

/**
 * Membaca satu baris input dari keyboard.
 * Meng-handle backspace dan echo karakter.
 */
void readline(char* buffer, int max_len) {
    int i = 0;
    while (i < (max_len - 1)) {
        char c = sys_getchar();
        if (c == 0) {
            continue; // Buffer keyboard kosong
        }

        if (c == '\n') {
            // Enter
            buffer[i] = '\0';
            sys_putchar('\n', FG_WHITE);
            return;
        } else if (c == '\b') {
            // Backspace
            if (i > 0) {
                i--;
                sys_putchar('\b', FG_WHITE);
            }
        } else {
            // Karakter biasa
            buffer[i] = c;
            sys_putchar(c, FG_WHITE);
            i++;
        }
    }
    buffer[i] = '\0'; // Pastikan null-terminated
    sys_putchar('\n', FG_WHITE);
}

/**
 * Helper untuk mencari inode dari sebuah nama file/dir di CWD.
 * Menggunakan buffer g_ls_buffer.
 */
uint32_t find_inode(const char* name, uint8_t* file_type) {
    struct EXT2DriverRequest req = {
        .buf = g_ls_buffer,
        .name = "/", // Nama dummy, kita baca berdasarkan inode
        .name_len = 1,
        .parent_inode = g_cwd_inode,
        .buffer_size = MAX_LS_BUFFER,
    };
    
    // Trik: Untuk membaca CWD, kita minta readdir ke inode CWD itu sendiri
    int8_t ret = sys_readdir(&req);
    if (ret != 0) {
        return 0; // Gagal baca
    }

    struct EXT2DirectoryEntry* entry = (struct EXT2DirectoryEntry*) g_ls_buffer;
    uint32_t offset = 0;
    while (offset < MAX_LS_BUFFER && entry->inode != 0) {
        // Ambil nama entry
        char entry_name[256];
        char* name_ptr = (char*)entry + sizeof(struct EXT2DirectoryEntry);
        int j;
        for (j = 0; j < entry->name_len; j++) {
            entry_name[j] = name_ptr[j];
        }
        entry_name[j] = '\0';

        // Bandingkan
        if (strcmp(name, entry_name) == 0) {
            if (file_type != NULL) {
                *file_type = entry->file_type;
            }
            return entry->inode;
        }
        
        offset += entry->rec_len;
        entry = (struct EXT2DirectoryEntry*) (g_ls_buffer + offset);
    }

    return 0; // Tidak ketemu
}


// --- Handler Perintah Shell ---

void handle_ls(void) {
    struct EXT2DriverRequest req = {
        .buf = g_ls_buffer,
        .name = "/", // Dummy, kita baca inode CWD
        .name_len = 1,
        .parent_inode = g_cwd_inode,
        .buffer_size = MAX_LS_BUFFER,
    };

    // Trik: Untuk 'ls', kita panggil read_directory() pada inode CWD
    int8_t ret = sys_readdir(&req);
    if (ret != 0) {
        puts_err("ls: Gagal membaca direktori.\n");
        return;
    }

    struct EXT2DirectoryEntry* entry = (struct EXT2DirectoryEntry*) g_ls_buffer;
    uint32_t offset = 0;

    while (offset < MAX_LS_BUFFER && entry->inode != 0) {
        // Print nama file
        char* name_ptr = (char*)entry + sizeof(struct EXT2DirectoryEntry);
        for (int i = 0; i < entry->name_len; i++) {
            if (entry->file_type == EXT2_FT_DIR) {
                sys_putchar(name_ptr[i], FG_LIGHT_CYAN); // Direktori warna cyan
            } else {
                sys_putchar(name_ptr[i], FG_WHITE); // File warna putih
            }
        }

        if (entry->file_type == EXT2_FT_DIR) {
            sys_putchar('/', FG_LIGHT_CYAN);
        }

        sys_putchar(' ', FG_WHITE);
        
        offset += entry->rec_len;
        entry = (struct EXT2DirectoryEntry*) (g_ls_buffer + offset);
    }
    sys_putchar('\n', FG_WHITE);
}

void handle_cat(const char* filename) {
    if (filename == NULL) {
        puts_err("cat: Butuh nama file.\n");
        return;
    }
    
    struct EXT2DriverRequest req = {
        .buf = g_cat_buffer,
        .name = (char*)filename,
        .name_len = strlen(filename),
        .parent_inode = g_cwd_inode,
        .buffer_size = MAX_CAT_BUFFER,
    };

    int8_t ret = sys_read(&req);
    if (ret == 0) {
        // Sukses
        g_cat_buffer[req.buffer_size] = '\0'; // Pastikan null-terminated
        puts(g_cat_buffer);
        if (g_cat_buffer[req.buffer_size - 1] != '\n') {
            sys_putchar('\n', FG_WHITE);
        }
    } else if (ret == 1) {
        puts_err("cat: Ini adalah direktori.\n");
    } else if (ret == 3) {
        puts_err("cat: File tidak ditemukan.\n");
    } else {
        puts_err("cat: Gagal membaca file.\n");
    }
}

void handle_mkdir(const char* dirname) {
    if (dirname == NULL) {
        puts_err("mkdir: Butuh nama direktori.\n");
        return;
    }

    struct EXT2DriverRequest req = {
        .buf = NULL, // buffer_size 0 berarti buat direktori
        .name = (char*)dirname,
        .name_len = strlen(dirname),
        .parent_inode = g_cwd_inode,
        .buffer_size = 0,
    };

    int8_t ret = sys_write(&req);
    if (ret == 1) {
        puts_err("mkdir: File/direktori sudah ada.\n");
    } else if (ret != 0) {
        puts_err("mkdir: Gagal membuat direktori.\n");
    }
}

void handle_cd(const char* path) {
    if (path == NULL) {
        puts_err("cd: Butuh path.\n");
        return;
    }

    uint8_t file_type;
    uint32_t new_inode;

    if (strcmp(path, "..") == 0) {
        if (g_cwd_inode == 1) return; // Sudah di root
        
        new_inode = find_inode("..", &file_type);
        if (new_inode == 0) {
            puts_err("cd: Error, tidak bisa menemukan parent '..'\n");
            return;
        }
        
        // Hapus bagian terakhir dari g_cwd_path
        int len = strlen(g_cwd_path);
        for (int i = len - 1; i > 0; i--) {
            if (g_cwd_path[i] == '/') {
                g_cwd_path[i] = '\0';
                break;
            }
        }
        if (strlen(g_cwd_path) == 0) strcpy(g_cwd_path, "/");

    } else {
        new_inode = find_inode(path, &file_type);
        if (new_inode == 0) {
            puts_err("cd: Direktori tidak ditemukan.\n");
            return;
        }
        if (file_type != EXT2_FT_DIR) {
            puts_err("cd: Bukan direktori.\n");
            return;
        }
        
        // Update path string
        if (g_cwd_inode != 1) { // Jangan tambahkan '//'
            strcat(g_cwd_path, "/");
        }
        strcat(g_cwd_path, path);
    }

    g_cwd_inode = new_inode;
}

void handle_help(void) {
    puts("IF2130 Shell Sederhana\n");
    puts("Perintah yang tersedia:\n");
    puts("  ls       - Menampilkan isi direktori\n");
    puts("  cd [path]  - Pindah direktori (mendukung '..')\n");
    puts("  cat [file] - Menampilkan isi file\n");
    puts("  mkdir [dir] - Membuat direktori baru\n");
    puts("  help     - Menampilkan pesan ini\n");
}


// --- Main Entry Point ---

int main(void) {
    char cmd_buffer[MAX_CMD_LEN];
    char* argv[MAX_ARGS];
    int argc;

    // Inisialisasi state shell
    g_cwd_inode = 1; // Root inode
    strcpy(g_cwd_path, "/");

    // Aktifkan keyboard input via syscall
    sys_activate_keyboard();

    puts("Selamat datang di IF2130 OS!\nKetik 'help' untuk daftar perintah.\n");

    // REPL (Read-Eval-Print Loop)
    while (1) {
        // 1. READ
        sys_puts("OS:", FG_LIGHT_GREEN);
        sys_puts(g_cwd_path, FG_LIGHT_CYAN);
        sys_puts("$ ", FG_LIGHT_GREEN);

        readline(cmd_buffer, MAX_CMD_LEN);

        // 2. EVAL
        argc = strsplit(cmd_buffer, ' ', argv);
        if (argc == 0) {
            continue; // Input kosong
        }

        // 3. PRINT (Execute)
        if (strcmp(argv[0], "ls") == 0) {
            handle_ls();
        } else if (strcmp(argv[0], "cat") == 0) {
            handle_cat(argv[1]);
        } else if (strcmp(argv[0], "mkdir") == 0) {
            handle_mkdir(argv[1]);
        } else if (strcmp(argv[0], "cd") == 0) {
            handle_cd(argv[1]);
        } else if (strcmp(argv[0], "help") == 0) {
            handle_help();
        } else {
            sys_puts("Perintah tidak dikenal: ", FG_LIGHT_RED);
            puts_err(argv[0]);
            sys_putchar('\n', FG_WHITE);
        }
    }

    return 0; 
}
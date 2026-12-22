#include <stdint.h>
#include "header/stdlib/syscall.h"
#include "header/filesystem/ext2.h"
#include "header/driver/disk.h"
#include "header/stdlib/string.h"
#include "header/driver/keyboard.h" // KEY_ARROW_UP, KEY_CTRL_C, ... (key codes only)

#define CMD_BUFFER_SIZE 256
#define MAX_ARGS 16
#define PROMPT_STR "user@tapOS"
#define PROMPT_COLOR 0x0A // Hijau Terang
#define PATH_COLOR   0x09 // Biru Terang
#define SEPARATOR_COLOR 0x0F // Putih
#define ERROR_COLOR 0x0C // Merah
#define OUTPUT_COLOR 0x07 // Abu-abu terang (Standard)
#define DIR_COLOR 0x0B // Cyan
#define HEADER_COLOR 0x0E // Kuning
#define MAX_PATH_DIRS 8
#define PATH_CONFIG_FILE "path.cfg"

#define NOTE_C4  262  // Ref C3
#define NOTE_CS4 278  // Ref C3sus
#define NOTE_D4  294  // Ref D3
#define NOTE_DS4 312  // Ref D3sus
#define NOTE_E4  330  // Ref E3
#define NOTE_F4  350  // Ref F3
#define NOTE_FS4 370  // Ref F3sus
#define NOTE_G4  392  // Ref G3
#define NOTE_GS4 416  // Ref G3sus
#define NOTE_A4  440  // Ref A3
#define NOTE_AS4 466  // Ref A3sus
#define NOTE_B4  494  // Ref B3
#define NOTE_C5  524  // Ref C4
#define NOTE_CS5 554  // Ref C4sus
#define NOTE_D5  588  // Ref D4
#define NOTE_DS5 622  // Ref D4sus
#define NOTE_E5  660  // Ref E4
#define NOTE_F5  698  // Ref F4
#define NOTE_FS5 740  // Ref F4sus
#define NOTE_G5  784  // Ref G4
#define NOTE_GS5 830  // Ref G4sus
#define NOTE_A5  880  // Ref A4
#define NOTE_AS5 932  // Ref A4sus
#define NOTE_B5  988  // Ref B4
#define NOTE_C6  1046 // Ref C5

#define BIG_BUFFER_SIZE (256 * 1024)
// 799 frames over the 3:39 (219 s) original video -> ~274 ms per frame keeps it in sync
#define BADAPPLE_FRAME_MS 274
#define VGA_WIDTH 80
#define VGA_HEIGHT 25

// Shared buffer for big file operations (badapple frames, cp, grep, sh).
// Must really be BIG_BUFFER_SIZE: it used to be 8 KB while badapple read 256 KB into it,
// silently overwriting the shell's other globals.
uint8_t fs_buffer[BIG_BUFFER_SIZE];
uint8_t dir_list_buf[EXT2_DIR_MAX_SIZE];

struct ProcessCreateRequest {
    const char* executable_path;
    uint32_t argc;
    char** argv;
} __attribute__((packed));

char cmd_buffer[CMD_BUFFER_SIZE];
char* argv[MAX_ARGS];
int argc;
uint32_t current_inode = 1; 
char current_path_str[256] = "/";
char path_dirs[MAX_PATH_DIRS][64]; 
int path_count = 0;

void puts(const char* str, uint8_t color);
int32_t syscall_exec(struct ProcessCreateRequest* req);
void exec_program(char* prog_name, int p_argc, char* p_argv[], bool background);
void cmd_jobs();
void cmd_echo();
void reap_background_jobs();

void load_persistent_path();
void save_persistent_path();
void cmd_export();

/**
 * @brief Wrapper C untuk memanggil interrupt syscall 0x30
 */

int32_t syscall_exec(struct ProcessCreateRequest* req) {
    int32_t ret = -1;
    syscall(SYSCALL_EXEC, (uint32_t)req, (uint32_t)&ret, 0);
    return ret;
}

void syscall_kill(uint32_t pid) {
    bool ret;
    syscall(SYSCALL_KILL, pid, (uint32_t)&ret, 0);
    
    if (ret) {
        puts("Process killed.\n", OUTPUT_COLOR);
    } else {
        puts("Failed to kill process.\n", ERROR_COLOR);
    }
}

/**
 * Wait for a child. pid 0 = any child. flags: WAIT_NOHANG.
 * @return reaped pid, 0 if none finished yet (WAIT_NOHANG), -1 if no such child
 */
int32_t syscall_wait(uint32_t pid, int32_t *exit_code, uint32_t flags) {
    struct WaitResult result = { .pid = -1, .exit_code = 0 };
    syscall(SYSCALL_WAIT, pid, (uint32_t) &result, flags);
    if (exit_code != NULL) *exit_code = result.exit_code;
    return result.pid;
}

void syscall_set_foreground(uint32_t pid) {
    syscall(SYSCALL_SET_FOREGROUND, pid, 0, 0);
}

void syscall_beep() {
    syscall(SYSCALL_BEEP, 0, 0, 0);
}
void syscall_ps(struct ProcessInfo* buffer, uint32_t max_count) {
    syscall(SYSCALL_PS, (uint32_t)buffer, max_count, 0);
}

void syscall_clear() {
    syscall(SYSCALL_CLEAR_SCREEN, 0, 0, 0);
}

void syscall_tone(uint32_t freq, uint32_t duration) {
    syscall(SYSCALL_TONE, freq, duration, 0);
}

void init_path() {
    load_persistent_path();
}

// Update fungsi exec untuk mencari di PATH
/* ================================ PROGRAMS & JOBS ================================ */

#define MAX_JOBS 8

struct Job {
    int32_t pid;  // 0 = free slot
    char name[32];
};

struct Job jobs[MAX_JOBS];
int32_t last_exit_code = 0; // exit code of the last program run in the foreground ($?)

/**
 * Start prog_name: as given (path from root), then in every PATH directory.
 * @return pid of the new process, or -1 if no executable was found
 */
int32_t spawn_program(char* prog_name, int p_argc, char* p_argv[]) {
    struct ProcessCreateRequest req;
    req.argc = p_argc;
    req.argv = p_argv;

    // 1. Coba path langsung
    req.executable_path = prog_name;
    int32_t pid = syscall_exec(&req);
    if (pid > 0) return pid;

    // 2. Jika tidak ada slash, cari di PATH
    for (size_t i = 0; i < strlen(prog_name); i++) {
        if (prog_name[i] == '/') return -1;
    }

    char tmp_path[128];
    for (int i = 0; i < path_count; i++) {
        size_t dir_len = strlen(path_dirs[i]);
        if (dir_len == 0 || dir_len + 1 + strlen(prog_name) >= sizeof(tmp_path)) continue;

        memset(tmp_path, 0, sizeof(tmp_path));
        strcpy(tmp_path, path_dirs[i]);
        if (path_dirs[i][dir_len - 1] != '/') {
            strcat(tmp_path, "/");
        }
        strcat(tmp_path, prog_name);

        req.executable_path = tmp_path;
        pid = syscall_exec(&req);
        if (pid > 0) return pid;
    }
    return -1;
}

void print_number(int32_t value, uint8_t color) {
    char buf[12];
    int i = 11;
    bool negative = value < 0;
    uint32_t v = negative ? (uint32_t) -value : (uint32_t) value;
    buf[i] = '\0';
    do { buf[--i] = '0' + v % 10; v /= 10; } while (v > 0);
    if (negative) buf[--i] = '-';
    puts(&buf[i], color);
}

bool job_add(int32_t pid, const char *name) {
    for (int i = 0; i < MAX_JOBS; i++) {
        if (jobs[i].pid != 0) continue;
        jobs[i].pid = pid;
        memset(jobs[i].name, 0, sizeof(jobs[i].name));
        memcpy(jobs[i].name, name, strlen(name) < 31 ? strlen(name) : 31);
        return true;
    }
    return false;
}

/**
 * Run a program. In the foreground the shell makes it the Ctrl+C target and
 * sleeps in wait() until it exits; in the background it is registered as a job.
 */
void exec_program(char* prog_name, int p_argc, char* p_argv[], bool background) {
    int32_t pid = spawn_program(prog_name, p_argc, p_argv);
    if (pid <= 0) {
        puts("Command not found: ", ERROR_COLOR);
        puts(prog_name, ERROR_COLOR);
        puts("\n", ERROR_COLOR);
        last_exit_code = 127;
        return;
    }

    if (background) {
        job_add(pid, prog_name);
        puts("[", OUTPUT_COLOR);
        print_number(pid, OUTPUT_COLOR);
        puts("] ", OUTPUT_COLOR);
        puts(prog_name, OUTPUT_COLOR);
        puts(" running in background\n", OUTPUT_COLOR);
        return;
    }

    syscall_set_foreground(pid); // Ctrl+C now terminates the program, not the shell line
    int32_t exit_code = 0;
    syscall_wait(pid, &exit_code, 0);
    syscall_set_foreground(0);

    last_exit_code = exit_code;
    if (exit_code == 130) {
        puts("^C\n", ERROR_COLOR);
    } else if (exit_code == 137) {
        puts("Killed\n", ERROR_COLOR);
    }
}

/**
 * Collect background jobs that have finished (without blocking) and report them,
 * like bash does before printing the prompt. Without this they would stay zombies.
 */
void reap_background_jobs() {
    int32_t exit_code;
    int32_t pid;
    while ((pid = syscall_wait(0, &exit_code, WAIT_NOHANG)) > 0) {
        const char *name = "?";
        for (int i = 0; i < MAX_JOBS; i++) {
            if (jobs[i].pid == pid) {
                name = jobs[i].name;
                jobs[i].pid = 0;
                break;
            }
        }
        puts("[", HEADER_COLOR);
        print_number(pid, HEADER_COLOR);
        puts("] ", HEADER_COLOR);
        if (exit_code == 0) {
            puts("Done     ", HEADER_COLOR);
        } else if (exit_code == 137) {
            puts("Killed   ", HEADER_COLOR);
        } else {
            puts("Exit ", HEADER_COLOR);
            print_number(exit_code, HEADER_COLOR);
            puts("   ", HEADER_COLOR);
        }
        puts(name, HEADER_COLOR);
        puts("\n", HEADER_COLOR);
    }
}

void cmd_jobs() {
    reap_background_jobs(); // report finished jobs first, then list what still runs
    bool any = false;
    for (int i = 0; i < MAX_JOBS; i++) {
        if (jobs[i].pid == 0) continue;
        any = true;
        puts("[", OUTPUT_COLOR);
        print_number(jobs[i].pid, OUTPUT_COLOR);
        puts("] Running  ", OUTPUT_COLOR);
        puts(jobs[i].name, OUTPUT_COLOR);
        puts("\n", OUTPUT_COLOR);
    }
    if (!any) puts("No background jobs.\n", OUTPUT_COLOR);
}

// echo: print the arguments; "$?" was already replaced by parse_command
void cmd_echo() {
    for (int i = 1; i < argc; i++) {
        puts(argv[i], OUTPUT_COLOR);
        if (i + 1 < argc) puts(" ", OUTPUT_COLOR);
    }
    puts("\n", OUTPUT_COLOR);
}

void puts(const char* str, uint8_t color) {
    syscall(SYSCALL_PUTS, (uint32_t)str, strlen(str), (uint32_t)color);
}

// Non-blocking: 0 if no key is waiting (used to poll for 'q' during animations)
char getchar() {
    char c = 0;
    syscall(SYSCALL_GETCHAR, (uint32_t)&c, 0, 0);
    return c;
}

// Blocking: the shell sleeps (no CPU used) until a key is pressed
char getchar_blocking() {
    char c = 0;
    syscall(SYSCALL_GETCHAR, (uint32_t)&c, GETCHAR_BLOCKING, 0);
    return c;
}

void activate_keyboard() {
    syscall(SYSCALL_KEYBOARD_ACTIVATE, 0, 0, 0);
}

int8_t read_file(struct EXT2DriverRequest* req) {
    int8_t retcode = -1;
    syscall(SYSCALL_READ, (uint32_t)req, (uint32_t)&retcode, 0);
    return retcode;
}

int8_t read_directory(struct EXT2DriverRequest* req) {
    int8_t retcode = -1;
    syscall(SYSCALL_READ_DIRECTORY, (uint32_t)req, (uint32_t)&retcode, 0);
    return retcode;
}

int8_t write_file(struct EXT2DriverRequest* req) {
    int8_t retcode = -1;
    syscall(SYSCALL_WRITE, (uint32_t)req, (uint32_t)&retcode, 0);
    return retcode;
}

int8_t delete_file(struct EXT2DriverRequest* req) {
    int8_t retcode = -1;
    syscall(SYSCALL_DELETE, (uint32_t)req, (uint32_t)&retcode, 0);
    return retcode;
}

uint32_t find_inode(struct EXT2DriverRequest* req) {
    uint32_t inode_num = 0;
    syscall(SYSCALL_FIND_ENTRY, (uint32_t)req, (uint32_t)&inode_num, 0);
    return inode_num;
}

// --- Implementasi Logika Persistence ---

/** * Menyimpan array path_dirs ke file path.cfg di root directory.
 * Format file: "path1\npath2\npath3"
 */
void save_persistent_path() {
    // 1. Hapus file konfigurasi lama jika ada (agar bisa overwrite)
    struct EXT2DriverRequest req_del = {
        .parent_inode = 1, // Root
        .name = PATH_CONFIG_FILE,
        .name_len = strlen(PATH_CONFIG_FILE)
    };
    delete_file(&req_del); // Abaikan error jika file belum ada

    // 2. Susun konten file dari array path_dirs
    char file_content[BLOCK_SIZE]; // Buffer 512 bytes
    memset(file_content, 0, BLOCK_SIZE);
    
    int offset = 0;
    for (int i = 0; i < path_count; i++) {
        int len = strlen(path_dirs[i]);
        if (offset + len + 1 >= BLOCK_SIZE) break; // Buffer penuh
        
        memcpy(file_content + offset, path_dirs[i], len);
        offset += len;
        file_content[offset] = '\n'; // Delimiter
        offset++;
    }

    // Empty PATH: write nothing. A write with buffer_size 0 would create a
    // *directory* named path.cfg (the FS treats size 0 as mkdir).
    if (offset == 0) return;

    // 3. Tulis file konfigurasi baru
    struct EXT2DriverRequest req_write = {
        .buf = file_content,
        .name = PATH_CONFIG_FILE,
        .name_len = strlen(PATH_CONFIG_FILE),
        .parent_inode = 1, // Simpan di Root
        .buffer_size = offset // Ukuran data yg ditulis
    };
    
    int8_t ret = write_file(&req_write);
    if (ret != 0) {
        puts("Warning: Failed to save PATH persistence.\n", ERROR_COLOR);
    }
}

/**
 * Membaca path.cfg dan mengisi array path_dirs.
 * Jika file tidak ada, set default ke "/"
 */
void load_persistent_path() {
    uint8_t buffer[BLOCK_SIZE];
    memset(buffer, 0, BLOCK_SIZE);

    struct EXT2DriverRequest req_read = {
        .buf = buffer,
        .name = PATH_CONFIG_FILE,
        .name_len = strlen(PATH_CONFIG_FILE),
        .parent_inode = 1, // Root
        .buffer_size = BLOCK_SIZE
    };

    int8_t ret = read_file(&req_read);

    // Reset path memory
    path_count = 0;
    memset(path_dirs, 0, sizeof(path_dirs));

    if (ret == 0) {
        // File ditemukan, parsing konten (pisahkan dengan newline)
        char* content = (char*)buffer;
        int i = 0;
        int path_idx = 0;
        int char_idx = 0;

        while (content[i] != '\0' && path_idx < MAX_PATH_DIRS) {
            if (content[i] == '\n') {
                path_dirs[path_idx][char_idx] = '\0'; // Null terminate string
                path_idx++;
                char_idx = 0;
            } else {
                if (char_idx < 63) {
                    path_dirs[path_idx][char_idx] = content[i];
                    char_idx++;
                }
            }
            i++;
        }
        path_count = path_idx;
        
        // Handle jika file tidak diakhiri newline
        if (char_idx > 0 && path_count < MAX_PATH_DIRS) {
             path_dirs[path_count][char_idx] = '\0';
             path_count++;
        }

    } else {
        // File tidak ditemukan atau error, gunakan default
        strcpy(path_dirs[0], "/");
        path_count = 1;
        save_persistent_path(); // Buat file default
    }
}

// Deklarasi fungsi command
void cmd_ls(char *path);
void cmd_cat(char* filename);
void cmd_cd(char* dirname);
void cmd_mkdir(char* dirname);
void cmd_rm(char* path, bool recursive);
int cmd_cp(char* src, char* dst);
void cmd_mv(char* src, char* dst);
void cmd_find(char* filename);
void cmd_grep(char* pattern, char* filename);
void cmd_clear();
void cmd_ps();
void cmd_shutdown();
void cmd_help();
void cmd_badapple();
void cmd_sh(char* filename);
void cmd_music();
void print_logo();

int copy_recursive(uint32_t src_inode, uint32_t dst_parent_inode, char* dst_name);
uint32_t resolve_path(char* path);
uint32_t resolve_parent(const char *path, char *name_out);
bool is_directory_inode(uint32_t inode);
bool inode_is_within(uint32_t inode, uint32_t ancestor);
int8_t remove_entry(uint32_t parent, char *name, bool recursive);
void syscall_sleep(uint32_t ms);
bool user_wants_quit();
int read_dir_table(uint32_t dir_inode, uint8_t *buf);
struct EXT2DirectoryEntry* next_dir_entry(uint8_t *table, int size, int *offset, char *name_out);
bool is_dot_or_dotdot(const char *name);
void resolve_destination(char* src_path, char* dst_path, uint32_t* final_parent_inode, char* final_name);
void find_recursive(uint32_t current_inode, char* current_path, char* target_name);

const char* BUILTIN_CMDS[] = {
    "ls", "cd", "cat", "mkdir", "rm", "cp", "mv", "find", "grep",
    "clear", "ps", "clock", "kill", "exec", "export", "shutdown",
    "help", "badapple", "donut", "sh", "music", "game", "ring0", "jobs", "echo"
};

// Computed from the array so adding a command can never desync the count again
const int BUILTIN_COUNT = sizeof(BUILTIN_CMDS) / sizeof(BUILTIN_CMDS[0]);
void handle_autocomplete(int* current_idx) {
    if (*current_idx == 0) return;

    int start_pos = *current_idx;
    while(start_pos > 0 && cmd_buffer[start_pos-1] != ' ') {
        start_pos--;
    }
    
    char* partial = &cmd_buffer[start_pos];
    int partial_len = *current_idx - start_pos;
    if (partial_len == 0) return;
    
    if (start_pos == 0) { 
        for (int i = 0; i < BUILTIN_COUNT; i++) {
            const char* cmd = BUILTIN_CMDS[i];
        
            bool match = true;
            int cmd_len = strlen(cmd);
            
            if (cmd_len < partial_len) match = false; 
            else {
                for(int j=0; j<partial_len; j++) {
                    if (cmd[j] != partial[j]) { match = false; break; }
                }
            }

            if (match) {
                char* remaining = (char*)cmd + partial_len;
                int rem_len = strlen(remaining);

                if (*current_idx + rem_len < CMD_BUFFER_SIZE - 1) {
                    puts(remaining, PROMPT_COLOR); 
                    
                    for(int k=0; k<rem_len; k++) {
                        cmd_buffer[*current_idx] = remaining[k];
                        (*current_idx)++;
                    }
                    cmd_buffer[*current_idx] = '\0';
                }
                return; 
            }
        }
    }
    
    int size = read_dir_table(current_inode, dir_list_buf);
    int offset = 0;
    char filename[256];
    while (size > 0 && next_dir_entry(dir_list_buf, size, &offset, filename) != NULL) {
        if (filename[0] == '.') continue;
        if (strlen(filename) < (size_t) partial_len || memcmp(filename, partial, partial_len) != 0) continue;

        char* remaining = &filename[partial_len];
        int rem_len = strlen(remaining);
        if (rem_len > 0 && *current_idx + rem_len < CMD_BUFFER_SIZE - 1) {
            puts(remaining, PROMPT_COLOR);
            memcpy(&cmd_buffer[*current_idx], remaining, rem_len);
            *current_idx += rem_len;
            cmd_buffer[*current_idx] = '\0';
        }
        break;
    }
}

/* ============================== COMMAND HISTORY ============================== */

#define HISTORY_SIZE 16

char history[HISTORY_SIZE][CMD_BUFFER_SIZE];
int history_count = 0; // number of commands stored so far

/**
 * Get a previously entered command.
 * @param age 0 = most recent command, 1 = the one before it, ...
 * @return the command, or NULL if there is no command that old
 */
const char* history_get(int age) {
    int stored = history_count < HISTORY_SIZE ? history_count : HISTORY_SIZE;
    if (age < 0 || age >= stored) return NULL;
    // Ring buffer: the newest command lives at index (history_count - 1) % HISTORY_SIZE
    return history[(history_count - 1 - age) % HISTORY_SIZE];
}

/**
 * Store a command that the user just entered (called after Enter is pressed).
 * Ring buffer: once full, the oldest entry is overwritten (O(1), no shifting).
 * Empty lines and immediate repeats are skipped (like bash HISTCONTROL=ignoredups).
 * @param cmd the command line, already '\0' terminated (may be empty)
 */
void history_add(const char *cmd) {
    if (cmd[0] == '\0') return;

    const char *last = history_get(0);
    if (last != NULL && strcmp(last, cmd) == 0) return;

    char *slot = history[history_count % HISTORY_SIZE];
    memset(slot, 0, CMD_BUFFER_SIZE);
    size_t len = strlen(cmd);
    if (len > CMD_BUFFER_SIZE - 1) len = CMD_BUFFER_SIZE - 1;
    memcpy(slot, cmd, len);
    history_count++;
}

void syscall_sleep(uint32_t ms) {
    syscall(SYSCALL_SLEEP_MS, ms, 0, 0);
}

/* ================================ LINE EDITING ================================ */

// Move the text cursor left (negative) or right without erasing
void cursor_move(int32_t delta) {
    if (delta != 0) syscall(SYSCALL_CURSOR_MOVE, (uint32_t) delta, 0, 0);
}

/**
 * Reprint cmd_buffer[from..len), followed by `blanks` spaces to wipe characters
 * left behind by a deletion, then put the cursor back at `from`.
 */
void redraw_from(int from, int len, int blanks) {
    if (len > from) syscall(SYSCALL_PUTS, (uint32_t) &cmd_buffer[from], len - from, OUTPUT_COLOR);
    for (int k = 0; k < blanks; k++) syscall(SYSCALL_PUTCHAR, (uint32_t) ' ', OUTPUT_COLOR, 0);
    cursor_move(-(len - from + blanks));
}

// Erase the line being typed (on screen and in cmd_buffer) and replace it with text
void replace_input_line(int *len, int *pos, const char *text) {
    cursor_move(*len - *pos); // go to the end of the line first
    while (*len > 0) {
        syscall(SYSCALL_PUTCHAR, (uint32_t)'\b', OUTPUT_COLOR, 0);
        (*len)--;
    }
    int n = strlen(text);
    if (n > CMD_BUFFER_SIZE - 1) n = CMD_BUFFER_SIZE - 1;
    memcpy(cmd_buffer, text, n);
    cmd_buffer[n] = '\0';
    *len = n;
    *pos = n;
    puts(cmd_buffer, OUTPUT_COLOR);
}

void read_command() {
    int len = 0;             // number of characters in cmd_buffer
    int pos = 0;             // cursor position inside the line (0..len)
    int history_cursor = -1; // -1 = typing a new line, k = showing history_get(k)
    char c;
    memset(cmd_buffer, 0, CMD_BUFFER_SIZE);

    while (len < CMD_BUFFER_SIZE - 1) {
        c = getchar_blocking();
        if (c == 0) continue;

        if (c == '\n') {
            cursor_move(len - pos); // output must start below the whole line
            cmd_buffer[len] = '\0';
            syscall(SYSCALL_PUTCHAR, (uint32_t)'\n', OUTPUT_COLOR, 0);
            syscall_beep();
            history_add(cmd_buffer);
            return;
        } else if (c == KEY_CTRL_C) {
            cursor_move(len - pos);
            puts("^C\n", ERROR_COLOR);
            cmd_buffer[0] = '\0';
            return;
        } else if (c == KEY_ARROW_UP || c == KEY_ARROW_DOWN) {
            int target = history_cursor + (c == KEY_ARROW_UP ? 1 : -1);
            if (target < -1) continue;
            const char *entry = (target == -1) ? "" : history_get(target);
            if (entry == NULL) continue; // no older command
            history_cursor = target;
            replace_input_line(&len, &pos, entry);
        } else if (c == KEY_ARROW_LEFT) {
            if (pos > 0) { pos--; cursor_move(-1); }
        } else if (c == KEY_ARROW_RIGHT) {
            if (pos < len) { pos++; cursor_move(1); }
        } else if (c == '\b') {
            if (pos == 0) continue;
            if (pos == len) {
                // Fast path at the end of the line
                len--; pos--;
                cmd_buffer[len] = '\0';
                syscall(SYSCALL_PUTCHAR, (uint32_t)'\b', OUTPUT_COLOR, 0);
            } else {
                memmove(&cmd_buffer[pos - 1], &cmd_buffer[pos], len - pos);
                len--; pos--;
                cmd_buffer[len] = '\0';
                cursor_move(-1);
                redraw_from(pos, len, 1);
            }
        } else if (c == '\t') {
            if (pos == len) { // complete only at the end of the line
                cmd_buffer[len] = '\0';
                handle_autocomplete(&len);
                pos = len;
            }
        } else if ((unsigned char) c >= 0x20 && (unsigned char) c < 0x7F) {
            if (pos == len) {
                cmd_buffer[len++] = c;
                pos++;
                syscall(SYSCALL_PUTCHAR, (uint32_t)c, OUTPUT_COLOR, 0);
            } else {
                // Insert in the middle: shift the tail right and redraw it
                memmove(&cmd_buffer[pos + 1], &cmd_buffer[pos], len - pos);
                cmd_buffer[pos] = c;
                len++;
                cmd_buffer[len] = '\0';
                redraw_from(pos, len, 0);
                cursor_move(1);
                pos++;
            }
        }
        // Other control keys (Ctrl+letter except Ctrl+C) are ignored
    }
    cmd_buffer[len] = '\0';
    syscall(SYSCALL_PUTCHAR, (uint32_t)'\n', OUTPUT_COLOR, 0);
}

bool background_requested = false; // command line ended with '&'
char exit_code_text[12];          // "$?" expands to this

void parse_command() {
    argc = 0;
    background_requested = false;
    char* token = strtok(cmd_buffer, " ");
    while (token != NULL && argc < MAX_ARGS) {
        argv[argc] = token;
        argc++;
        token = strtok(NULL, " ");
    }

    if (argc > 0 && !strcmp(argv[argc - 1], "&")) {
        background_requested = true;
        argc--;
    }

    // "$?" -> exit code of the last foreground program
    int32_t code = last_exit_code;
    int i = 11;
    exit_code_text[i] = '\0';
    do { exit_code_text[--i] = '0' + code % 10; code /= 10; } while (code > 0);
    for (int k = 0; k < argc; k++) {
        if (!strcmp(argv[k], "$?")) argv[k] = &exit_code_text[i];
    }
}

void eval_command() {
    if (argc == 0) {
        return;
    }

    if (!strcmp(argv[0], "ls")) {
        cmd_ls(argc >= 2 ? argv[1] : NULL);
    }
    else if (!strcmp(argv[0], "cat")) {
        if (argc >= 2) {
            cmd_cat(argv[1]);
        } else {
            puts("Usage: cat <file>\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "cd")) {
        if (argc >= 2) {
            cmd_cd(argv[1]);
        } else {
            puts("Usage: cd <directory>\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "mkdir")) {
        if (argc >= 2) {
            cmd_mkdir(argv[1]);
        } else {
            puts("Usage: mkdir <directory>\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "rm")) {
        if (argc >= 3 && !strcmp(argv[1], "-r")) {
            cmd_rm(argv[2], true);
        } else if (argc >= 2 && strcmp(argv[1], "-r") != 0) {
            cmd_rm(argv[1], false);
        } else {
            puts("Usage: rm [-r] <path>\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "cp")) {
        if (argc >= 3) {
            cmd_cp(argv[1], argv[2]);
        } else {
            puts("Usage: cp <src> <dst>\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "mv")) {
        if (argc >= 3) {
            cmd_mv(argv[1], argv[2]);
        } else {
            puts("Usage: mv <src> <dst>\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "find")) {
        if (argc >= 2) {
            cmd_find(argv[1]);
        } else {
            puts("Usage: find <name>\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "grep")) {
        if (argc >= 3) {
            cmd_grep(argv[1], argv[2]);
        } else {
            puts("Usage: grep <pattern> <file>\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "clear")) {
        cmd_clear();
    }
    else if (!strcmp(argv[0], "ps")) {
        cmd_ps();
    }
    else if (!strcmp(argv[0], "clock")) {
        // The clock always runs in the background (it never exits by itself)
        char* clock_argv[] = {"clock"};
        exec_program("clock", 1, clock_argv, true);
    }
    else if (!strcmp(argv[0], "jobs")) {
        cmd_jobs();
    }
    else if (!strcmp(argv[0], "echo")) {
        cmd_echo();
    }
    else if (!strcmp(argv[0], "kill")) {
        uint32_t pid = 0;
        bool valid = argc >= 2 && argv[1][0] != '\0' && strlen(argv[1]) <= 5;
        for (char* s = valid ? argv[1] : ""; *s; s++) {
            if (*s < '0' || *s > '9') { valid = false; break; }
            pid = pid * 10 + (*s - '0');
        }
        if (valid && pid > 0) {
            syscall_kill(pid);
        } else {
            puts("Usage: kill <pid>  (see 'ps')\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "exec")) {
        if (argc >= 2) {
             exec_program(argv[1], argc - 1, &argv[1], background_requested);
        } else {
            puts("Usage: exec <program> [args...]\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "help")) {
        cmd_help();
    }
    else if (!strcmp(argv[0], "badapple")) {
        cmd_badapple();
    }
    else if (!strcmp(argv[0], "donut")) {
        char* donut_argv[] = {"donut"};
        exec_program("donut", 1, donut_argv, false);
        cmd_clear(); // donut draws over the whole screen (also when stopped with Ctrl+C)
    }
    else if (!strcmp(argv[0], "sh")) {
        if (argc >= 2) {
            cmd_sh(argv[1]);
        } else {
            puts("Usage: sh <file>\n", ERROR_COLOR);
        }
    }
    else if (!strcmp(argv[0], "export")) {
        cmd_export();
    }
    else if (!strcmp(argv[0], "music")) {
        cmd_music();
    }
    else if (!strcmp(argv[0], "game")) {
        exec_program("game", argc, argv, background_requested);
    }
    else if (!strcmp(argv[0], "shutdown")) {
        cmd_shutdown();
    }
    else {
        // Not a builtin: try to run it as a program (direct path, then PATH),
        // so "hello a b" works like "exec hello a b"
        exec_program(argv[0], argc, argv, background_requested);
    }
}

void print_logo() {
    puts("\n", OUTPUT_COLOR);
    puts("   __                           ______    ______   __ \n", DIR_COLOR);
    puts("  |  \\                         /      \\  /      \\ |  \\\n", DIR_COLOR);
    puts(" _| $$_     ______    ______  |  $$$$$$\\|  $$$$$$\\| $$\n", DIR_COLOR);
    puts("|   $$ \\   |      \\  /      \\ | $$  | $$| $$___\\$$| $$\n", DIR_COLOR);
    puts(" \\$$$$$$    \\$$$$$$\\|  $$$$$$\\| $$  | $$ \\$$    \\ | $$\n", DIR_COLOR);
    puts("  | $$ __  /      $$| $$  | $$| $$  | $$ _\\$$$$$$\\ \\$$\n", DIR_COLOR);
    puts("  | $$|  \\|  $$$$$$$| $$__/ $$| $$__/ $$|  \\__| $$ __ \n", DIR_COLOR);
    puts("   \\$$  $$ \\$$    $$| $$    $$ \\$$    $$ \\$$    $$|  \\\n", DIR_COLOR);
    puts("    \\$$$$   \\$$$$$$$| $$$$$$$   \\$$$$$$   \\$$$$$$  \\$$\n", DIR_COLOR);
    puts("                    | $$                              \n", DIR_COLOR);
    puts("                    | $$                              \n", DIR_COLOR);
    puts("                     \\$$                              \n", DIR_COLOR);
    puts("\n", OUTPUT_COLOR);
    puts("\n", OUTPUT_COLOR);
    puts("\n", OUTPUT_COLOR);
    puts("Welcome back! Type 'help' to see commands.\n", HEADER_COLOR);
    puts("-----------------------------------------\n", 0x08);
}

int main(void) {
    activate_keyboard();
    init_path();
    
    // UI Banner Start
    cmd_clear();

    while (true) {
        reap_background_jobs();

        // UI Prompt Warna-warni
        puts(PROMPT_STR, PROMPT_COLOR);
        puts(":", SEPARATOR_COLOR);
        puts(current_path_str, PATH_COLOR);
        puts("$ ", SEPARATOR_COLOR);

        read_command();
        parse_command();
        eval_command();
    }
    return 0;
}

// TASK C: HELP COMMAND
void cmd_help() {
    puts("\n--- Available Commands ---\n", HEADER_COLOR);
    puts("Filesystem:\n", DIR_COLOR);
    puts("  ls [dir]        - List contents\n", OUTPUT_COLOR);
    puts("  cd <path>       - Change directory (/, .., a/b)\n", OUTPUT_COLOR);
    puts("  mkdir <dir>     - Create directory\n", OUTPUT_COLOR);
    puts("  cat <file>      - Show file content\n", OUTPUT_COLOR);
    puts("  rm [-r] <path>  - Remove file/dir (-r: recursive)\n", OUTPUT_COLOR);
    puts("  cp <src> <dst>  - Copy file/dir\n", OUTPUT_COLOR);
    puts("  mv <src> <dst>  - Move/Rename (instant, no copy)\n", OUTPUT_COLOR);
    puts("  find <name>     - Search recursively\n", OUTPUT_COLOR);
    puts("  grep <pat> <f>  - Search text in file\n", OUTPUT_COLOR);
    
    puts("\nSystem:\n", DIR_COLOR);
    puts("  ps, jobs        - Processes / background jobs\n", OUTPUT_COLOR);
    puts("  kill <pid>      - Kill process\n", OUTPUT_COLOR);
    puts("  <prog> [args] [&] - Run program (&: background)\n", OUTPUT_COLOR);
    puts("  export          - Manage PATH (add/rm/list)\n", OUTPUT_COLOR);
    puts("  sh <file>       - Run shell script\n", OUTPUT_COLOR);
    puts("  clear, echo     - Clear screen / print ($? = exit code)\n", OUTPUT_COLOR);
    puts("  shutdown        - Turn off system\n", OUTPUT_COLOR);
    
    puts("\nSpecial:\n", DIR_COLOR);
    puts("  badapple, donut - Play animation (q to quit)\n", OUTPUT_COLOR);
    puts("  ring0 [level]   - First-person shooter (Esc for the menu)\n", OUTPUT_COLOR);
    puts("  music, game     - Imperial March / guess number\n", OUTPUT_COLOR);
    puts("Keys: Up/Down history, Tab complete, Ctrl+C stop/cancel\n", 0x08);
}

void cmd_sh(char* path) {
    // Own buffer (not fs_buffer): commands inside the script may use fs_buffer
    uint8_t script_buffer[BLOCK_SIZE * 16];
    char name[256];
    uint32_t parent = resolve_parent(path, name);
    struct EXT2DriverRequest req = {
        .buf = script_buffer,
        .name = name,
        .name_len = strlen(name),
        .parent_inode = parent,
        .buffer_size = sizeof(script_buffer) - 1
    };

    int8_t ret = parent == 0 ? 3 : read_file(&req);
    if (ret != 0) {
        puts(ret == 2 ? "sh: script is too large\n" : "sh: script file not found\n", ERROR_COLOR);
        return;
    }
    script_buffer[req.buffer_size] = '\0';
    char* script_content = (char*)script_buffer;
    int len = strlen(script_content);
    int line_start = 0;

    for (int i = 0; i <= len; i++) {
        if (script_content[i] == '\n' || script_content[i] == '\0') {
            int line_len = i - line_start;
            
            if (line_len > 0) {
                memset(cmd_buffer, 0, CMD_BUFFER_SIZE);
                if (line_len >= CMD_BUFFER_SIZE) {
                    line_len = CMD_BUFFER_SIZE - 1;
                }
                
                memcpy(cmd_buffer, &script_content[line_start], line_len);
                cmd_buffer[line_len] = '\0';

                int l = strlen(cmd_buffer);
                if (l > 0 && cmd_buffer[l-1] == '\r') {
                    cmd_buffer[l-1] = '\0';
                }

                puts("+ ", 0x08); 
                puts(cmd_buffer, 0x08);
                puts("\n", 0x08);

                parse_command();
                eval_command();
            }
            line_start = i + 1;
        }
    }
}


void cmd_ls(char *path) {
    uint32_t dir = path == NULL ? current_inode : resolve_path(path);
    if (dir == 0) {
        puts("ls: no such file or directory\n", ERROR_COLOR);
        return;
    }
    if (!is_directory_inode(dir)) {
        puts("ls: not a directory\n", ERROR_COLOR);
        return;
    }

    uint8_t table[EXT2_DIR_MAX_SIZE];
    int size = read_dir_table(dir, table);
    if (size < 0) {
        puts("ls: cannot read directory\n", ERROR_COLOR);
        return;
    }

    // Header Table (UI Improvement)
    puts("Type    | Name\n", HEADER_COLOR);
    puts("--------|--------------------\n", 0x08);

    int offset = 0;
    char filename[256];
    struct EXT2DirectoryEntry *entry;
    while ((entry = next_dir_entry(table, size, &offset, filename)) != NULL) {
        if (entry->file_type == EXT2_FT_DIR) {
            puts("DIR     | ", DIR_COLOR);
            puts(filename, DIR_COLOR);
        } else {
            puts("FILE    | ", OUTPUT_COLOR);
            puts(filename, OUTPUT_COLOR);
        }
        puts("\n", OUTPUT_COLOR);
    }
    puts("\n", OUTPUT_COLOR);
}

void cmd_cat(char* path) {
    char name[256];
    uint32_t parent = resolve_parent(path, name);
    struct EXT2DriverRequest req = {
        .buf = fs_buffer, .name = name, .name_len = strlen(name),
        .parent_inode = parent, .buffer_size = BIG_BUFFER_SIZE
    };

    int8_t ret = parent == 0 ? 3 : read_file(&req);

    if (ret == 1) {
        puts("cat: '", ERROR_COLOR);
        puts(path, ERROR_COLOR);
        puts("' is a directory\n", ERROR_COLOR);
    } else if (ret == 2) {
        puts("cat: file is too large\n", ERROR_COLOR);
    } else if (ret == 3) {
        puts("cat: file not found\n", ERROR_COLOR);
    } else if (ret != 0) {
        puts("cat: error reading file\n", ERROR_COLOR);
    } else {
        // Print exactly file-size bytes (the kernel reports it in buffer_size)
        syscall(SYSCALL_PUTS, (uint32_t) fs_buffer, req.buffer_size, OUTPUT_COLOR);
        puts("\n", OUTPUT_COLOR);
    }
}

/**
 * Apply a (relative or absolute) path to current_path_str, handling "." and "..".
 * Only called after the path was verified to be an existing directory.
 */
void update_path_string(const char *path) {
    char result[256];
    char temp[256];
    strcpy(result, path[0] == '/' ? "/" : current_path_str);
    strcpy(temp, path);

    char *segment = strtok(temp, "/");
    while (segment != NULL) {
        if (!strcmp(segment, "..")) {
            int len = strlen(result);
            while (len > 1 && result[len - 1] != '/') len--; // strip last component
            if (len > 1) len--;                              // and its '/', except root
            result[len] = '\0';
        } else if (strcmp(segment, ".") != 0) {
            if (strlen(result) + strlen(segment) + 2 > sizeof(result)) break;
            if (strcmp(result, "/") != 0) strcat(result, "/");
            strcat(result, segment);
        }
        segment = strtok(NULL, "/");
    }
    strcpy(current_path_str, result);
}

void cmd_cd(char* path) {
    // Supports "..", ".", "/", "a/b", "../x", "/folder1/sub", ...
    uint32_t target = resolve_path(path);
    if (target == 0) {
        puts("cd: directory not found\n", ERROR_COLOR);
        return;
    }
    if (!is_directory_inode(target)) {
        puts("cd: not a directory\n", ERROR_COLOR);
        return;
    }
    current_inode = target;
    update_path_string(path);
}

void cmd_mkdir(char* path) {
    char name[256];
    uint32_t parent = resolve_parent(path, name);
    if (parent == 0 || name[0] == '\0') {
        puts("mkdir: parent directory not found\n", ERROR_COLOR);
        return;
    }
    struct EXT2DriverRequest req = {0};
    req.parent_inode = parent;
    req.name = name;
    req.name_len = strlen(name);
    req.buffer_size = 0;
    int8_t ret = write_file(&req);

    if (ret == 1) {
        puts("mkdir: file or directory already exists\n", ERROR_COLOR);
    } else if (ret != 0) {
        puts("mkdir: failed (disk or directory full?)\n", ERROR_COLOR);
    }
}

/**
 * Delete parent/name. If it is a non-empty directory and recursive is true,
 * its content is deleted first.
 * @return kernel delete code (0 success, 1 not found, 2 not empty, -1 error)
 */
int8_t remove_entry(uint32_t parent, char *name, bool recursive) {
    struct EXT2DriverRequest req = { .parent_inode = parent, .name = name, .name_len = strlen(name) };
    int8_t ret = delete_file(&req);
    if (ret != 2 || !recursive) return ret;

    // Directory not empty: delete its children first. We iterate over our own copy
    // of the directory table, so deleting while iterating is safe.
    uint32_t dir_inode = find_inode(&req);
    uint8_t table[EXT2_DIR_MAX_SIZE];
    int size = read_dir_table(dir_inode, table);
    if (size < 0) return -1;

    int offset = 0;
    char child[256];
    while (next_dir_entry(table, size, &offset, child) != NULL) {
        if (is_dot_or_dotdot(child)) continue;
        int8_t child_ret = remove_entry(dir_inode, child, true);
        if (child_ret != 0) return child_ret;
    }
    return delete_file(&req);
}

void cmd_rm(char* path, bool recursive) {
    char name[256];
    uint32_t parent = resolve_parent(path, name);
    struct EXT2DriverRequest req = { .parent_inode = parent, .name = name, .name_len = strlen(name) };
    uint32_t target = parent == 0 ? 0 : find_inode(&req);
    if (target == 0) {
        puts("rm: file or directory not found\n", ERROR_COLOR);
        return;
    }
    // Deleting the current directory (or one of its parents) would leave the shell
    // inside a directory that no longer exists
    if (inode_is_within(current_inode, target)) {
        puts("rm: cannot remove the current directory or its parent\n", ERROR_COLOR);
        return;
    }

    int8_t ret = remove_entry(parent, name, recursive);
    if (ret == 2) {
        puts("rm: directory is not empty (use rm -r)\n", ERROR_COLOR);
    } else if (ret != 0) {
        puts("rm: an error occurred\n", ERROR_COLOR);
    }
}

/**
 * Copy one regular file using the shared fs_buffer. The size comes from the kernel,
 * so binary files (containing '\0') are copied completely.
 * @return 0 on success, -1 read error, otherwise the write error code
 */
int copy_file(uint32_t src_parent, char *src_name, uint32_t dst_parent, char *dst_name) {
    struct EXT2DriverRequest r = {
        .buf = fs_buffer, .name = src_name, .name_len = strlen(src_name),
        .parent_inode = src_parent, .buffer_size = BIG_BUFFER_SIZE
    };
    if (read_file(&r) != 0) return -1;

    struct EXT2DriverRequest w = {
        .buf = fs_buffer, .name = dst_name, .name_len = strlen(dst_name),
        .parent_inode = dst_parent, .buffer_size = r.buffer_size
    };
    return write_file(&w);
}

int copy_recursive(uint32_t src_inode, uint32_t dst_parent_inode, char* dst_name) {
    if (!is_directory_inode(src_inode)) return -1;

    struct EXT2DriverRequest req_mk = {
        .buf = NULL, .name = dst_name, .name_len = strlen(dst_name),
        .parent_inode = dst_parent_inode, .buffer_size = 0
    };
    if (write_file(&req_mk) != 0) return -1;

    uint32_t new_dst_inode = find_inode(&req_mk);
    if (new_dst_inode == 0) return -1;

    uint8_t table[EXT2_DIR_MAX_SIZE];
    int size = read_dir_table(src_inode, table);
    if (size < 0) return -1;

    int offset = 0;
    char name[256];
    struct EXT2DirectoryEntry *entry;
    while ((entry = next_dir_entry(table, size, &offset, name)) != NULL) {
        if (is_dot_or_dotdot(name)) continue;
        int child_ret = (entry->file_type == EXT2_FT_DIR)
            ? copy_recursive(entry->inode, new_dst_inode, name)
            : copy_file(src_inode, name, new_dst_inode, name);
        if (child_ret != 0) return -1;
    }
    return 0;
}

/* ================================ PATH HELPERS ================================ */

/**
 * @return true if inode is a directory. find_entry_in_dir only succeeds on
 * directories, and every directory contains "." pointing to itself.
 */
bool is_directory_inode(uint32_t inode) {
    struct EXT2DriverRequest req = { .parent_inode = inode, .name = ".", .name_len = 1 };
    return inode != 0 && find_inode(&req) == inode;
}

/**
 * Read the whole directory table of dir_inode into buf (EXT2_DIR_MAX_SIZE bytes).
 * @return table size in bytes, or -1 if dir_inode is not a readable directory
 */
int read_dir_table(uint32_t dir_inode, uint8_t *buf) {
    struct EXT2DriverRequest req = {
        .buf = buf, .name = ".", .name_len = 1, .parent_inode = dir_inode, .buffer_size = EXT2_DIR_MAX_SIZE
    };
    if (read_directory(&req) != 0) return -1;
    return (int) req.buffer_size; // the kernel reports the real size (one or more blocks)
}

/**
 * Iterate over a directory table read by read_dir_table(). Start with *offset = 0.
 * @param name_out receives the '\0' terminated entry name (256 bytes)
 * @return the next used entry, or NULL at the end of the table
 */
struct EXT2DirectoryEntry* next_dir_entry(uint8_t *table, int size, int *offset, char *name_out) {
    while (*offset < size) {
        struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry*)(table + *offset);
        if (entry->rec_len == 0) {
            // Corrupt entry: skip to the next block instead of looping forever
            *offset = (*offset / BLOCK_SIZE + 1) * BLOCK_SIZE;
            continue;
        }
        *offset += entry->rec_len;
        if (entry->inode != 0) {
            memcpy(name_out, (char*) entry + sizeof(struct EXT2DirectoryEntry), entry->name_len);
            name_out[entry->name_len] = '\0';
            return entry;
        }
    }
    return NULL;
}

bool is_dot_or_dotdot(const char *name) {
    return !strcmp(name, ".") || !strcmp(name, "..");
}

/**
 * @return true if `inode` is `ancestor` itself or lies somewhere below it
 * (walks up through ".." entries until the root)
 */
bool inode_is_within(uint32_t inode, uint32_t ancestor) {
    for (int depth = 0; depth < 64 && inode != 0; depth++) {
        if (inode == ancestor) return true;
        if (inode == 1) return false;
        struct EXT2DriverRequest req = { .parent_inode = inode, .name = "..", .name_len = 2 };
        inode = find_inode(&req);
    }
    return false;
}

uint32_t resolve_path(char* path) {
    char temp_path[256];
    memset(temp_path, 0, sizeof(temp_path));
    if (strlen(path) >= sizeof(temp_path)) return 0;
    strcpy(temp_path, path);
    uint32_t curr_inode = current_inode;
    if (path[0] == '/') {
        curr_inode = 1;
    }

    char* segment = strtok(temp_path, "/");
    while (segment != NULL) {
        struct EXT2DriverRequest req = {
            .name = segment, .name_len = strlen(segment), .parent_inode = curr_inode
        };
        uint32_t next_inode = find_inode(&req);
        if (next_inode == 0) return 0;
        curr_inode = next_inode;
        segment = strtok(NULL, "/");
    }
    return curr_inode;
}

/**
 * Split "dir/sub/name" into the inode of "dir/sub" and "name".
 * Relative paths start at the current directory, "/x" starts at root.
 * @param name_out buffer of at least 256 bytes
 * @return inode of the parent directory, 0 if it does not exist
 */
uint32_t resolve_parent(const char *path, char *name_out) {
    int len = strlen(path);
    while (len > 1 && path[len - 1] == '/') len--; // ignore trailing '/'
    if (len >= 256) return 0;

    int slash = -1;
    for (int i = len - 1; i >= 0; i--) {
        if (path[i] == '/') { slash = i; break; }
    }

    memcpy(name_out, path + slash + 1, len - slash - 1);
    name_out[len - slash - 1] = '\0';

    if (slash == -1) return current_inode;
    if (slash == 0)  return 1;

    char parent_path[256];
    memcpy(parent_path, path, slash);
    parent_path[slash] = '\0';
    uint32_t parent = resolve_path(parent_path);
    return is_directory_inode(parent) ? parent : 0;
}

void resolve_destination(char* src_path, char* dst_path, uint32_t* final_parent_inode, char* final_name) {
    char parent_path[256] = {0};
    int len = strlen(dst_path);
    int slash_idx = -1;
    for(int i = len - 1; i >= 0; i--) {
        if (dst_path[i] == '/') { 
            slash_idx = i; 
            break; 
        }
    }

    if (slash_idx != -1) {
        if (slash_idx == 0) {
            strcpy(parent_path, "/");
        } else {
            memcpy(parent_path, dst_path, slash_idx);
            parent_path[slash_idx] = '\0';
        }
        *final_parent_inode = resolve_path(parent_path);
        strcpy(final_name, dst_path + slash_idx + 1);
    } else {
        *final_parent_inode = current_inode;
        strcpy(final_name, dst_path);
    }
    
    if (*final_parent_inode != 0) {
        struct EXT2DriverRequest req_check = {
            .name = final_name, .name_len = strlen(final_name), .parent_inode = *final_parent_inode
        };
        uint32_t possible_dir = find_inode(&req_check);
        if (possible_dir != 0) {
            // Destination exists: copy INTO it only if it really is a directory
            if (is_directory_inode(possible_dir)) {
                *final_parent_inode = possible_dir;
                int src_len = strlen(src_path);
                int s_idx = -1;
                for(int k = src_len - 1; k >= 0; k--) {
                    if (src_path[k] == '/') { 
                        s_idx = k; 
                        break; 
                    }
                }
                strcpy(final_name, src_path + s_idx + 1);
            }
        }
    }
}

int cmd_cp(char* src, char* dst) {
    char src_filename[256];
    uint32_t src_parent_inode;
    char src_path_copy[256];
    strcpy(src_path_copy, src);

    int slash_idx = -1;
    for(int i = strlen(src) - 1; i >= 0; i--) {
        if (src[i] == '/') { 
            slash_idx = i; 
            break; 
        }
    }

    if (slash_idx != -1) {
        if (slash_idx == 0) {
            src_parent_inode = 1;
        } else {
            src_path_copy[slash_idx] = '\0';
            src_parent_inode = resolve_path(src_path_copy);
        }
        strcpy(src_filename, src + slash_idx + 1);
    } else {
        src_parent_inode = current_inode;
        strcpy(src_filename, src);
    }

    if (src_parent_inode == 0) {
        puts("cp: source directory not found\n", ERROR_COLOR);
        return -1;
    }

    struct EXT2DriverRequest req_src = {
        .name = src_filename, .name_len = strlen(src_filename), .parent_inode = src_parent_inode
    };
    uint32_t src_inode = find_inode(&req_src);
    if (src_inode == 0) {
        puts("cp: source file not found\n", ERROR_COLOR);
        return -1;
    }

    uint32_t dst_parent_inode;
    char dst_filename[256];
    resolve_destination(src, dst, &dst_parent_inode, dst_filename);
    
    if (dst_parent_inode == 0) {
        puts("cp: destination directory not found\n", ERROR_COLOR);
        return -1;
    }

    if (!is_directory_inode(src_inode)) {
        int ret = copy_file(src_parent_inode, src_filename, dst_parent_inode, dst_filename);
        if (ret == 1) {
            puts("cp: destination already exists\n", ERROR_COLOR);
        } else if (ret == -1) {
            puts("cp: error reading source (file too large?)\n", ERROR_COLOR);
        } else if (ret != 0) {
            puts("cp: error writing (disk or directory full?)\n", ERROR_COLOR);
        }
        return ret == 0 ? 0 : -1;
    }

    // Copying a directory into itself would recurse forever
    if (inode_is_within(dst_parent_inode, src_inode)) {
        puts("cp: cannot copy a directory into itself\n", ERROR_COLOR);
        return -1;
    }
    if (copy_recursive(src_inode, dst_parent_inode, dst_filename) != 0) {
        puts("cp: failed to copy directory\n", ERROR_COLOR);
        return -1;
    }
    return 0;
}

int8_t syscall_rename(uint32_t src_parent, char *src_name, uint32_t dst_parent, char *dst_name) {
    struct EXT2RenameRequest req = {
        .src_parent = src_parent, .src_name = src_name, .src_name_len = strlen(src_name),
        .dst_parent = dst_parent, .dst_name = dst_name, .dst_name_len = strlen(dst_name)
    };
    int8_t ret = -1;
    syscall(SYSCALL_RENAME, (uint32_t) &req, (uint32_t) &ret, 0);
    return ret;
}

void cmd_mv(char* src, char* dst) {
    char src_name[256];
    uint32_t src_parent = resolve_parent(src, src_name);
    struct EXT2DriverRequest req = { .parent_inode = src_parent, .name = src_name, .name_len = strlen(src_name) };
    uint32_t src_inode = src_parent == 0 ? 0 : find_inode(&req);
    if (src_inode == 0) {
        puts("mv: source not found\n", ERROR_COLOR);
        return;
    }
    // The inode would stay valid, but the path shown in the prompt would not
    if (inode_is_within(current_inode, src_inode)) {
        puts("mv: cannot move the current directory or its parent\n", ERROR_COLOR);
        return;
    }

    uint32_t dst_parent;
    char dst_name[256];
    resolve_destination(src, dst, &dst_parent, dst_name); // "mv a dir" -> dir/a
    if (dst_parent == 0) {
        puts("mv: destination directory not found\n", ERROR_COLOR);
        return;
    }

    // Rename only moves the directory entry: O(1), no data is copied
    switch (syscall_rename(src_parent, src_name, dst_parent, dst_name)) {
        case 0:  break;
        case 2:  puts("mv: destination already exists\n", ERROR_COLOR); break;
        case 3:  puts("mv: cannot move a directory into itself\n", ERROR_COLOR); break;
        case -1: puts("mv: destination directory is full\n", ERROR_COLOR); break;
        default: puts("mv: failed to move\n", ERROR_COLOR); break;
    }
}

void find_recursive(uint32_t dir_inode, char* current_path, char* target_name) {
    uint8_t table[EXT2_DIR_MAX_SIZE];
    int size = read_dir_table(dir_inode, table);
    if (size < 0) return;

    int offset = 0;
    char name[256];
    struct EXT2DirectoryEntry *entry;
    while ((entry = next_dir_entry(table, size, &offset, name)) != NULL) {
        if (is_dot_or_dotdot(name)) continue;
        if (strcmp(name, target_name) == 0) {
            puts(current_path, PATH_COLOR);
            puts(name, PATH_COLOR);
            puts("\n", OUTPUT_COLOR);
        }
        if (entry->file_type == EXT2_FT_DIR && strlen(current_path) + strlen(name) + 2 < 256) {
            char new_path[256];
            strcpy(new_path, current_path);
            strcat(new_path, name);
            strcat(new_path, "/");
            find_recursive(entry->inode, new_path, target_name);
        }
    }
}

void cmd_find(char* filename) {
    puts("Searching for: ", OUTPUT_COLOR);
    puts(filename, OUTPUT_COLOR);
    puts("\n", OUTPUT_COLOR);
    find_recursive(current_inode, "./", filename);
}

void cmd_grep(char* pattern, char* path) {
    char name[256];
    uint32_t parent = resolve_parent(path, name);
    struct EXT2DriverRequest req = {
        .buf = fs_buffer, .name = name, .name_len = strlen(name),
        .parent_inode = parent, .buffer_size = BIG_BUFFER_SIZE - 1
    };

    int8_t ret = parent == 0 ? 3 : read_file(&req);
    if (ret != 0) {
        puts(ret == 2 ? "grep: file is too large\n" : "grep: file not found\n", ERROR_COLOR);
        return;
    }
    fs_buffer[req.buffer_size] = '\0'; // terminate at the real file size

    char* content = (char*)fs_buffer;
    char* line = strtok(content, "\n");
    while (line != NULL) {
        // Simple substring check
        char* ptr = line;
        char* pat = pattern;
        bool match = false;
        while(*ptr) {
            char* p1 = ptr; char* p2 = pat;
            while(*p1 && *p2 && (*p1 == *p2)) { 
                p1++; 
                p2++; 
            }
            if(!*p2) { 
                match = true; 
                break; 
            }
            ptr++;
        }
        
        if (match) {
            puts(line, OUTPUT_COLOR);
            puts("\n", OUTPUT_COLOR);
        }
        line = strtok(NULL, "\n");
    }
}

void cmd_clear() {
    syscall_clear();
    print_logo();
}

void print_padded_number(uint32_t value, int width, uint8_t color) {
    char buf[12];
    int i = 11;
    buf[i] = '\0';
    do { buf[--i] = '0' + value % 10; value /= 10; } while (value > 0);
    puts(&buf[i], color);
    for (int pad = 11 - i; pad < width; pad++) puts(" ", color);
}

void cmd_ps() {
    struct ProcessInfo procs[16];
    memset(procs, 0, sizeof(procs));
    syscall_ps(procs, 16);

    puts("PID  | PPID | State    | Name\n", HEADER_COLOR);
    puts("-----|------|----------|----------------\n", 0x08);

    for (int i = 0; i < 16 && procs[i].pid != 0; i++) {
        print_padded_number(procs[i].pid, 4, OUTPUT_COLOR);
        puts(" | ", OUTPUT_COLOR);
        if (procs[i].parent_pid == 0) {
            puts("-   ", OUTPUT_COLOR);
        } else {
            print_padded_number(procs[i].parent_pid, 4, OUTPUT_COLOR);
        }
        puts(" | ", OUTPUT_COLOR);

        switch (procs[i].state) {
            case 0:  puts("READY    | ", OUTPUT_COLOR); break;
            case 1:  puts("RUNNING  | ", 0x0A); break;
            case 2:  puts("SLEEPING | ", 0x08); break; // BLOCKED: waiting for time / key / child
            case 4:  puts("ZOMBIE   | ", ERROR_COLOR); break;
            default: puts("UNKNOWN  | ", ERROR_COLOR); break;
        }

        puts(procs[i].name, OUTPUT_COLOR);
        puts("\n", OUTPUT_COLOR);
    }
}

// --- Implementasi Command export ---
// Usage: 
//   export list
//   export add /folder_baru
//   export rm /folder_lama
void cmd_export() {
    if (argc < 2) {
        puts("Usage:\n", OUTPUT_COLOR);
        puts("  export list       - Show current PATH\n", OUTPUT_COLOR);
        puts("  export add <path> - Add directory to PATH\n", OUTPUT_COLOR);
        puts("  export rm <path>  - Remove directory from PATH\n", OUTPUT_COLOR);
        return;
    }

    if (strcmp(argv[1], "list") == 0) {
        puts("Current PATH:\n", DIR_COLOR);
        for (int i = 0; i < path_count; i++) {
            puts("  ", PATH_COLOR);
            puts(path_dirs[i], PATH_COLOR);
            puts("\n", PATH_COLOR);
        }
    } 
    else if (strcmp(argv[1], "add") == 0) {
        if (argc < 3) {
            puts("Usage: export add <path>\n", ERROR_COLOR);
            return;
        }
        if (path_count >= MAX_PATH_DIRS) {
            puts("Error: PATH limit reached.\n", ERROR_COLOR);
            return;
        }
        
        // Cek duplikasi
        for (int i = 0; i < path_count; i++) {
            if (strcmp(path_dirs[i], argv[2]) == 0) {
                puts("Path already exists.\n", ERROR_COLOR);
                return;
            }
        }

        // Tambahkan path
        memset(path_dirs[path_count], 0, 64);
        strcpy(path_dirs[path_count], argv[2]);
        path_count++;
        
        save_persistent_path();
        puts("Path added and saved.\n", DIR_COLOR);
    }
    else if (strcmp(argv[1], "rm") == 0) {
        if (argc < 3) {
            puts("Usage: export rm <path>\n", ERROR_COLOR);
            return;
        }

        int found_idx = -1;
        for (int i = 0; i < path_count; i++) {
            if (strcmp(path_dirs[i], argv[2]) == 0) {
                found_idx = i;
                break;
            }
        }

        if (found_idx != -1) {
            // Geser array untuk menutup lubang
            for (int i = found_idx; i < path_count - 1; i++) {
                strcpy(path_dirs[i], path_dirs[i+1]);
            }
            memset(path_dirs[path_count-1], 0, 64);
            path_count--;
            
            save_persistent_path(); // SIMPAN KE DISK
            puts("Path removed and saved.\n", DIR_COLOR);
        } else {
            puts("Path not found.\n", ERROR_COLOR);
        }
    } else {
        puts("Unknown export command.\n", ERROR_COLOR);
    }
}

void cmd_music() {
    puts("Playing Imperial March...\n", 0x0E);

    // Format: {Frekuensi, Durasi}
    // Durasi di-scale dikit (x0.625) biar pas sama tempo OS
    uint32_t song[][2] = {
        // --- Intro ---
        {NOTE_A4, 500}, {0, 5},
        {NOTE_A4, 500}, {0, 5},
        {NOTE_A4, 500}, {0, 10},
        
        {NOTE_F4, 190}, 
        {NOTE_C5, 170}, 
        {NOTE_A4, 500}, 
        
        {NOTE_F4, 190},
        {NOTE_C5, 170},
        {NOTE_A4, 800}, {0, 10},

        // --- High Part ---
        {NOTE_E5, 440},
        {NOTE_E5, 440},
        {NOTE_E5, 440}, {0, 10},
        
        {NOTE_F5, 220}, 
        {NOTE_D5, 190}, 
        {NOTE_A4, 440}, 
        
        {NOTE_F4, 190}, 
        {NOTE_C5, 190}, 
        {NOTE_A4, 800}, {0, 10},

        // --- Bridge ---
        {NOTE_A5, 190}, {0, 5}, 
        {NOTE_D5, 500}, {0, 5}, 
        {NOTE_A5, 190},         
        
        {NOTE_AS5, 500}, {0, 5}, 
        {NOTE_A5, 500}, {0, 5},  
        
        {NOTE_F5, 190},          
        {NOTE_C6, 170},          
        
        {NOTE_A5, 500},          
        {NOTE_F5, 190},          
        {NOTE_C6, 170},          
        {NOTE_A5, 800}, {0, 10}, 

        {0, 0}
    };

    puts("(press q or Ctrl+C to stop)\n", 0x08);
    for (int repeat = 0; repeat < 2; repeat++) {

        if (repeat > 0) {
            syscall_sleep(500);
        }

        int i = 0;
        while (song[i][1] != 0) { // Loop sampai durasi 0 (akhir array)
            // Durasi dalam milidetik; frekuensi 0 = istirahat (diam).
            // Kernel memakai timer, jadi tempo sama di CPU cepat maupun lambat.
            syscall_tone(song[i][0], song[i][1]);
            syscall_sleep(20); // jeda kecil antar nada agar nada berulang terdengar terpisah

            if (user_wants_quit()) {
                puts("Music stopped.\n", 0x07);
                return;
            }
            i++;
        }
    }

    puts("Music finished.\n", 0x07);
}

uint32_t syscall_get_ticks() {
    uint32_t ticks = 0;
    syscall(SYSCALL_UPTIME_MS, (uint32_t)&ticks, 0, 0);
    return ticks;
}

/**
 * Sleep until the next frame deadline. Time spent reading / drawing the frame is
 * subtracted, so the frame rate is steady and independent of the CPU speed
 * (the old nop-loop delay had to be re-tuned for every machine).
 */
void wait_next_frame(uint32_t *deadline, uint32_t period_ms) {
    *deadline += period_ms;
    uint32_t now = syscall_get_ticks();
    if ((int32_t) (*deadline - now) > 0) {
        syscall_sleep(*deadline - now);
    } else {
        *deadline = now; // running late: do not try to catch up with a burst of frames
    }
}

// Non-blocking check for 'q' / Ctrl+C (consumes one pending key)
bool user_wants_quit() {
    char c = getchar();
    return c == 'q' || c == 'Q' || c == KEY_CTRL_C;
}

void syscall_framebuffer_write(uint8_t* buffer) {
    syscall(SYSCALL_FRAMEBUFFER_WRITE, (uint32_t)buffer, 0, 0);
}

void cmd_badapple() {
    char filename[8];
    int part_index = 0;
    bool is_running = true;

    cmd_clear();

    static uint8_t vga_buffer[VGA_WIDTH * VGA_HEIGHT * 2];
    
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        vga_buffer[i * 2] = ' ';
        vga_buffer[i * 2 + 1] = 0x00; // Hitam penuh
    }

    int fb_idx = 0;
    int line_count = 0;
    int col_counter = 0;
    uint32_t deadline = syscall_get_ticks();

    while (is_running) {
        filename[0] = 'b';
        filename[1] = 'a';
        filename[2] = '0' + (part_index / 100);
        filename[3] = '0' + ((part_index / 10) % 10);
        filename[4] = '0' + (part_index % 10);
        filename[5] = '\0';

        struct EXT2DriverRequest req = {
            .buf = fs_buffer,
            .name = filename,
            .name_len = 5,
            .parent_inode = 1,
            .buffer_size = BIG_BUFFER_SIZE
        };

        int8_t ret = read_file(&req);

        if (ret != 0) {
            if (part_index == 0) {
                puts("\nBad Apple data (ba000...) not found in /\n", ERROR_COLOR);
            }
            break; // no more parts: video finished
        }

        char* content = (char*)fs_buffer;
        int len = req.buffer_size; // real file size reported by the kernel

        if (len == 0) {
            puts("\n[DEBUG] Warning: File found but EMPTY: ", 0x0C);
            puts(filename, 0x0C);
            puts(". Check your inserter.\n", 0x0C);
            part_index++;
            continue; 
        }

        for (int i = 0; i < len && is_running; i++) {
            char c = content[i];

            if (c == '\r') continue;

            if (c == '\n') {
                while (col_counter < VGA_WIDTH) {
                    if (fb_idx < VGA_WIDTH * VGA_HEIGHT) {
                        vga_buffer[fb_idx * 2] = ' ';      
                        vga_buffer[fb_idx * 2 + 1] = 0x00; 
                        fb_idx++;
                    }
                    col_counter++;
                }
                
                col_counter = 0;
                line_count++;
            
            } else {
                if (col_counter < VGA_WIDTH) {
                    if (fb_idx < VGA_WIDTH * VGA_HEIGHT) {
                        vga_buffer[fb_idx * 2] = c;
                        
                        if (c != ' ') 
                            vga_buffer[fb_idx * 2 + 1] = 0x0F; 
                        else 
                            vga_buffer[fb_idx * 2 + 1] = 0x00; 
                        
                        fb_idx++;
                    }
                }
                col_counter++;
            }

            if (line_count >= VGA_HEIGHT) {
                syscall_framebuffer_write(vga_buffer);

                wait_next_frame(&deadline, BADAPPLE_FRAME_MS);
                if (user_wants_quit()) is_running = false;

                line_count = 0;
                fb_idx = 0;
                col_counter = 0;
            }
        }
        
        if (is_running && (line_count > 0 || col_counter > 0)) {
            while (fb_idx < VGA_WIDTH * VGA_HEIGHT) {
                vga_buffer[fb_idx * 2] = ' ';
                vga_buffer[fb_idx * 2 + 1] = 0x00;
                fb_idx++;
            }
            syscall_framebuffer_write(vga_buffer);
            wait_next_frame(&deadline, BADAPPLE_FRAME_MS);

            line_count = 0;
            fb_idx = 0;
            col_counter = 0;
        }

        part_index++;
    }

    // Frames were drawn straight into video memory: redraw a clean shell screen
    if (part_index > 0) cmd_clear();
    puts("Bad Apple ended.\n", HEADER_COLOR);
}

void cmd_shutdown() {
    puts("System Shutdown...\n", 0x0C);
    syscall(SYSCALL_SHUTDOWN, 0, 0, 0);
}


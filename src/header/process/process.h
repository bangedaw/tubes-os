#ifndef _PROCESS_H
#define _PROCESS_H

#include <stdint.h>
#include <stdbool.h>
#include "header/cpu/interrupt.h"
#include "header/memory/paging.h"
#include "header/filesystem/ext2.h"

#define PROCESS_NAME_LENGTH_MAX 32
#define PROCESS_PAGE_FRAME_COUNT_MAX 8
#define PROCESS_COUNT_MAX 16

// Ukuran Kernel Stack untuk setiap proses (8KB)
#define KERNEL_PROCESS_STACK_SIZE 8192

#define CPU_EFLAGS_BASE_FLAG               0x2
#define CPU_EFLAGS_FLAG_INTERRUPT_ENABLE   0x200

struct ProcessCreateRequest {
    const char* executable_path; // Path file executable
    uint32_t argc;               // Jumlah argumen
    char** argv;                 // Array string argumen
} __attribute__((packed));

typedef enum PROCESS_STATE {
    PROCESS_STATE_READY,      // runnable, waiting for the CPU
    PROCESS_STATE_RUNNING,    // currently on the CPU
    PROCESS_STATE_BLOCKED,    // sleeping until block_reason is satisfied (never scheduled)
    PROCESS_STATE_TERMINATED, // slot is free
    PROCESS_STATE_ZOMBIE      // exited, memory freed, waiting for its parent to collect the exit code
} PROCESS_STATE;

// Why a BLOCKED process sleeps, and therefore what wakes it up
typedef enum PROCESS_BLOCK_REASON {
    PROCESS_BLOCK_NONE,
    PROCESS_BLOCK_SLEEP,      // until timer ticks reach block_wake_tick
    PROCESS_BLOCK_WAIT_CHILD, // until child block_wait_pid (0 = any child) exits
    PROCESS_BLOCK_KEYBOARD    // until a key is available
} PROCESS_BLOCK_REASON;

// Exit codes used when the kernel terminates a process (shell convention 128 + signal)
#define PROCESS_EXIT_INTERRUPTED 130 // Ctrl+C (SIGINT)
#define PROCESS_EXIT_KILLED      137 // kill (SIGKILL)
#define PROCESS_EXIT_CRASHED     139 // CPU exception / bad syscall pointer (SIGSEGV)

struct Context {
    // General Purpose Registers
    uint32_t edi;
    uint32_t esi;
    uint32_t ebp;
    uint32_t esp; // Kernel Stack Pointer
    uint32_t ebx;
    uint32_t edx;
    uint32_t ecx;
    uint32_t eax;

    // EIP, CS, EFLAGS
    uint32_t eip; // Instruction Pointer
    uint32_t cs;  // Code Segment
    uint32_t eflags;

    uint32_t esp0; 
    uint32_t ss0;

    // Memory: PHYSICAL address of the page directory (loaded into CR3 by context switch)
    struct PageDirectory *page_directory_phys_addr;
} __attribute__((packed));

struct ProcessControlBlock {
    struct {
        uint32_t pid;
        char     name[PROCESS_NAME_LENGTH_MAX];
        PROCESS_STATE state;
        uint32_t parent_pid;  // 0 = no parent (started by the kernel, or orphaned)
        int32_t  exit_code;   // valid once ZOMBIE

        PROCESS_BLOCK_REASON block_reason;
        uint32_t block_wake_tick;  // PROCESS_BLOCK_SLEEP
        uint32_t block_wait_pid;   // PROCESS_BLOCK_WAIT_CHILD
    } metadata;

    struct Context context;

    struct {
        void     *virtual_addr_used[PROCESS_PAGE_FRAME_COUNT_MAX];
        uint32_t page_frame_used_count;
    } memory;
};

extern struct ProcessControlBlock _process_list[PROCESS_COUNT_MAX];

extern uint8_t process_kernel_stacks[PROCESS_COUNT_MAX][KERNEL_PROCESS_STACK_SIZE];

// User program image is loaded at virtual address 0, limited to 1 MiB (see user-linker.ld)
#define PROCESS_USER_PROGRAM_BASE      0x00000000u
#define PROCESS_USER_PROGRAM_MAX_SIZE  0x00100000u
// Extra pages (process_allocate_page) follow the program page
#define PROCESS_USER_HEAP_BASE         0x00400000u
// User stack occupies the last 4 MiB page below the kernel
#define PROCESS_USER_STACK_PAGE        0xBFC00000u
#define PROCESS_USER_STACK_TOP         0xC0000000u

/**
 * Create a user process from an executable file.
 * executable_path may be a plain name ("shell") or a path from root ("/bin/hello").
 * @return pid of the new process, or -1 on failure (no slot / file not found / out of memory)
 */
int32_t process_create_user_process(struct ProcessCreateRequest request);

/**
 * @return PCB of the process currently executing on the CPU, NULL if none
 */
struct ProcessControlBlock* process_get_current_running_pcb(void);

/**
 * Terminate a process: free its memory and keep the PCB as a ZOMBIE so the parent
 * can collect exit_code with wait. A process without a living parent is released
 * immediately. Zombie children of the exiting process are released, running
 * children become orphans. A parent blocked in wait() for it is woken up.
 * The caller must switch away if pid is the running process.
 * @return true if the process existed and was alive
 */
bool process_exit(uint32_t pid, int32_t exit_code);

/**
 * Foreground process: the one Ctrl+C terminates (0 = none, Ctrl+C is delivered
 * as a normal key, e.g. to cancel the shell's input line).
 */
void process_set_foreground(uint32_t pid);
uint32_t process_get_foreground(void);

/**
 * Release a zombie's slot after its exit code was collected.
 */
void process_reap(struct ProcessControlBlock *pcb);

/**
 * Give a process (whose address space must be active) one more 4 MiB page, filled
 * with zeros. Freed automatically when the process exits.
 * @return user virtual address, NULL if the process limit or physical memory is reached
 */
void* process_allocate_page(struct ProcessControlBlock *pcb);

/**
 * @return true if pcb is a live process (READY, RUNNING or BLOCKED)
 */
bool process_is_alive(struct ProcessControlBlock *pcb);

/**
 * Mengambil process control block berdasarkan PID.
 * @return Pointer to PCB, NULL if not found
 */
struct ProcessControlBlock* process_get(uint32_t pid);

#endif
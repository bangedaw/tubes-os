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
    PROCESS_STATE_READY,
    PROCESS_STATE_RUNNING,
    PROCESS_STATE_BLOCKED,
    PROCESS_STATE_TERMINATED
} PROCESS_STATE;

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
 * Menghancurkan process berdasarkan PID.
 * @return true jika sukses, false jika process tidak ditemukan
 */
bool process_destroy(uint32_t pid);

/**
 * Mengambil process control block berdasarkan PID.
 * @return Pointer to PCB, NULL if not found
 */
struct ProcessControlBlock* process_get(uint32_t pid);

#endif
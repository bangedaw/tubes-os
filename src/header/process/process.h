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

    // Memory
    struct PageDirectory *page_directory_virtual_addr;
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

int32_t process_create_user_process(struct EXT2DriverRequest request);

void process_destroy(struct ProcessControlBlock *pcb);


#endif
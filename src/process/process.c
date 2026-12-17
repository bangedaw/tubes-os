#include "header/process/process.h"
#include "header/cpu/gdt.h"
#include "header/stdlib/string.h"
#include "header/memory/paging.h"
#include "header/driver/disk.h"
#include "header/kernel-entrypoint.h"
#include "header/scheduler/scheduler.h"
#include "header/driver/serial.h"

#define PROCESS_ARG_COUNT_MAX  16
#define PROCESS_ARG_LENGTH_MAX 64
#define PROCESS_PATH_LENGTH_MAX 128

struct ProcessControlBlock _process_list[PROCESS_COUNT_MAX];
__attribute__((aligned(16))) uint8_t process_kernel_stacks[PROCESS_COUNT_MAX][KERNEL_PROCESS_STACK_SIZE];

extern struct PageDirectory _paging_kernel_page_directory;

/*
 * Scratch buffers used while creating a process. Process creation never yields
 * the CPU (syscalls run with interrupts disabled), so static buffers are safe and
 * keep the 8 KiB per-process kernel stack small.
 */
static char k_exec_path[PROCESS_PATH_LENGTH_MAX];
static char k_argv_buf[PROCESS_ARG_COUNT_MAX][PROCESS_ARG_LENGTH_MAX];

/**
 * Resolve an executable path relative to the root directory.
 * "shell" -> (parent 1, "shell"), "/bin/tools/hello" -> (inode of /bin/tools, "hello")
 * @return false if an intermediate directory does not exist or the name is empty
 */
static bool resolve_executable_path(const char *path, uint32_t *parent_inode,
                                    const char **name, uint8_t *name_len) {
    uint32_t parent = 1; // root
    const char *p = path;

    while (true) {
        while (*p == '/') p++;
        const char *segment = p;
        while (*p != '\0' && *p != '/') p++;
        uint32_t len = p - segment;

        const char *rest = p;
        while (*rest == '/') rest++;

        if (*rest == '\0') {
            // Last component: this is the file name
            if (len == 0 || len > 255) return false;
            *parent_inode = parent;
            *name = segment;
            *name_len = (uint8_t) len;
            return true;
        }

        uint32_t next = find_entry_in_dir(parent, segment, (uint8_t) len);
        if (next == 0) return false;
        parent = next;
    }
}

int32_t process_create_user_process(struct ProcessCreateRequest request) {
    int32_t slot = -1;
    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.state == PROCESS_STATE_TERMINATED ||
            _process_list[i].metadata.pid == 0) {
            slot = i;
            break;
        }
    }
    if (slot == -1) return -1;
    if (request.executable_path == NULL) return -1;

    // 1. Copy path & arguments into kernel buffers while the caller's address space is active
    memset(k_exec_path, 0, sizeof(k_exec_path));
    uint32_t path_len = strlen(request.executable_path);
    if (path_len >= PROCESS_PATH_LENGTH_MAX) return -1;
    memcpy(k_exec_path, request.executable_path, path_len);

    uint32_t k_argc = request.argc;
    if (k_argc > PROCESS_ARG_COUNT_MAX) k_argc = PROCESS_ARG_COUNT_MAX;
    for (uint32_t i = 0; i < k_argc; i++) {
        memset(k_argv_buf[i], 0, PROCESS_ARG_LENGTH_MAX);
        if (request.argv != NULL && request.argv[i] != NULL) {
            uint32_t len = strlen(request.argv[i]);
            if (len >= PROCESS_ARG_LENGTH_MAX) len = PROCESS_ARG_LENGTH_MAX - 1;
            memcpy(k_argv_buf[i], request.argv[i], len);
        }
    }

    // 2. Make sure the executable exists BEFORE allocating any memory
    uint32_t parent_inode;
    const char *exec_name;
    uint8_t exec_name_len;
    if (!resolve_executable_path(k_exec_path, &parent_inode, &exec_name, &exec_name_len) ||
        find_entry_in_dir(parent_inode, exec_name, exec_name_len) == 0) {
        klog("exec '%s': not found", k_exec_path);
        return -1;
    }

    // 3. New address space: page directory from the pool + code & stack frames
    struct PageDirectory *caller_pd_phys = paging_get_current_page_directory_addr();
    struct PageDirectory *new_pd = paging_create_new_page_directory();
    if (new_pd == NULL) return -1;
    struct PageDirectory *new_pd_phys = PAGING_KERNEL_VIRT_TO_PHYS(new_pd);

    void *code_addr  = (void*) PROCESS_USER_PROGRAM_BASE;
    void *stack_addr = (void*) PROCESS_USER_STACK_PAGE;
    if (!paging_allocate_user_page_frame(new_pd, code_addr)) {
        goto fail_free_page_directory;
    }
    if (!paging_allocate_user_page_frame(new_pd, stack_addr)) {
        goto fail_free_code_frame;
    }

    // 4. Load the executable into the new address space
    paging_use_page_directory(new_pd_phys);

    // Page frames are recycled: clear the program area so .bss starts zeroed and
    // nothing from the previous owner of this frame leaks into the new process.
    memset(code_addr, 0, PROCESS_USER_PROGRAM_MAX_SIZE);

    struct EXT2DriverRequest read_req = {
        .buf          = code_addr,
        .name         = (char*) exec_name,
        .name_len     = exec_name_len,
        .parent_inode = parent_inode,
        .buffer_size  = PROCESS_USER_PROGRAM_MAX_SIZE
    };
    if (read(read_req) != 0) {
        klog("exec '%s': not a regular file or larger than 1 MiB", k_exec_path);
        paging_use_page_directory(caller_pd_phys);
        goto fail_free_stack_frame;
    }

    // 5. Inject argc / argv onto the user stack
    uint32_t esp = PROCESS_USER_STACK_TOP;
    uint32_t argv_ptrs[PROCESS_ARG_COUNT_MAX];

    for (int i = (int) k_argc - 1; i >= 0; i--) {
        uint32_t len = strlen(k_argv_buf[i]) + 1;
        esp -= len;
        memcpy((void*)esp, k_argv_buf[i], len);
        argv_ptrs[i] = esp;
    }

    esp -= (esp % 4); // Alignment
    esp -= 4; *(uint32_t*)esp = 0; // argv[argc] = NULL

    for (int i = (int) k_argc - 1; i >= 0; i--) {
        esp -= 4; *(uint32_t*)esp = argv_ptrs[i];
    }
    uint32_t argv_base = esp;

    esp -= 4; *(uint32_t*)esp = argv_base; // argv
    esp -= 4; *(uint32_t*)esp = k_argc;    // argc
    esp -= 4; *(uint32_t*)esp = 0;         // Fake return address

    paging_use_page_directory(caller_pd_phys);

    // 6. Setup PCB
    struct ProcessControlBlock *pcb = &_process_list[slot];
    memset(pcb, 0, sizeof(struct ProcessControlBlock));
    pcb->metadata.pid = slot + 1;
    uint32_t name_copy_len = exec_name_len < PROCESS_NAME_LENGTH_MAX - 1 ? exec_name_len : PROCESS_NAME_LENGTH_MAX - 1;
    memcpy(pcb->metadata.name, exec_name, name_copy_len);
    pcb->metadata.state = PROCESS_STATE_READY;

    pcb->memory.page_frame_used_count = 2;
    pcb->memory.virtual_addr_used[0] = code_addr;
    pcb->memory.virtual_addr_used[1] = stack_addr;

    pcb->context.cs = GDT_KERNEL_CODE_SEGMENT_SELECTOR;
    pcb->context.ss0 = GDT_KERNEL_DATA_SEGMENT_SELECTOR;
    pcb->context.page_directory_phys_addr = new_pd_phys;
    // Interrupts stay OFF in the kernel part of the first switch: kernel_execute_user_program
    // turns them on for ring 3 through the iret frame (IF set in the pushed EFLAGS)
    pcb->context.eflags = CPU_EFLAGS_BASE_FLAG;
    // First context switch "returns" into kernel_execute_user_program, which irets to ring 3
    pcb->context.eip = (uint32_t) kernel_execute_user_program;

    uint32_t *kstack = (uint32_t*) (process_kernel_stacks[slot] + KERNEL_PROCESS_STACK_SIZE);
    kstack--; *kstack = esp;                       // [ESP+8] User Stack Pointer
    kstack--; *kstack = PROCESS_USER_PROGRAM_BASE; // [ESP+4] User Entry Point
    kstack--; *kstack = 0;                         // [ESP+0] Dummy Return Address
    pcb->context.esp = (uint32_t) kstack;

    klog("process created: pid %u '%s' (argc %u)", pcb->metadata.pid, pcb->metadata.name, k_argc);
    return pcb->metadata.pid;

fail_free_stack_frame:
    paging_free_user_page_frame(new_pd, stack_addr);
fail_free_code_frame:
    paging_free_user_page_frame(new_pd, code_addr);
fail_free_page_directory:
    paging_free_page_directory(new_pd);
    klog("exec '%s': failed", k_exec_path);
    return -1;
}

bool process_destroy(uint32_t pid) {
    if (pid == 0 || pid > PROCESS_COUNT_MAX) return false;
    struct ProcessControlBlock *pcb = &_process_list[pid-1];
    if (pcb->metadata.pid == 0 || pcb->metadata.state == PROCESS_STATE_TERMINATED) return false;

    struct PageDirectory *pd_phys = pcb->context.page_directory_phys_addr;
    struct PageDirectory *pd_virt = PAGING_KERNEL_PHYS_TO_VIRT(pd_phys);

    // Never keep running on an address space that is being torn down
    if (paging_get_current_page_directory_addr() == pd_phys) {
        paging_use_page_directory(PAGING_KERNEL_VIRT_TO_PHYS(&_paging_kernel_page_directory));
    }

    for (uint32_t i = 0; i < pcb->memory.page_frame_used_count; i++) {
        paging_free_user_page_frame(pd_virt, pcb->memory.virtual_addr_used[i]);
    }
    paging_free_page_directory(pd_virt);

    pcb->metadata.state = PROCESS_STATE_TERMINATED;
    pcb->memory.page_frame_used_count = 0;
    klog("process terminated: pid %u '%s'", pid, pcb->metadata.name);
    return true;
}

struct ProcessControlBlock* process_get(uint32_t pid) {
    if (pid == 0 || pid > PROCESS_COUNT_MAX) return NULL;
    if (_process_list[pid-1].metadata.pid == 0) return NULL;
    return &_process_list[pid-1];
}

struct ProcessControlBlock* process_get_current_running_pcb(void) {
    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.pid != 0 &&
            _process_list[i].metadata.state == PROCESS_STATE_RUNNING) {
            return &_process_list[i];
        }
    }
    return NULL;
}

#include "header/process/process.h"
#include "header/cpu/gdt.h"
#include "header/stdlib/string.h"
#include "header/memory/paging.h"
#include "header/driver/disk.h"
#include "header/kernel-entrypoint.h" 

struct ProcessControlBlock _process_list[PROCESS_COUNT_MAX];

// Stack Kernel untuk setiap proses
uint8_t process_kernel_stacks[PROCESS_COUNT_MAX][KERNEL_PROCESS_STACK_SIZE];

extern struct PageDirectory _paging_kernel_page_directory;

int32_t process_create_user_process(struct EXT2DriverRequest request) {
    int32_t free_slot_index = -1;
    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.state == PROCESS_STATE_TERMINATED || 
            _process_list[i].metadata.pid == 0) {
            free_slot_index = i;
            break;
        }
    }
    if (free_slot_index == -1) return -1;

    // 1. Buat Page Directory Baru
    struct PageDirectory *new_pd_phys = paging_create_new_page_directory();
    if (new_pd_phys == NULL) return -1;

    // 2. Mapping Sementara untuk mengisi memori
    struct PageDirectoryEntry temp_flags = {
        .present_bit = 1, .write_bit = 1, .use_pagesize_4_mb = 1,
        .lower_address = ((uint32_t)new_pd_phys >> 22)
    };
    struct PageDirectoryEntry old_entry = _paging_kernel_page_directory.table[0];
    
    _paging_kernel_page_directory.table[0] = temp_flags;
    flush_single_tlb((void*)0);

    struct PageDirectory *new_pd_virt = (struct PageDirectory*) 0;

    // 3. Alokasi User Code (0x0)
    if (!paging_allocate_user_page_frame(new_pd_virt, (void*)0)) {
        _paging_kernel_page_directory.table[0] = old_entry;
        flush_single_tlb((void*)0);
        paging_free_page_directory(new_pd_phys);
        return -1;
    }
    paging_set_page_flags(new_pd_virt, (void*)0, false, true); // Write access

    // 4. Alokasi User Stack (0xBFC00000)
    void* stack_frame_addr = (void*)(0xBFC00000);
    paging_allocate_user_page_frame(new_pd_virt, stack_frame_addr);
    paging_set_page_flags(new_pd_virt, stack_frame_addr, true, true);

    // 5. Load Executable
    _paging_kernel_page_directory.table[0] = old_entry;
    flush_single_tlb((void*)0);

    struct PageDirectory *prev_pd = paging_get_current_page_directory_addr();
    paging_use_page_directory(new_pd_phys);

    request.buf = (void*)0; 
    int8_t ret = read(request);
    
    paging_use_page_directory(prev_pd);

    if (ret != 0) {
        paging_free_page_directory(new_pd_phys);
        return -1;
    }

    // 6. Finalisasi Flag (User Access)
    _paging_kernel_page_directory.table[0] = temp_flags;
    flush_single_tlb((void*)0);
    paging_set_page_flags(new_pd_virt, (void*)0, true, true); 
    _paging_kernel_page_directory.table[0] = old_entry;
    flush_single_tlb((void*)0);

    // 7. Setup PCB Metadata
    struct ProcessControlBlock *pcb = &_process_list[free_slot_index];
    pcb->metadata.pid = free_slot_index + 1; // PID mulai dari 1
    memcpy(pcb->metadata.name, request.name, request.name_len);
    pcb->metadata.name[request.name_len] = '\0';
    pcb->metadata.state = PROCESS_STATE_READY;

    pcb->memory.page_frame_used_count = 2;
    pcb->memory.virtual_addr_used[0] = (void*)0;
    pcb->memory.virtual_addr_used[1] = stack_frame_addr;

    // --- SETUP CONTEXT (TRAMPOLINE) ---
    memset(&pcb->context, 0, sizeof(struct Context));

    // A. Setup Segment Regiters (Kernel Mode)
    pcb->context.cs = GDT_KERNEL_CODE_SEGMENT_SELECTOR; 
    pcb->context.ss0 = GDT_KERNEL_DATA_SEGMENT_SELECTOR; // SS0 penting untuk Interrupt

    // B. Setup Page Directory
    pcb->context.page_directory_virtual_addr = new_pd_phys;

    // C. Setup EFLAGS
    pcb->context.eflags = CPU_EFLAGS_BASE_FLAG | CPU_EFLAGS_FLAG_INTERRUPT_ENABLE;

    // D. Setup Entry Point (Trampoline ke kernel_execute_user_program)
    pcb->context.eip = (uint32_t) kernel_execute_user_program;

    // E. Setup Kernel Stack
    // Stack top ada di ujung array
    uint32_t *stack_top = (uint32_t*) (process_kernel_stacks[free_slot_index] + KERNEL_PROCESS_STACK_SIZE);
    
    // Push Argument untuk kernel_execute_user_program(virtual_addr)
    stack_top--;
    *stack_top = 0; // Argument: virtual_addr = 0

    // Push Dummy Return Address (karena kita 'jump' seolah-olah dipanggil 'call')
    stack_top--;
    *stack_top = 0;

    // Simpan posisi Stack Pointer ke context
    pcb->context.esp = (uint32_t) stack_top;

    return pcb->metadata.pid;
}

void process_destroy(struct ProcessControlBlock *pcb) {
    if (pcb->metadata.pid == 0 || pcb->metadata.state == PROCESS_STATE_TERMINATED)
        return;

    struct PageDirectory *pd = (struct PageDirectory*) pcb->context.page_directory_virtual_addr;
    paging_free_page_directory(pd);

    pcb->metadata.pid = 0;
    pcb->metadata.state = PROCESS_STATE_TERMINATED;
    pcb->memory.page_frame_used_count = 0;
    pcb->metadata.name[0] = '\0';
}


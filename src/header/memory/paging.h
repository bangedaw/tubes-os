#ifndef _PAGING_H
#define _PAGING_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// Note: MB often referring to MiB in context of memory management
#define SYSTEM_MEMORY_MB     128

#define PAGE_ENTRY_COUNT     1024
// Page Frame (PF) Size: (1 << 22) B = 4*1024*1024 B = 4 MiB
#define PAGE_FRAME_SIZE      (1 << (2 + 10 + 10))
// Maximum usable page frame. Default count: 128 / 4 = 32 page frame
#define PAGE_FRAME_MAX_COUNT ((SYSTEM_MEMORY_MB << 20) / PAGE_FRAME_SIZE)

#define PAGING_DIRECTORY_TABLE_MAX_COUNT 32

// Kernel is mapped at higher half: virtual = physical + KERNEL_VIRTUAL_BASE
#define KERNEL_VIRTUAL_BASE 0xC0000000u
#define PAGING_KERNEL_VIRT_TO_PHYS(addr) ((void*) ((uint32_t) (addr) - KERNEL_VIRTUAL_BASE))
#define PAGING_KERNEL_PHYS_TO_VIRT(addr) ((void*) ((uint32_t) (addr) + KERNEL_VIRTUAL_BASE))

// Operating system page directory, using page size PAGE_FRAME_SIZE (4 MiB)
extern struct PageDirectory _paging_kernel_page_directory;


/**
 * Page Directory Entry Flag
 * Menggunakan union untuk menjamin layout 32-bit yang tepat.
 */
typedef union {
    struct {
        uint32_t present_bit        : 1;
        uint32_t write_bit          : 1;
        uint32_t user_bit           : 1;
        uint32_t write_through      : 1;
        uint32_t cache_disable      : 1;
        uint32_t accessed           : 1;
        uint32_t dirty_bit          : 1;
        uint32_t use_pagesize_4_mb  : 1;
        uint32_t global_page        : 1;
        uint32_t avail              : 3;
        uint32_t pat                : 1;
        uint32_t reserved_high      : 9;
        uint32_t lower_address      : 10;
    } __attribute__((packed));
    uint32_t raw;
} PageDirectoryEntry;

/**
 * Page Directory, contain array of PageDirectoryEntry.
 * Warning: Address must be aligned in 4 KB
 */
struct PageDirectory {
    PageDirectoryEntry table[PAGE_ENTRY_COUNT];
} __attribute__((packed, aligned(0x1000)));

/**
 * Containing page manager states.
 */
struct PageManagerState {
    bool     page_frame_map[PAGE_FRAME_MAX_COUNT];
    uint32_t free_page_frame_count;
} __attribute__((packed));

void update_page_directory_entry(
    struct PageDirectory *page_dir,
    void *physical_addr, 
    void *virtual_addr, 
    PageDirectoryEntry flag_struct
);

/**
 * Invalidate page that contain virtual address in parameter
 */
void flush_single_tlb(void *virtual_addr);


/* --- Memory Management --- */
/**
 * Check whether a certain amount of physical memory is available
 */
bool paging_allocate_check(uint32_t amount);

/**
 * Allocate single user page frame in page directory
 */
bool paging_allocate_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr);

/**
 * Deallocate single user page frame in page directory
 */
bool paging_free_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr);

/**
 * @brief Mengubah flag dari entri page directory yang ada
 * * @param page_dir     Page directory untuk dimodifikasi
 * @param virtual_addr Alamat virtual yang flag-nya akan diubah
 * @param user_bit     Nilai baru untuk user_bit
 * @param write_bit    Nilai baru untuk write_bit
 */
void paging_set_page_flags(
    struct PageDirectory *page_dir,
    void *virtual_addr,
    bool user_bit,
    bool write_bit
);

/**
 * Take a page directory from the kernel page directory pool. The higher half
 * (kernel) entries are already copied, user entries are empty.
 * @return kernel virtual address of the page directory, NULL if the pool is exhausted
 */
struct PageDirectory* paging_create_new_page_directory(void);

/**
 * Return a page directory (kernel virtual address) to the pool.
 * User page frames must be freed first with paging_free_user_page_frame().
 */
bool paging_free_page_directory(struct PageDirectory *page_dir);

/**
 * @return physical address currently loaded in CR3
 */
struct PageDirectory* paging_get_current_page_directory_addr(void);

/**
 * Load a page directory into CR3.
 * @param page_dir_physical_addr physical address of the page directory
 */
void paging_use_page_directory(struct PageDirectory *page_dir_physical_addr);

#endif
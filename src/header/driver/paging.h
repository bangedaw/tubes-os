#ifndef _PAGING_H
#define _PAGING_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* Note: MB often referring to MiB in context of memory management */
#define SYSTEM_MEMORY_MB     128

#define PAGE_ENTRY_COUNT     1024
/* Page Frame (PF) Size: (1 << 22) B = 4*1024*1024 B = 4 MiB */
#define PAGE_FRAME_SIZE      (1 << (2 + 10 + 10))
/* Maximum usable page frame. Default count: 128 / 4 = 32 page frame */
#define PAGE_FRAME_MAX_COUNT ((SYSTEM_MEMORY_MB << 20) / PAGE_FRAME_SIZE)

/* Operating system page directory, using page size PAGE_FRAME_SIZE (4 MiB)
   Declaration only; definition is in paging.c */
extern struct PageDirectory _paging_kernel_page_directory;


/**
 * Page Directory Entry Flag, only first 8 bit
 *
 * Layout (low byte) for a PDE that maps a 4 MiB page:
 * bit 0    P (Present)
 * bit 1    R/W (Read/Write)
 * bit 2    U/S (User/Supervisor)
 * bit 3    PWT (Page-level write-through)
 * bit 4    PCD (Page-level cache disable)
 * bit 5    A (Accessed)
 * bit 6    D (Dirty) - for 4MB PDE this is reserved in some CPUs, but keep as placeholder
 * bit 7    PS (Page Size) -> 1 for 4 MiB pages
 */
struct PageDirectoryEntryFlag {
    uint8_t present_bit        : 1;  /* P */
    uint8_t write_bit          : 1;  /* R/W */
    uint8_t user_bit           : 1;  /* U/S */
    uint8_t write_through      : 1;  /* PWT */
    uint8_t cache_disable      : 1;  /* PCD */
    uint8_t accessed           : 1;  /* A */
    uint8_t dirty              : 1;  /* D (or available/reserved) */
    uint8_t use_pagesize_4_mb  : 1;  /* PS (must be 1 for 4MiB mapping) */
} __attribute__((packed));


/**
 * Page Directory Entry, for page size 4 MB.
 * Check Intel Manual 3a - Ch 4 Paging - Figure 4-4 PDE: 4MB page
 *
 * For 4 MiB PDE layout (bits):
 *  31..22  Page base (physical addr bits 31:22)
 *  21..13  reserved / available
 *  12     G (global)
 *  11..8  available/reserved
 *  7     PS (we store in flag.use_pagesize_4_mb)
 *  6     D (dirty) - we included as flag.dirty
 *  5     A (accessed)
 *  4     PCD
 *  3     PWT
 *  2     U/S
 *  1     R/W
 *  0     P
 *
 * We'll represent the PDE using bitfields split across the struct for clarity.
 */
struct PageDirectoryEntry {
    struct PageDirectoryEntryFlag flag;    /* low 8 bits (bit0..7) */

    /* Following fields fill the rest of the 32-bit PDE.
       Use uint16_t so bitfields occupy predictable space. */
    uint16_t reserved_1     : 4;  /* bits 8..11 (available/reserved) */
    uint16_t global_page    : 1;  /* bit 12 (G) */
    uint16_t reserved_2     : 3;  /* bits 13..15 (available/reserved) */

    uint16_t lower_address  : 10; /* bits 22..31 of physical address shifted right by 22 (PDE field) */
    uint8_t higher_address;       /* bits 32..39 if physical > 4GB (rare), kept for completeness */
} __attribute__((packed));


/**
 * Page Directory, contain array of PageDirectoryEntry.
 *
 * Important: must be aligned to 4KB (0x1000). Unaligned PD can cause CPU faults.
 */
struct PageDirectory {
    struct PageDirectoryEntry table[PAGE_ENTRY_COUNT];
} __attribute__((packed, aligned(0x1000)));


/**
 * Containing page manager states.
 *
 * page_frame_map[i] == true means frame i is currently used.
 * free_page_frame_count holds number of available 4MiB frames.
 */
struct PageManagerState {
    bool     page_frame_map[PAGE_FRAME_MAX_COUNT];
    uint32_t free_page_frame_count;
    /* future: you can add locks, allocation policy fields here */
} __attribute__((packed));




/**
 * Edit page directory with respective parameter
 *
 * @param page_dir      Page directory to update
 * @param physical_addr Physical address to map
 * @param virtual_addr  Virtual address to map
 * @param flag          Page entry flags
 */
void update_page_directory_entry(
    struct PageDirectory *page_dir,
    void *physical_addr,
    void *virtual_addr,
    struct PageDirectoryEntryFlag flag
);

/**
 * Invalidate page that contain virtual address in parameter
 *
 * @param virtual_addr Virtual address to flush
 */
void flush_single_tlb(void *virtual_addr);




/* --- Memory Management --- */
/**
 * Check whether a certain amount of physical memory is available
 *
 * @param amount Requested amount of physical memory in bytes
 * @return       Return true when there's enough free memory available
 */
bool paging_allocate_check(uint32_t amount);

/**
 * Allocate single user page frame in page directory
 *
 * @param page_dir     Page directory to update
 * @param virtual_addr Virtual address to be allocated
 * @return             true on success, false on failure
 */
bool paging_allocate_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr);

/**
 * Deallocate single user page frame in page directory
 *
 * @param page_dir      Page directory to update
 * @param virtual_addr  Virtual address to be deallocated
 * @return              Will return true if success, false otherwise
 */
bool paging_free_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr);

#endif

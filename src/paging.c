#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/driver/paging.h"

/* Page directory (defined according to your header template) */
__attribute__((aligned(0x1000))) struct PageDirectory _paging_kernel_page_directory = {
    .table = {
        [0] = {
            .flag.present_bit       = 1,
            .flag.write_bit         = 1,
            .flag.use_pagesize_4_mb = 1,
            .lower_address          = 0,
        },
        [0x300] = {
            .flag.present_bit       = 1,
            .flag.write_bit         = 1,
            .flag.use_pagesize_4_mb = 1,
            .lower_address          = 0,
        },
    }
};

/* page manager state:
   mark frame 0 as used (kernel), others free; set free_page_frame_count accordingly */
static struct PageManagerState page_manager_state = {
    .page_frame_map = {
        [0]                            = true,
        [1 ... PAGE_FRAME_MAX_COUNT-1] = false
    },
    .free_page_frame_count = PAGE_FRAME_MAX_COUNT - 1,
};


/* helper: write PDE using PageDirectoryEntry fields provided by header */
void update_page_directory_entry(
    struct PageDirectory *page_dir,
    void *physical_addr,
    void *virtual_addr,
    struct PageDirectoryEntryFlag flag
) {
    uint32_t page_index = ((uint32_t) virtual_addr >> 22) & 0x3FF;

    /* store flags */
    page_dir->table[page_index].flag = flag;

    /* store lower 10 bits of physical address >>22 */
    page_dir->table[page_index].lower_address = ((uint32_t) physical_addr >> 22) & 0x3FF;

    /* store higher_address (bits 39:32) if header has it (kit expects it) */
#ifdef HAVE_PDE_HIGHER_ADDRESS
    /* if your PageDirectoryEntry has higher_address member, update it here.
       This macro won't be defined unless your header provides it.
       Keeping conditional to be safe. */
    page_dir->table[page_index].higher_address = (uint8_t)((uint32_t)physical_addr >> 32);
#endif

    flush_single_tlb(virtual_addr);
}

/* invalidate single page in TLB */
void flush_single_tlb(void *virtual_addr) {
    asm volatile("invlpg (%0)" : /* no output */ : "b"(virtual_addr) : "memory");
}


/* --- Memory Management --- */

/* Convert bytes -> number of 4MiB frames required */
static inline uint32_t bytes_to_frames(uint32_t bytes) {
    if (bytes == 0) return 0;
    uint32_t frames = bytes / PAGE_FRAME_SIZE;
    if (bytes % PAGE_FRAME_SIZE) frames++;
    return frames;
}

/* Check whether requested amount (in bytes) can be satisfied */
bool paging_allocate_check(uint32_t amount) {
    uint32_t need_frames = bytes_to_frames(amount);
    return page_manager_state.free_page_frame_count >= need_frames;
}


/* Allocate one 4MiB physical frame and map it to virtual_addr in page_dir.
   Returns true on success, false otherwise. */
bool paging_allocate_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr) {
    /* find a free physical frame */
    for (uint32_t i = 0; i < PAGE_FRAME_MAX_COUNT; i++) {
        if (!page_manager_state.page_frame_map[i]) {
            /* mark used */
            page_manager_state.page_frame_map[i] = true;
            if (page_manager_state.free_page_frame_count > 0)
                page_manager_state.free_page_frame_count--;

            /* build flags in PageDirectoryEntryFlag */
            struct PageDirectoryEntryFlag page_flag;
            /* initialize all bits to zero first (safer if header has more fields) */
            *((uint8_t*)&page_flag) = 0;
            page_flag.present_bit = 1;
#ifdef WRITE_BIT_EXISTS
            page_flag.write_bit = 1;
#endif
#ifdef USER_BIT_EXISTS
            page_flag.user_bit = 1;
#endif
#ifdef USE_PAGESIZE_4MB_EXISTS
            page_flag.use_pagesize_4_mb = 1;
#endif
            /* The header you provided earlier includes at least present_bit,
               but in your actual kit header there are more bitfields.
               Above macros are guards in case header differs; leaving them
               defined in your environment is fine. */

            /* compute physical base address of the frame */
            void *frame_addr = (void *)( (uint32_t)i * PAGE_FRAME_SIZE );

            /* update page directory entry */
            update_page_directory_entry(page_dir, frame_addr, virtual_addr, page_flag);

            return true;
        }
    }
    return false; /* no free frame */
}


/* Free mapping that corresponds to virtual_addr in given page_dir.
   Returns true on success, false otherwise. */
bool paging_free_user_page_frame(struct PageDirectory *page_dir, void *virtual_addr) {
    uint32_t page_index = ((uint32_t)virtual_addr >> 22) & 0x3FF;
    struct PageDirectoryEntry *entry = &page_dir->table[page_index];

    /* if not present, nothing to free */
    if (!entry->flag.present_bit) return false;

    /* reconstruct frame index from stored fields in entry */
    uint32_t frame_index = 0;
#ifdef HAS_HIGHER_LOWER_FIELDS
    /* If entry contains both higher_address and lower_address fields */
    frame_index = ((uint32_t)entry->higher_address << 10) | (entry->lower_address & 0x3FF);
#else
    /* Fallback: assume lower_address holds bits 31:22 directly as index */
    frame_index = (uint32_t)(entry->lower_address) & 0x3FF;
#endif

    if (frame_index < PAGE_FRAME_MAX_COUNT) {
        page_manager_state.page_frame_map[frame_index] = false;
        page_manager_state.free_page_frame_count++;
    }

    /* clear the PDE */
    /* clear flags and addresses */
    entry->flag.present_bit = 0;
#ifdef WRITE_BIT_EXISTS
    entry->flag.write_bit = 0;
#endif
#ifdef USER_BIT_EXISTS
    entry->flag.user_bit = 0;
#endif
    entry->lower_address = 0;
#ifdef HAS_HIGHER_LOWER_FIELDS
    entry->higher_address = 0;
#endif

    /* invalidate TLB for this virtual address */
    flush_single_tlb(virtual_addr);

    return true;
}

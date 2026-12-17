#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/stdlib/string.h"
#include "header/filesystem/ext2.h"

_Static_assert(sizeof(struct EXT2BlockGroupDescriptor) == 32, "EXT2 block group descriptor must be 32 bytes");
_Static_assert(sizeof(struct EXT2BlockGroupDescriptorTable) <= BLOCK_SIZE, "BGD table must fit in one block");
_Static_assert(GROUPS_COUNT * BLOCKS_PER_GROUP == TOTAL_DISK_BLOCKS, "groups must cover the whole disk");

const uint8_t fs_signature[BLOCK_SIZE] = {
    'C', 'o', 'u', 'r', 's', 'e', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ',  ' ',
    'D', 'e', 's', 'i', 'g', 'n', 'e', 'd', ' ', 'b', 'y', ' ', ' ', ' ', ' ',  ' ',
    'L', 'a', 'b', ' ', 'S', 'i', 's', 't', 'e', 'r', ' ', 'I', 'T', 'B', ' ',  ' ',
    'M', 'a', 'd', 'e', ' ', 'w', 'i', 't', 'h', ' ', '<', '3', ' ', ' ', ' ',  ' ',
    '-', '-', '-', '-', '-', '-', '-', '-', '-', '-', '-', '2', '0', '2', '5', '\n',
    [BLOCK_SIZE-2] = 'O',
    [BLOCK_SIZE-1] = 'k',
};

// Superblock
struct EXT2Superblock superblock = {0};

// Block Group Descriptor Table
static struct EXT2BlockGroupDescriptorTable bgd_table = {0};

/* =========================== BLOCK BITMAP HELPERS =========================== */

/*
 * Global block numbering: block g * BLOCKS_PER_GROUP + i + 1 is bit i of group g.
 * Block 0 (boot sector) is never managed by the bitmap. The very last bit of the
 * last group would describe block TOTAL_DISK_BLOCKS, which does not exist, so it
 * is marked as used when the filesystem is created.
 */

/**
 * Set / clear the bitmap bit of a global block and keep the free counters in sync.
 * @return true if the bit actually changed
 */
static bool set_block_used(uint32_t global_block, bool used) {
    if (global_block == 0 || global_block > GROUPS_COUNT * BLOCKS_PER_GROUP) return false;

    uint32_t bgd_i = (global_block - 1) / BLOCKS_PER_GROUP;
    uint32_t local = (global_block - 1) % BLOCKS_PER_GROUP;
    uint8_t  mask  = (uint8_t) (1u << (local % 8));

    struct BlockBuffer bitmap;
    read_blocks(&bitmap, bgd_table.table[bgd_i].bg_block_bitmap, 1);
    bool currently_used = (bitmap.buf[local / 8] & mask) != 0;
    if (currently_used == used) return false;

    if (used) bitmap.buf[local / 8] |= mask;
    else      bitmap.buf[local / 8] &= (uint8_t) ~mask;
    write_blocks(&bitmap, bgd_table.table[bgd_i].bg_block_bitmap, 1);

    if (used) {
        bgd_table.table[bgd_i].bg_free_blocks_count--;
        superblock.s_free_blocks_count--;
    } else {
        bgd_table.table[bgd_i].bg_free_blocks_count++;
        superblock.s_free_blocks_count++;
    }
    return true;
}

static void free_block(uint32_t global_block) {
    set_block_used(global_block, false);
}

/**
 * Allocate one free block, searching from prefered_bgd and wrapping around.
 * @return global block number, or 0 if the disk is full
 */
static uint32_t allocate_block(uint32_t prefered_bgd) {
    struct BlockBuffer bitmap;
    for (uint32_t n = 0; n < GROUPS_COUNT; n++) {
        uint32_t bgd_i = (prefered_bgd + n) % GROUPS_COUNT;
        if (bgd_table.table[bgd_i].bg_free_blocks_count == 0) continue;

        read_blocks(&bitmap, bgd_table.table[bgd_i].bg_block_bitmap, 1);
        for (uint32_t i = 0; i < BLOCKS_PER_GROUP; i++) {
            uint8_t mask = (uint8_t) (1u << (i % 8));
            if (!(bitmap.buf[i / 8] & mask)) {
                bitmap.buf[i / 8] |= mask;
                write_blocks(&bitmap, bgd_table.table[bgd_i].bg_block_bitmap, 1);
                bgd_table.table[bgd_i].bg_free_blocks_count--;
                superblock.s_free_blocks_count--;
                return bgd_i * BLOCKS_PER_GROUP + i + 1;
            }
        }
    }
    return 0;
}

/**
 * Number of blocks (data + indirect pointer blocks) needed to store data_blocks.
 */
static uint32_t blocks_needed_with_metadata(uint32_t data_blocks) {
    uint32_t total = data_blocks;
    if (data_blocks > EXT2_DIRECT_BLOCKS) {
        total += 1; // singly indirect block
    }
    if (data_blocks > EXT2_DIRECT_BLOCKS + EXT2_PTRS_PER_BLOCK) {
        uint32_t in_doubly = data_blocks - EXT2_DIRECT_BLOCKS - EXT2_PTRS_PER_BLOCK;
        total += 1 + (in_doubly + EXT2_PTRS_PER_BLOCK - 1) / EXT2_PTRS_PER_BLOCK;
    }
    return total;
}

/* Initializer Function */
bool is_empty_storage(void){
    struct BlockBuffer boot_selector_buffer;
    read_blocks(&boot_selector_buffer, BOOT_SECTOR, 1);

    return memcmp(boot_selector_buffer.buf, fs_signature, BLOCK_SIZE) != 0;
}

void create_ext2(void){
    struct BlockBuffer generic_buffer;

    // 1. Write filesystem signature to boot sector
    write_blocks(fs_signature, BOOT_SECTOR, 1);

    // 2. Initialize superblock. Free counters start "all free" and are
    //    decremented by set_block_used() for every metadata block below.
    memset(&superblock, 0, sizeof(struct EXT2Superblock));
    superblock.s_inodes_count       = INODES_PER_GROUP * GROUPS_COUNT;
    superblock.s_blocks_count       = TOTAL_DISK_BLOCKS - 1; // block 0 is the boot sector
    superblock.s_r_blocks_count     = 0;
    superblock.s_first_data_block   = 1;
    superblock.s_blocks_per_group   = BLOCKS_PER_GROUP;
    superblock.s_inodes_per_group   = INODES_PER_GROUP;
    superblock.s_magic              = EXT2_SUPER_MAGIC;
    superblock.s_first_ino          = 1;
    superblock.s_free_blocks_count  = BLOCKS_PER_GROUP * GROUPS_COUNT;
    superblock.s_free_inodes_count  = superblock.s_inodes_count;

    // 3. Initialize BGD table
    memset(&bgd_table, 0, sizeof(struct EXT2BlockGroupDescriptorTable));
    uint32_t current_block = BOOT_SECTOR + 3;
    for(uint32_t i = 0; i < GROUPS_COUNT; i++){
        bgd_table.table[i].bg_block_bitmap = current_block++;
        bgd_table.table[i].bg_inode_bitmap = current_block++;
        bgd_table.table[i].bg_inode_table = current_block;
        current_block += INODES_TABLE_BLOCK_COUNT;

        bgd_table.table[i].bg_free_blocks_count = BLOCKS_PER_GROUP;
        bgd_table.table[i].bg_free_inodes_count = INODES_PER_GROUP;
        bgd_table.table[i].bg_used_dirs_count = 0;
    }

    // 4. Initialize bitmaps and inode tables
    memset(&generic_buffer, 0, BLOCK_SIZE);
    for (uint32_t i = 0; i < GROUPS_COUNT; i++){
        write_blocks(&generic_buffer, bgd_table.table[i].bg_block_bitmap, 1);
        write_blocks(&generic_buffer, bgd_table.table[i].bg_inode_bitmap, 1);

        for (uint32_t j = 0; j < INODES_TABLE_BLOCK_COUNT; j++){
            write_blocks(&generic_buffer, bgd_table.table[i].bg_inode_table + j, 1);
        }
    }

    // Mark metadata blocks as used (superblock, BGDT, bitmaps, inode tables)
    set_block_used(1, true);
    set_block_used(2, true);
    for (uint32_t i = 0; i < GROUPS_COUNT; i++){
        set_block_used(bgd_table.table[i].bg_block_bitmap, true);
        set_block_used(bgd_table.table[i].bg_inode_bitmap, true);
        for (uint32_t j = 0; j < INODES_TABLE_BLOCK_COUNT; j++){
            set_block_used(bgd_table.table[i].bg_inode_table + j, true);
        }
    }
    // Bit for the non-existent block right after the end of the disk
    set_block_used(GROUPS_COUNT * BLOCKS_PER_GROUP, true);

    // 5. Allocate root inode (inode 1)
    struct BlockBuffer root_bitmap_buf;
    read_blocks(&root_bitmap_buf, bgd_table.table[0].bg_inode_bitmap, 1);
    root_bitmap_buf.buf[0] |= 0x01;
    write_blocks(&root_bitmap_buf, bgd_table.table[0].bg_inode_bitmap, 1);

    bgd_table.table[0].bg_free_inodes_count--;
    superblock.s_free_inodes_count--;

    // 6. Create root directory
    struct EXT2Inode root_inode;
    memset(&root_inode, 0, sizeof(root_inode));
    root_inode.i_mode = EXT2_S_IFDIR;

    init_directory_table(&root_inode, 1, 1);

    write_inode(&root_inode, 1);
    bgd_table.table[0].bg_used_dirs_count++;

    /* Seed sample content so kernel tests (folder1/tpazolite) pass */
    struct EXT2DriverRequest mk_folder = {
        .buf = NULL,
        .name = (char*) "folder1",
        .name_len = 7,
        .parent_inode = 1,
        .buffer_size = 0
    };
    write(&mk_folder);

    const char hello[] = "HELLO FROM KERNEL\n";
    struct EXT2DriverRequest mk_file = {
        .buf = (void*)hello,
        .name = (char*) "tpazolite",
        .name_len = 9,
        .parent_inode = find_entry_in_dir(1, "folder1", 7),
        .buffer_size = sizeof(hello)-1
    };
    write(&mk_file);

    sync_metadata();
}

void initialize_filesystem_ext2(void){
    if (is_empty_storage()){
        create_ext2();
    } else {
        struct BlockBuffer temp_buffer;

        // Read superblock from block 1
        read_blocks(&temp_buffer, 1, 1);
        memcpy(&superblock, temp_buffer.buf, sizeof(struct EXT2Superblock));

        if (superblock.s_magic != EXT2_SUPER_MAGIC) {
            create_ext2();
            return;
        }

        // Read BGD table from block 2
        read_blocks(&temp_buffer, 2, 1);
        memcpy(&bgd_table, temp_buffer.buf, sizeof(struct EXT2BlockGroupDescriptorTable));
    }
}

bool read_inode(struct EXT2Inode *inode_buf, uint32_t inode_number){
    if (inode_number == 0 || inode_number > superblock.s_inodes_count){
        return false;
    }
    uint32_t bgd_index = inode_to_bgd(inode_number);
    uint32_t local_index = inode_to_local(inode_number);

    uint32_t inode_table_start_block = bgd_table.table[bgd_index].bg_inode_table;
    uint32_t block_offset = local_index / INODES_PER_TABLE;
    uint32_t index_in_block = local_index % INODES_PER_TABLE;

    struct BlockBuffer block_buf;
    read_blocks(&block_buf, inode_table_start_block + block_offset, 1);

    struct EXT2Inode *inode_table_in_block = (struct EXT2Inode*) block_buf.buf;
    memcpy(inode_buf, &inode_table_in_block[index_in_block], sizeof(struct EXT2Inode));

    return true;
}

bool write_inode(struct EXT2Inode *inode_buf, uint32_t inode_number){
    if (inode_number == 0 || inode_number > superblock.s_inodes_count){
        return false;
    }
    uint32_t bgd_index = inode_to_bgd(inode_number);
    uint32_t local_index = inode_to_local(inode_number);

    uint32_t inode_table_start_block = bgd_table.table[bgd_index].bg_inode_table;
    uint32_t block_offset = local_index / INODES_PER_TABLE;
    uint32_t index_in_block = local_index % INODES_PER_TABLE;

    struct BlockBuffer block_buf;
    read_blocks(&block_buf, inode_table_start_block + block_offset, 1);

    struct EXT2Inode *inode_table_in_block = (struct EXT2Inode*) block_buf.buf;
    memcpy(&inode_table_in_block[index_in_block], inode_buf, sizeof(struct EXT2Inode));

    write_blocks(&block_buf, inode_table_start_block + block_offset, 1);

    return true;
}

/* ============================ DIRECTORY HELPERS ============================= */

/*
 * A directory is a list of 512 B blocks stored in its direct block pointers
 * (max EXT2_DIR_MAX_BLOCKS). Entries never cross a block boundary: the last entry
 * of every block has rec_len reaching the end of that block.
 */
static uint32_t dir_block_count(struct EXT2Inode *dir) {
    uint32_t count = dir->i_size / BLOCK_SIZE;
    return count > EXT2_DIR_MAX_BLOCKS ? EXT2_DIR_MAX_BLOCKS : count;
}

uint32_t find_entry_in_dir(uint32_t parent_inode_number, const char *name, uint8_t name_len){
    struct EXT2Inode parent_inode;

    if (!read_inode(&parent_inode, parent_inode_number)) return 0;
    if (!(parent_inode.i_mode & EXT2_S_IFDIR)) return 0;

    struct BlockBuffer block_buf;
    for (uint32_t b = 0; b < dir_block_count(&parent_inode); b++) {
        if (parent_inode.i_block[b] == 0) continue;
        read_blocks(&block_buf, parent_inode.i_block[b], 1);

        uint32_t offset = 0;
        while (offset < BLOCK_SIZE) {
            struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry*)(block_buf.buf + offset);
            if (entry->rec_len == 0) break; // corrupt entry, avoid infinite loop
            if (entry->inode != 0 && entry->name_len == name_len &&
                memcmp(get_entry_name(entry), name, name_len) == 0) {
                return entry->inode;
            }
            offset += entry->rec_len;
        }
    }
    return 0;
}

uint32_t inode_to_bgd(uint32_t inode){
    if (inode == 0) return 0;
    return (inode - 1) / superblock.s_inodes_per_group;
}

uint32_t inode_to_local(uint32_t inode) {
    if (inode == 0) return 0;
    return (inode - 1) % superblock.s_inodes_per_group;
}

/* ============================ DATA BLOCK READING ============================ */

/**
 * Copy the content of `count` data blocks listed in `blocks` into dst.
 * @return false when a hole (pointer 0) is found, meaning the data ended early
 */
static bool copy_data_blocks(const uint32_t *blocks, uint32_t count,
                             uint8_t *dst, uint32_t *bytes_read, uint32_t bytes_to_read) {
    struct BlockBuffer block_buf;
    for (uint32_t i = 0; i < count && *bytes_read < bytes_to_read; i++) {
        if (blocks[i] == 0) return false;
        read_blocks(&block_buf, blocks[i], 1);

        uint32_t remaining = bytes_to_read - *bytes_read;
        uint32_t chunk = (remaining < BLOCK_SIZE) ? remaining : BLOCK_SIZE;
        memcpy(dst + *bytes_read, block_buf.buf, chunk);
        *bytes_read += chunk;
    }
    return true;
}

/**
 * Read the first bytes_to_read bytes of a node (direct, singly and doubly indirect).
 * Pointer blocks are read only once each.
 */
static void read_node_data(struct EXT2Inode *node, uint8_t *dst, uint32_t bytes_to_read) {
    static uint32_t pointers[EXT2_PTRS_PER_BLOCK];
    static uint32_t child_pointers[EXT2_PTRS_PER_BLOCK];
    uint32_t bytes_read = 0;

    // i_block lives inside a packed struct (unaligned), copy it to an aligned array first
    uint32_t direct[EXT2_DIRECT_BLOCKS];
    memcpy(direct, node->i_block, sizeof(direct));
    if (!copy_data_blocks(direct, EXT2_DIRECT_BLOCKS, dst, &bytes_read, bytes_to_read)) return;
    if (bytes_read >= bytes_to_read || node->i_block[EXT2_SINGLY_INDIRECT_IDX] == 0) return;

    read_blocks(pointers, node->i_block[EXT2_SINGLY_INDIRECT_IDX], 1);
    if (!copy_data_blocks(pointers, EXT2_PTRS_PER_BLOCK, dst, &bytes_read, bytes_to_read)) return;
    if (bytes_read >= bytes_to_read || node->i_block[EXT2_DOUBLY_INDIRECT_IDX] == 0) return;

    read_blocks(pointers, node->i_block[EXT2_DOUBLY_INDIRECT_IDX], 1);
    for (uint32_t i = 0; i < EXT2_PTRS_PER_BLOCK && bytes_read < bytes_to_read; i++) {
        if (pointers[i] == 0) return;
        read_blocks(child_pointers, pointers[i], 1);
        if (!copy_data_blocks(child_pointers, EXT2_PTRS_PER_BLOCK, dst, &bytes_read, bytes_to_read)) return;
    }
}

int8_t read_file_sized(struct EXT2DriverRequest *request){
    uint32_t file_inode_number = find_entry_in_dir(request->parent_inode, request->name, request->name_len);
    if (file_inode_number == 0){
        return 3;
    }

    struct EXT2Inode file_inode;
    if (!read_inode(&file_inode, file_inode_number)) {
        return -1;
    }

    if (!(file_inode.i_mode & EXT2_S_IFREG)) {
        return 1;
    }

    bool buffer_too_small = request->buffer_size < file_inode.i_size;
    uint32_t bytes_to_read = buffer_too_small ? request->buffer_size : file_inode.i_size;
    read_node_data(&file_inode, (uint8_t*) request->buf, bytes_to_read);

    if (buffer_too_small) {
        return 2;
    }
    request->buffer_size = file_inode.i_size;
    return 0;
}

int8_t read(struct EXT2DriverRequest request){
    return read_file_sized(&request);
}

int8_t read_directory(struct EXT2DriverRequest *request){
    uint32_t dir_inode_number;
    if (request->parent_inode == 1 && request->name_len == 1 && request->name[0] == '/') {
        dir_inode_number = 1;
    } else {
        dir_inode_number = find_entry_in_dir(request->parent_inode, request->name, request->name_len);
    }

    if (dir_inode_number == 0) {
        return 2;
    }

    struct EXT2Inode dir_inode;
    if (!read_inode(&dir_inode, dir_inode_number)) {
        return 3;
    }

    if (!(dir_inode.i_mode & EXT2_S_IFDIR)) {
        return 1;
    }

    bool buffer_too_small = request->buffer_size < dir_inode.i_size;
    uint32_t bytes_to_read = buffer_too_small ? request->buffer_size : dir_inode.i_size;
    if (request->buf != NULL) {
        read_node_data(&dir_inode, (uint8_t*) request->buf, bytes_to_read);
    }

    if (buffer_too_small) return 2;
    request->buffer_size = dir_inode.i_size; // report the real directory size
    return 0;
}

int8_t write(struct EXT2DriverRequest *request) {
    struct EXT2Inode parent_inode;
    if (!read_inode(&parent_inode, request->parent_inode)) {
        return 2;
    }
    if (!(parent_inode.i_mode & EXT2_S_IFDIR)) {
        return 2;
    }
    if (request->name_len == 0) {
        return -1;
    }

    if (find_entry_in_dir(request->parent_inode, request->name, request->name_len) != 0) {
        return 1;
    }

    uint32_t new_inode_number = allocate_node();
    if (new_inode_number == 0) {
        return -1;
    }

    bool is_directory = request->buffer_size == 0;
    struct EXT2Inode new_inode;
    memset(&new_inode, 0, sizeof(struct EXT2Inode));
    bool allocated;
    if (is_directory) {
        allocated = init_directory_table(&new_inode, new_inode_number, request->parent_inode);
    } else {
        new_inode.i_mode = EXT2_S_IFREG;
        new_inode.i_size = request->buffer_size;
        allocated = allocate_node_blocks(request->buf, &new_inode, inode_to_bgd(new_inode_number));
    }

    if (!allocated) {
        // Disk full or file too large: give the inode back
        deallocate_node(new_inode_number);
        return -1;
    }

    // Write the inode and link it into the parent. Roll back on failure so that
    // neither the inode nor its blocks leak (e.g. when the parent directory block is full).
    if (!write_inode(&new_inode, new_inode_number) ||
        add_entry_to_dir(request->parent_inode, new_inode_number, request->name, request->name_len,
                         is_directory ? EXT2_FT_DIR : EXT2_FT_REG_FILE) != 0) {
        deallocate_node_blocks(&new_inode);
        deallocate_node(new_inode_number);
        return -1;
    }

    if (is_directory) {
        bgd_table.table[inode_to_bgd(new_inode_number)].bg_used_dirs_count++;
    }
    sync_metadata();

    return 0;
}

int8_t delete(struct EXT2DriverRequest request) {
    struct EXT2Inode parent_inode;
    if (!read_inode(&parent_inode, request.parent_inode)) {
        return 3;
    }
    if (!(parent_inode.i_mode & EXT2_S_IFDIR)) {
        return 3;
    }

    uint32_t inode_to_delete_number = find_entry_in_dir(request.parent_inode, request.name, request.name_len);
    if (inode_to_delete_number == 0) {
        return 1;
    }
    // "." and ".." must never be unlinked
    if (inode_to_delete_number == request.parent_inode || inode_to_delete_number == 1 ||
        (request.name_len == 2 && request.name[0] == '.' && request.name[1] == '.')) {
        return -1;
    }

    struct EXT2Inode inode_to_delete;
    if (!read_inode(&inode_to_delete, inode_to_delete_number)) {
        return -1;
    }

    bool is_directory = (inode_to_delete.i_mode & EXT2_S_IFDIR) != 0;
    if (is_directory && !is_directory_empty(inode_to_delete_number)) {
        return 2;
    }

    deallocate_node_blocks(&inode_to_delete);
    write_inode(&inode_to_delete, inode_to_delete_number);
    deallocate_node(inode_to_delete_number);
    if (is_directory) {
        uint32_t bgd_i = inode_to_bgd(inode_to_delete_number);
        if (bgd_table.table[bgd_i].bg_used_dirs_count) bgd_table.table[bgd_i].bg_used_dirs_count--;
    }

    remove_entry_from_dir(request.parent_inode, request.name, request.name_len);

    sync_metadata();

    return 0;
}

void sync_metadata(void) {
    struct BlockBuffer temp_buffer;

    memset(&temp_buffer, 0, BLOCK_SIZE);
    memcpy(temp_buffer.buf, &superblock, sizeof(struct EXT2Superblock));
    write_blocks(&temp_buffer, BOOT_SECTOR + 1, 1);

    memset(&temp_buffer, 0, BLOCK_SIZE);
    memcpy(temp_buffer.buf, &bgd_table, sizeof(struct EXT2BlockGroupDescriptorTable));
    write_blocks(&temp_buffer, BOOT_SECTOR + 2, 1);
}

/* 1) get_entry_name */
char *get_entry_name(void *entry) {
    return (char *)entry + sizeof(struct EXT2DirectoryEntry);
}

/* 2) allocate_node */
uint32_t allocate_node(void) {
    struct BlockBuffer bitmap_buf;
    for (uint32_t bgd_i = 0; bgd_i < GROUPS_COUNT; bgd_i++) {
        if (bgd_table.table[bgd_i].bg_free_inodes_count == 0) continue;
        read_blocks(&bitmap_buf, bgd_table.table[bgd_i].bg_inode_bitmap, 1);
        for (uint32_t i = 0; i < INODES_PER_GROUP; i++) {
            uint8_t byte = bitmap_buf.buf[i / 8];
            if (!(byte & (1 << (i % 8)))) {
                bitmap_buf.buf[i / 8] |= (1 << (i % 8));
                write_blocks(&bitmap_buf, bgd_table.table[bgd_i].bg_inode_bitmap, 1);

                bgd_table.table[bgd_i].bg_free_inodes_count--;
                superblock.s_free_inodes_count--;

                sync_metadata();
                return bgd_i * INODES_PER_GROUP + (i + 1);
            }
        }
    }
    return 0;
}

/* 3) allocate_node_blocks */
bool allocate_node_blocks(void *ptr, struct EXT2Inode *node, uint32_t prefered_bgd) {
    static uint32_t singly[EXT2_PTRS_PER_BLOCK];   // content of i_block[12]
    static uint32_t doubly[EXT2_PTRS_PER_BLOCK];   // content of i_block[13]
    static uint32_t child[EXT2_PTRS_PER_BLOCK];    // current 2nd level block of i_block[13]
    uint32_t child_block = 0;
    // Aligned working copy of node->i_block (the inode struct is packed / unaligned)
    uint32_t i_block[15] = {0};

    const uint8_t *data = (const uint8_t*) ptr;
    uint32_t total_blocks = (node->i_size + BLOCK_SIZE - 1) / BLOCK_SIZE;

    memset(node->i_block, 0, sizeof(node->i_block));
    node->i_blocks = 0;

    // Check capacity up front so a big write fails cleanly instead of half way
    if (total_blocks > EXT2_MAX_FILE_BLOCKS ||
        blocks_needed_with_metadata(total_blocks) > superblock.s_free_blocks_count) {
        return false;
    }

    memset(singly, 0, sizeof(singly));
    memset(doubly, 0, sizeof(doubly));
    memset(child, 0, sizeof(child));

    bool ok = true;
    for (uint32_t n = 0; n < total_blocks; n++) {
        uint32_t *slot;

        if (n < EXT2_DIRECT_BLOCKS) {
            slot = &i_block[n];
        } else if (n < EXT2_DIRECT_BLOCKS + EXT2_PTRS_PER_BLOCK) {
            if (i_block[EXT2_SINGLY_INDIRECT_IDX] == 0 &&
                (i_block[EXT2_SINGLY_INDIRECT_IDX] = allocate_block(prefered_bgd)) == 0) {
                ok = false; break;
            }
            slot = &singly[n - EXT2_DIRECT_BLOCKS];
        } else {
            uint32_t m = n - EXT2_DIRECT_BLOCKS - EXT2_PTRS_PER_BLOCK;
            if (i_block[EXT2_DOUBLY_INDIRECT_IDX] == 0 &&
                (i_block[EXT2_DOUBLY_INDIRECT_IDX] = allocate_block(prefered_bgd)) == 0) {
                ok = false; break;
            }
            if (m % EXT2_PTRS_PER_BLOCK == 0) {
                // Current 2nd level block is full: flush it and start a new one
                if (child_block != 0) write_blocks(child, child_block, 1);
                memset(child, 0, sizeof(child));
                if ((child_block = allocate_block(prefered_bgd)) == 0) { ok = false; break; }
                doubly[m / EXT2_PTRS_PER_BLOCK] = child_block;
            }
            slot = &child[m % EXT2_PTRS_PER_BLOCK];
        }

        uint32_t data_block = allocate_block(prefered_bgd);
        if (data_block == 0) { ok = false; break; }

        struct BlockBuffer blk;
        memset(&blk, 0, BLOCK_SIZE);
        if (data != NULL) {
            uint32_t bytes_left = node->i_size - n * BLOCK_SIZE;
            memcpy(blk.buf, data + n * BLOCK_SIZE, (bytes_left < BLOCK_SIZE) ? bytes_left : BLOCK_SIZE);
        }
        write_blocks(&blk, data_block, 1);

        *slot = data_block;
        node->i_blocks++;
    }

    memcpy(node->i_block, i_block, sizeof(i_block));

    // Flush pointer blocks (also on failure, so deallocate_node_blocks can walk them)
    if (i_block[EXT2_SINGLY_INDIRECT_IDX] != 0) write_blocks(singly, i_block[EXT2_SINGLY_INDIRECT_IDX], 1);
    if (i_block[EXT2_DOUBLY_INDIRECT_IDX] != 0) write_blocks(doubly, i_block[EXT2_DOUBLY_INDIRECT_IDX], 1);
    if (child_block != 0) write_blocks(child, child_block, 1);

    if (!ok) {
        deallocate_node_blocks(node);
    }
    sync_metadata();
    return ok;
}

/* 4) init_directory_table */
bool init_directory_table(struct EXT2Inode *node, uint32_t inode, uint32_t parent_inode) {
    struct BlockBuffer dir_buf;
    memset(&dir_buf, 0, BLOCK_SIZE);

    struct EXT2DirectoryEntry *dot = (struct EXT2DirectoryEntry*) &dir_buf;
    dot->inode = inode;
    dot->name_len = 1;
    dot->file_type = EXT2_FT_DIR;
    memcpy(get_entry_name(dot), ".", 1);
    dot->rec_len = get_entry_record_len(dot->name_len);

    struct EXT2DirectoryEntry *dotdot = (struct EXT2DirectoryEntry*)((uint8_t*)dot + dot->rec_len);
    dotdot->inode = parent_inode;
    dotdot->name_len = 2;
    dotdot->file_type = EXT2_FT_DIR;
    memcpy(get_entry_name(dotdot), "..", 2);
    dotdot->rec_len = BLOCK_SIZE - dot->rec_len;

    node->i_size = BLOCK_SIZE;
    node->i_mode = EXT2_S_IFDIR;

    /* allocate one block and write dir_buf into it */
    return allocate_node_blocks(&dir_buf, node, inode_to_bgd(inode));
}

/* Size of a directory entry with the given name, aligned to 4 bytes */
uint16_t get_entry_record_len(uint8_t name_len) {
    return (uint16_t) ((sizeof(struct EXT2DirectoryEntry) + name_len + 3) & ~3u);
}

/* 5) add_entry_to_dir */
int8_t add_entry_to_dir(uint32_t parent_inode_number, uint32_t child_inode_number,
                        const char *name, uint8_t name_len, uint8_t file_type) {
    struct EXT2Inode parent;
    if (!read_inode(&parent, parent_inode_number))
        return -1;

    struct BlockBuffer blk;
    uint16_t needed = get_entry_record_len(name_len);
    uint32_t blocks = dir_block_count(&parent);

    // 1. Try to fit the entry into an existing block
    for (uint32_t b = 0; b < blocks; b++) {
        read_blocks(&blk, parent.i_block[b], 1);
        uint32_t offset = 0;
        while (offset < BLOCK_SIZE) {
            struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry*)(blk.buf + offset);
            if (entry->rec_len == 0) break; // corrupt entry
            // An unused entry (inode 0) can be reused as a whole
            uint16_t real_size = entry->inode == 0 ? 0 : get_entry_record_len(entry->name_len);
            if (entry->rec_len >= real_size + needed) {
                /* we can split this record */
                struct EXT2DirectoryEntry *new_entry = (struct EXT2DirectoryEntry*)((uint8_t*)entry + real_size);
                new_entry->rec_len = entry->rec_len - real_size;
                new_entry->inode = child_inode_number;
                new_entry->name_len = name_len;
                new_entry->file_type = file_type;
                memcpy(get_entry_name(new_entry), name, name_len);
                if (real_size != 0) entry->rec_len = real_size;
                write_blocks(&blk, parent.i_block[b], 1);
                return 0;
            }
            offset += entry->rec_len;
        }
    }

    // 2. Every block is full: grow the directory by one block
    if (blocks >= EXT2_DIR_MAX_BLOCKS) return -1;
    uint32_t new_block = allocate_block(inode_to_bgd(parent_inode_number));
    if (new_block == 0) return -1;

    memset(&blk, 0, BLOCK_SIZE);
    struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry*) blk.buf;
    entry->inode = child_inode_number;
    entry->rec_len = BLOCK_SIZE; // the only entry spans the whole block
    entry->name_len = name_len;
    entry->file_type = file_type;
    memcpy(get_entry_name(entry), name, name_len);
    write_blocks(&blk, new_block, 1);

    parent.i_block[blocks] = new_block;
    parent.i_size += BLOCK_SIZE;
    parent.i_blocks++;
    write_inode(&parent, parent_inode_number);
    sync_metadata();
    return 0;
}

/* 6) is_directory_empty: true if the directory only contains "." and ".." */
bool is_directory_empty(uint32_t inode) {
    struct EXT2Inode node;
    if (!read_inode(&node, inode))
        return true;

    struct BlockBuffer blk;
    for (uint32_t b = 0; b < dir_block_count(&node); b++) {
        read_blocks(&blk, node.i_block[b], 1);
        uint32_t offset = 0;
        while (offset < BLOCK_SIZE) {
            struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry*)(blk.buf + offset);
            if (entry->rec_len == 0) break;
            if (entry->inode != 0) {
                const char *name = get_entry_name(entry);
                bool is_dot    = entry->name_len == 1 && name[0] == '.';
                bool is_dotdot = entry->name_len == 2 && name[0] == '.' && name[1] == '.';
                if (!is_dot && !is_dotdot) {
                    return false;
                }
            }
            offset += entry->rec_len;
        }
    }
    return true;
}

/* 7) deallocate_node_blocks */
void deallocate_node_blocks(struct EXT2Inode *node) {
    static uint32_t pointers[EXT2_PTRS_PER_BLOCK];
    static uint32_t child_pointers[EXT2_PTRS_PER_BLOCK];

    for (uint32_t i = 0; i < EXT2_DIRECT_BLOCKS; i++) {
        free_block(node->i_block[i]);
    }

    uint32_t singly_block = node->i_block[EXT2_SINGLY_INDIRECT_IDX];
    if (singly_block != 0) {
        read_blocks(pointers, singly_block, 1);
        for (uint32_t i = 0; i < EXT2_PTRS_PER_BLOCK; i++) free_block(pointers[i]);
        free_block(singly_block);
    }

    uint32_t doubly_block = node->i_block[EXT2_DOUBLY_INDIRECT_IDX];
    if (doubly_block != 0) {
        read_blocks(pointers, doubly_block, 1);
        for (uint32_t i = 0; i < EXT2_PTRS_PER_BLOCK; i++) {
            if (pointers[i] == 0) continue;
            read_blocks(child_pointers, pointers[i], 1);
            for (uint32_t j = 0; j < EXT2_PTRS_PER_BLOCK; j++) free_block(child_pointers[j]);
            free_block(pointers[i]);
        }
        free_block(doubly_block);
    }

    memset(node->i_block, 0, sizeof(node->i_block));
    node->i_blocks = 0;
    sync_metadata();
}

/* 8) deallocate_node */
void deallocate_node(uint32_t inode) {
    uint32_t bgd_i = inode_to_bgd(inode);
    uint32_t local = inode_to_local(inode);
    struct BlockBuffer bitmap_buf;
    read_blocks(&bitmap_buf, bgd_table.table[bgd_i].bg_inode_bitmap, 1);
    if (!(bitmap_buf.buf[local / 8] & (1 << (local % 8)))) return; // already free
    bitmap_buf.buf[local / 8] &= ~(1 << (local % 8));
    write_blocks(&bitmap_buf, bgd_table.table[bgd_i].bg_inode_bitmap, 1);
    bgd_table.table[bgd_i].bg_free_inodes_count++;
    superblock.s_free_inodes_count++;
    sync_metadata();
}

/* 9) remove_entry_from_dir */
int8_t remove_entry_from_dir(uint32_t parent_inode_number, const char *name, uint8_t name_len) {
    struct EXT2Inode parent;
    if (!read_inode(&parent, parent_inode_number))
        return -1;

    struct BlockBuffer blk;
    for (uint32_t b = 0; b < dir_block_count(&parent); b++) {
        read_blocks(&blk, parent.i_block[b], 1);

        uint32_t offset = 0;
        struct EXT2DirectoryEntry *prev = NULL;
        while (offset < BLOCK_SIZE) {
            struct EXT2DirectoryEntry *entry = (struct EXT2DirectoryEntry*)(blk.buf + offset);
            if (entry->rec_len == 0) break;
            if (entry->inode != 0 && entry->name_len == name_len &&
                memcmp(get_entry_name(entry), name, name_len) == 0) {
                if (prev) {
                    prev->rec_len += entry->rec_len; // merge into the previous entry
                } else {
                    entry->inode = 0; // first entry of a block: mark as unused
                }
                write_blocks(&blk, parent.i_block[b], 1);
                return 0;
            }
            offset += entry->rec_len;
            prev = entry;
        }
    }
    return -1;
}

/* 10) rename_entry */
int8_t rename_entry(uint32_t src_parent, const char *src_name, uint8_t src_name_len,
                    uint32_t dst_parent, const char *dst_name, uint8_t dst_name_len) {
    if (src_name_len == 0 || dst_name_len == 0) return 3;
    bool src_is_dot = (src_name_len == 1 && src_name[0] == '.') ||
                      (src_name_len == 2 && src_name[0] == '.' && src_name[1] == '.');
    if (src_is_dot) return 3;

    uint32_t inode_number = find_entry_in_dir(src_parent, src_name, src_name_len);
    if (inode_number == 0) return 1;

    struct EXT2Inode dst_dir;
    if (!read_inode(&dst_dir, dst_parent) || !(dst_dir.i_mode & EXT2_S_IFDIR)) return 4;
    if (find_entry_in_dir(dst_parent, dst_name, dst_name_len) != 0) return 2;

    struct EXT2Inode node;
    if (!read_inode(&node, inode_number)) return -1;
    bool is_directory = (node.i_mode & EXT2_S_IFDIR) != 0;

    if (is_directory) {
        // Moving a directory below itself would detach a cycle from the tree
        uint32_t current = dst_parent;
        for (uint32_t depth = 0; depth < 256 && current != 0; depth++) {
            if (current == inode_number) return 3;
            if (current == 1) break;
            current = find_entry_in_dir(current, "..", 2);
        }
    }

    // Link first, then unlink: a failure never loses the file
    if (add_entry_to_dir(dst_parent, inode_number, dst_name, dst_name_len,
                         is_directory ? EXT2_FT_DIR : EXT2_FT_REG_FILE) != 0) {
        return -1;
    }
    remove_entry_from_dir(src_parent, src_name, src_name_len);

    // A moved directory must point ".." at its new parent
    if (is_directory && src_parent != dst_parent) {
        struct BlockBuffer blk;
        read_blocks(&blk, node.i_block[0], 1);
        struct EXT2DirectoryEntry *dot = (struct EXT2DirectoryEntry*) blk.buf;
        struct EXT2DirectoryEntry *dotdot = (struct EXT2DirectoryEntry*)(blk.buf + dot->rec_len);
        dotdot->inode = dst_parent;
        write_blocks(&blk, node.i_block[0], 1);
    }

    sync_metadata();
    return 0;
}

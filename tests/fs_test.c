// Host test harness for src/ext2.c on a 16 MB RAM disk.
// Build & run: make test-fs (compiled with AddressSanitizer + UBSan)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "header/filesystem/ext2.h"

static uint8_t *disk;
extern struct EXT2Superblock superblock;

void read_blocks(void *ptr, uint32_t lba, uint8_t count) {
    if ((uint64_t)(lba + count) * BLOCK_SIZE > DISK_SPACE) { fprintf(stderr, "read OOB lba=%u\n", lba); abort(); }
    memcpy(ptr, disk + (size_t)lba * BLOCK_SIZE, (size_t)count * BLOCK_SIZE);
}
void write_blocks(const void *ptr, uint32_t lba, uint8_t count) {
    if ((uint64_t)(lba + count) * BLOCK_SIZE > DISK_SPACE) { fprintf(stderr, "write OOB lba=%u\n", lba); abort(); }
    memcpy(disk + (size_t)lba * BLOCK_SIZE, ptr, (size_t)count * BLOCK_SIZE);
}

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t bitmap_used_bits(void) {
    // Count set bits in all block bitmaps (blocks 3, 21, 39, ... per create_ext2 layout)
    uint32_t used = 0;
    for (uint32_t g = 0; g < GROUPS_COUNT; g++) {
        uint32_t bb = 3 + g * 18;
        for (int i = 0; i < BLOCK_SIZE; i++) used += __builtin_popcount(disk[bb * BLOCK_SIZE + i]);
    }
    return used;
}

static int8_t wr(uint32_t parent, const char *name, void *buf, uint32_t size) {
    struct EXT2DriverRequest r = { .buf = buf, .name = (char*)name, .name_len = strlen(name), .parent_inode = parent, .buffer_size = size };
    return write(&r);
}
static int8_t del(uint32_t parent, const char *name) {
    struct EXT2DriverRequest r = { .name = (char*)name, .name_len = strlen(name), .parent_inode = parent };
    return delete(r);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    disk = calloc(1, DISK_SPACE);
    initialize_filesystem_ext2();
    CHECK(superblock.s_magic == EXT2_SUPER_MAGIC, "magic");
    printf("groups=%u blocks/group=%u free=%u\n", (unsigned)GROUPS_COUNT, (unsigned)BLOCKS_PER_GROUP, superblock.s_free_blocks_count);

    // Invariant: free counter + used bitmap bits == managed bits
    CHECK(superblock.s_free_blocks_count + bitmap_used_bits() == GROUPS_COUNT * BLOCKS_PER_GROUP,
          "free counter inconsistent after mkfs: free=%u used=%u", superblock.s_free_blocks_count, bitmap_used_bits());

    uint32_t free_before = superblock.s_free_blocks_count;
    uint32_t inodes_before = superblock.s_free_inodes_count;

    // Round trip of many sizes, across direct / singly / doubly indirect boundaries
    uint32_t sizes[] = { 1, 511, 512, 513, 12*512, 12*512+1, (12+128)*512, (12+128)*512+1, 192104, 1500000, 5u*1024*1024 };
    uint8_t *src = malloc(6u*1024*1024), *dst = malloc(6u*1024*1024);
    for (size_t k = 0; k < sizeof(sizes)/sizeof(sizes[0]); k++) {
        uint32_t sz = sizes[k];
        for (uint32_t i = 0; i < sz; i++) src[i] = (uint8_t)(i * 31 + k + (i >> 9));
        char name[16]; snprintf(name, sizeof name, "f%zu", k);
        CHECK(wr(1, name, src, sz) == 0, "write %s size %u", name, sz);

        memset(dst, 0xAA, sz + 16);
        struct EXT2DriverRequest r = { .buf = dst, .name = name, .name_len = strlen(name), .parent_inode = 1, .buffer_size = sz };
        CHECK(read_file_sized(&r) == 0 && r.buffer_size == sz, "read %s ret/size (%u)", name, r.buffer_size);
        CHECK(memcmp(src, dst, sz) == 0, "content mismatch %s size %u", name, sz);
        CHECK(dst[sz] == 0xAA, "read wrote past requested size for %s", name);

        // Too small buffer -> code 2, and no overflow
        if (sz > 1) {
            memset(dst, 0xAA, sz);
            struct EXT2DriverRequest s = r; s.buffer_size = sz - 1;
            CHECK(read_file_sized(&s) == 2 && dst[sz - 1] == 0xAA, "short buffer %s", name);
        }
        CHECK(superblock.s_free_blocks_count + bitmap_used_bits() == GROUPS_COUNT * BLOCKS_PER_GROUP, "counter drift after write %s", name);
        CHECK(del(1, name) == 0, "delete %s", name);
        CHECK(superblock.s_free_blocks_count == free_before, "block leak after delete %s: %u vs %u", name, superblock.s_free_blocks_count, free_before);
        CHECK(superblock.s_free_inodes_count == inodes_before, "inode leak after delete %s", name);
    }

    // Too large (> max file size) fails cleanly
    CHECK(wr(1, "huge", NULL, (EXT2_MAX_FILE_BLOCKS + 1) * BLOCK_SIZE) == -1, "oversized write must fail");
    CHECK(superblock.s_free_blocks_count == free_before && superblock.s_free_inodes_count == inodes_before, "leak after oversized write");

    // Disk full: fill with 8MB files until failure, then everything is still consistent
    int n = 0; char nm[32];
    for (;; n++) { snprintf(nm, sizeof nm, "big%d", n); if (wr(1, nm, NULL, 8000000) != 0) break; }
    printf("fitted %d x 8MB files before full, free=%u\n", n, superblock.s_free_blocks_count);
    CHECK(n == 2, "expected exactly two 7.6MiB files to fit on 16MiB disk, got %d", n);
    CHECK(superblock.s_free_blocks_count + bitmap_used_bits() == GROUPS_COUNT * BLOCKS_PER_GROUP, "counter drift after disk full");
    for (int i = 0; i < n; i++) { snprintf(nm, sizeof nm, "big%d", i); CHECK(del(1, nm) == 0, "delete %s", nm); }
    CHECK(superblock.s_free_blocks_count == free_before && superblock.s_free_inodes_count == inodes_before, "leak after disk-full test");

    // Directory semantics
    CHECK(wr(1, "dir", NULL, 0) == 0, "mkdir");
    uint32_t dir = find_entry_in_dir(1, "dir", 3);
    CHECK(dir != 0 && is_directory_empty(dir), "new dir empty");
    CHECK(wr(dir, "ab", "x", 1) == 0, "file with 2-char name");
    CHECK(!is_directory_empty(dir), "dir with 'ab' must NOT be empty (old name_len>2 bug)");
    CHECK(del(1, "dir") == 2, "rm non-empty dir must fail");
    CHECK(del(dir, "..") == -1 && del(dir, ".") == -1, "must not delete . or ..");
    CHECK(del(dir, "ab") == 0 && del(1, "dir") == 0, "cleanup dir");
    CHECK(superblock.s_free_blocks_count == free_before && superblock.s_free_inodes_count == inodes_before, "leak after dir test");

    // Multi-block directory: fill until the directory reaches its max size, then
    // the next write fails AND rolls back inode + blocks
    CHECK(wr(1, "d2", NULL, 0) == 0, "mkdir d2");
    uint32_t d2 = find_entry_in_dir(1, "d2", 2);
    int created = 0;
    for (int i = 0; i < 1000; i++) { snprintf(nm, sizeof nm, "file_%03d", i); if (wr(d2, nm, "hello", 5) != 0) break; created++; }
    printf("directory holds %d entries of 8-char names (max %u blocks)\n", created, (unsigned)EXT2_DIR_MAX_BLOCKS);
    CHECK(created > 300, "multi-block directory should hold >300 entries, got %d", created);
    for (int i = 0; i < created; i += 37) { snprintf(nm, sizeof nm, "file_%03d", i); CHECK(find_entry_in_dir(d2, nm, strlen(nm)) != 0, "find %s", nm); }
    struct EXT2DriverRequest ls = { .buf = dst, .name = ".", .name_len = 1, .parent_inode = d2, .buffer_size = EXT2_DIR_MAX_SIZE };
    CHECK(read_directory(&ls) == 0 && ls.buffer_size == EXT2_DIR_MAX_SIZE, "read_directory reports full dir size (%u)", ls.buffer_size);
    uint32_t free_full = superblock.s_free_blocks_count, ino_full = superblock.s_free_inodes_count;
    CHECK(wr(d2, "overflow_name", "data", 4) == -1, "write into full dir must fail");
    CHECK(superblock.s_free_blocks_count == free_full && superblock.s_free_inodes_count == ino_full, "rollback leaked on full dir");
    CHECK(del(1, "d2") == 2, "full dir is not empty");
    for (int i = 0; i < created; i++) { snprintf(nm, sizeof nm, "file_%03d", i); CHECK(del(d2, nm) == 0, "delete %s", nm); }
    CHECK(is_directory_empty(d2), "dir empty after deleting everything");
    CHECK(wr(d2, "again", "x", 1) == 0, "space reused after deletes");
    del(d2, "again");
    CHECK(del(1, "d2") == 0, "delete emptied multi-block dir");
    CHECK(superblock.s_free_blocks_count == free_before && superblock.s_free_inodes_count == inodes_before,
          "leak after multi-block dir test: %u vs %u", superblock.s_free_blocks_count, free_before);

    // rename
    CHECK(wr(1, "ra", NULL, 0) == 0 && wr(1, "rb", NULL, 0) == 0, "mkdir ra rb");
    uint32_t ra = find_entry_in_dir(1, "ra", 2), rb = find_entry_in_dir(1, "rb", 2);
    CHECK(wr(ra, "file", "content", 7) == 0, "file in ra");
    uint32_t file_ino = find_entry_in_dir(ra, "file", 4);
    uint32_t free_r = superblock.s_free_blocks_count;
    CHECK(rename_entry(ra, "file", 4, rb, "moved", 5) == 0, "rename file across dirs");
    CHECK(find_entry_in_dir(ra, "file", 4) == 0 && find_entry_in_dir(rb, "moved", 5) == file_ino, "same inode after rename");
    CHECK(superblock.s_free_blocks_count == free_r, "rename must not copy data");
    CHECK(rename_entry(rb, "moved", 5, rb, "moved", 5) == 2, "rename onto existing name");
    CHECK(rename_entry(rb, "nope", 4, ra, "x", 1) == 1, "rename missing source");
    CHECK(rename_entry(rb, "..", 2, ra, "x", 1) == 3, "rename .. refused");
    CHECK(rename_entry(1, "ra", 2, rb, "ra_in_rb", 8) == 0, "move dir ra into rb");
    CHECK(find_entry_in_dir(ra, "..", 2) == rb, "'..' of moved dir updated");
    CHECK(rename_entry(1, "rb", 2, ra, "loop", 4) == 3, "moving rb below itself (rb/ra_in_rb) refused");
    CHECK(rename_entry(rb, "moved", 5, 1, "moved", 5) == 0, "move file back to root");
    CHECK(del(1, "moved") == 0 && del(rb, "ra_in_rb") == 0 && del(1, "rb") == 0, "cleanup rename");
    CHECK(superblock.s_free_blocks_count == free_before && superblock.s_free_inodes_count == inodes_before, "leak after rename test");

    // Re-mount from disk and verify superblock persisted
    uint32_t f = superblock.s_free_blocks_count;
    memset(&superblock, 0, sizeof superblock);
    initialize_filesystem_ext2();
    CHECK(superblock.s_free_blocks_count == f, "superblock not persisted");

    free(src); free(dst); free(disk);
    printf(fails ? "\n%d FAILURE(S)\n" : "\nALL FS TESTS PASSED\n", fails);
    return fails != 0;
}

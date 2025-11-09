#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
// Header dari OS Anda
#include "header/filesystem/ext2.h"
#include "header/driver/disk.h"


// Global variable untuk simulasi disk
uint8_t *image_storage;
uint8_t *file_buffer;

// Implementasi read/write_blocks untuk host
void read_blocks(void *ptr, uint32_t logical_block_address, uint8_t block_count) {
    for (int i = 0; i < block_count; i++) {
        memcpy(
            (uint8_t*) ptr + BLOCK_SIZE*i, 
            image_storage + BLOCK_SIZE*(logical_block_address+i), 
            BLOCK_SIZE
        );
    }
}

void write_blocks(const void *ptr, uint32_t logical_block_address, uint8_t block_count) {
    for (int i = 0; i < block_count; i++) {
        memcpy(
            image_storage + BLOCK_SIZE*(logical_block_address+i), 
            (uint8_t*) ptr + BLOCK_SIZE*i, 
            BLOCK_SIZE
        );
    }
}

// PERBAIKAN: Fungsi helper untuk mendapatkan nama file dari path
const char* basename(const char* path) {
    const char* s = strrchr(path, '/');
    if (s == NULL) {
        return path; // Tidak ada '/', kembalikan path aslinya
    } else {
        return s + 1; // Kembalikan string setelah '/'
    }
}


int main(int argc, char *argv[]) {
    if (argc < 4) {
        fprintf(stderr, "Penggunaan: ./inserter <file_untuk_dimasukkan> <inode_parent> <disk_image>\n");
        fprintf(stderr, "Contoh: ./inserter bin/shell 1 bin/storage.bin\n");
        exit(1);
    }

    char *file_path = argv[1];
    uint32_t parent_inode = atoi(argv[2]);
    char *image_path = argv[3];

    // Alokasi memori untuk menampung disk image (4MB)
    image_storage = malloc(4 * 1024 * 1024);
    if (image_storage == NULL) {
        fprintf(stderr, "Gagal mengalokasi memori untuk disk image\n");
        exit(1);
    }

    // Alokasi memori untuk menampung file
    file_buffer = malloc(4 * 1024 * 1024); // Asumsi file max 4MB
    if (file_buffer == NULL) {
        fprintf(stderr, "Gagal mengalokasi memori untuk file buffer\n");
        free(image_storage);
        exit(1);
    }

    // Baca disk image
    FILE *f_image = fopen(image_path, "r+b"); // Buka untuk read/write binary
    if (f_image == NULL) {
        fprintf(stderr, "Gagal membuka disk image: %s\n", image_path);
        free(image_storage);
        free(file_buffer);
        exit(1);
    }
    fread(image_storage, 4 * 1024 * 1024, 1, f_image);

    // Baca file yang akan dimasukkan
    FILE *f_target = fopen(file_path, "rb");
    size_t filesize = 0;
    if (f_target == NULL) {
        fprintf(stderr, "Gagal membuka file target: %s\n", file_path);
        free(image_storage);
        free(file_buffer);
        fclose(f_image);
        exit(1);
    }
    
    fseek(f_target, 0, SEEK_END);
    filesize = ftell(f_target);
    fseek(f_target, 0, SEEK_SET);
    fread(file_buffer, filesize, 1, f_target);
    fclose(f_target);

    // PERBAIKAN: Dapatkan nama file saja, bukan seluruh path
    const char* file_name = basename(file_path);
    uint8_t file_name_len = strlen(file_name);

    printf("File Path: '%s'\n", file_path);
    printf("File Name: '%s' (%u bytes), Size: %ld bytes\n", file_name, file_name_len, filesize);
    printf("Parent Inode: %u, Disk: '%s'\n", parent_inode, image_path);

    // Operasi EXT2
    initialize_filesystem_ext2();

    struct EXT2DriverRequest request;
    request.buf = file_buffer;
    request.buffer_size = filesize;
    request.name = (char*)file_name; // Gunakan nama file yang sudah diekstrak
    request.name_len = file_name_len; // Gunakan panjang nama file yang benar
    request.parent_inode = parent_inode;
    
    int8_t retcode = write(&request);
    
    if (retcode == 0)
        puts("Write success");
    else if (retcode == 1)
        puts("Error: File/folder name already exist");
    else if (retcode == 2)
        puts("Error: Invalid parent node index");
    else
        puts("Error: Unknown error");

    // Tulis kembali isi image_storage ke file disk image
    fseek(f_image, 0, SEEK_SET);
    fwrite(image_storage, 4 * 1024 * 1024, 1, f_image);
    fclose(f_image);

    free(image_storage);
    free(file_buffer);

    return 0;
}
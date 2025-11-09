#include <stdint.h>
#include <stddef.h>
#include "header/stdlib/string.h"

void* memset(void *s, int c, size_t n) {
    uint8_t *buf = (uint8_t*) s;
    for (size_t i = 0; i < n; i++)
        buf[i] = (uint8_t) c;
    return s;
}

void* memcpy(void* restrict dest, const void* restrict src, size_t n) {
    uint8_t *dstbuf       = (uint8_t*) dest;
    const uint8_t *srcbuf = (const uint8_t*) src;
    for (size_t i = 0; i < n; i++)
        dstbuf[i] = srcbuf[i];
    return dstbuf;
}

int memcmp(const void *s1, const void *s2, size_t n) {
    const uint8_t *buf1 = (const uint8_t*) s1;
    const uint8_t *buf2 = (const uint8_t*) s2;
    for (size_t i = 0; i < n; i++) {
        if (buf1[i] < buf2[i])
            return -1;
        else if (buf1[i] > buf2[i])
            return 1;
    }

    return 0;
}

void *memmove(void *dest, const void *src, size_t n) {
    uint8_t *dstbuf       = (uint8_t*) dest;
    const uint8_t *srcbuf = (const uint8_t*) src;
    if (dstbuf < srcbuf) {
        for (size_t i = 0; i < n; i++)
            dstbuf[i]   = srcbuf[i];
    } else {
        for (size_t i = n; i != 0; i--)
            dstbuf[i-1] = srcbuf[i-1];
    }

    return dest;
}

char *strcpy(char *dest, const char *src) {
    char *ptr = dest;
    while (*src != '\0') {
        *ptr++ = *src++;
    }
    *ptr = '\0';
    return dest;
}

char *strcat(char *dest, const char *src) {
    char *ptr = dest;
    
    // Cari akhir string dest
    while (*ptr != '\0') {
        ptr++;
    }
    
    // Salin src ke akhir dest
    while (*src != '\0') {
        *ptr++ = *src++;
    }
    *ptr = '\0';
    
    return dest;
}

size_t strlen(const char *str) {
    size_t len = 0;
    while (str[len] != '\0') {
        len++;
    }
    return len;
}

int strcmp(const char *s1, const char *s2) {
    while (*s1 && (*s1 == *s2)) {
        s1++;
        s2++;
    }
    return *(const unsigned char*)s1 - *(const unsigned char*)s2;
}

int strsplit(char *str, char delim, char *argv[]) {
    int argc = 0;
    char *current = str;
    char *token_start = str;

    while (*current != '\0') {
        if (*current == delim) {
            // Temukan delimiter, ganti dengan null-terminator
            *current = '\0';
            if (current != token_start) { // Hindari token kosong jika ada delim ganda
                argv[argc++] = token_start;
            }
            token_start = current + 1;
        }
        current++;
    }

    // Tambahkan token terakhir (setelah delim terakhir atau jika tidak ada delim)
    if (current != token_start) {
        argv[argc++] = token_start;
    }

    return argc;
}
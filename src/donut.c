#include <stdint.h>

/* --- 1. WRAPPER SYSTEM CALL --- */

// Fungsi untuk memanggil interrupt kernel
void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile(
        "int $0x30"
        : // Tidak ada output
        : "a"(eax), "b"(ebx), "c"(ecx), "d"(edx)
        : "memory"
    );
}

// Syscall 4: Read Input (Non-blocking check)
char get_key() {
    char c = 0;
    syscall(4, (uint32_t)&c, 0, 0);
    return c;
}

// Syscall 9: Clear Screen
void clear_screen() {
    syscall(9, 0, 0, 0);
}

// Syscall 15: Put String At (Baris, Kolom)
void puts_at(char* str, int row, int col) {
    // EAX=15, EBX=str, ECX=row, EDX=col
    syscall(15, (uint32_t)str, row, col);
}

// Implementasi manual memset (pengganti <string.h>)
void *memset(void *s, int c, unsigned long n) {
    unsigned char *p = s;
    while (n--)
        *p++ = (unsigned char)c;
    return s;
}

// Implementasi manual memcpy (pengganti <string.h>)
void *memcpy(void *dest, const void *src, unsigned long n) {
    char *d = dest;
    const char *s = src;
    while (n--)
        *d++ = *s++;
    return dest;
}

/* --- 2. LOGIKA DONUT --- */

#define R(mul,shift,x,y) \
  _=x; \
  x -= mul*y>>shift; \
  y += mul*_>>shift; \
  _ = (3145728-x*x-y*y)>>11; \
  x = x*_>>10; \
  y = y*_>>10;

// Buffer ukuran 80x22 (standar terminal)
int8_t b[1760], z[1760];

int main() {
  int sA=1024,cA=0,sB=1024,cB=0,_;
  
  // Bersihkan layar satu kali di awal
  clear_screen();

  // Loop Utama
  for (;;) {
    // 1. Cek Input Keyboard (Fitur Quit)
    char key = get_key();
    if (key == 'q' || key == 'Q') {
        break; // Keluar dari loop jika 'q' ditekan
    }

    // 2. Reset Buffer
    memset(b, 32, 1760);    // isi dengan spasi (32)
    memset(z, 127, 1760);   // reset z-buffer
    int sj=0, cj=1024;
    
    // 3. Kalkulasi Matematika Donut (Kode Asli Anda)
    for (int j = 0; j < 90; j++) {
      int si = 0, ci = 1024;
      for (int i = 0; i < 324; i++) {
        int R1 = 1, R2 = 2048, K2 = 5120*1024;

        int x0 = R1*cj + R2,
            x1 = ci*x0 >> 10,
            x2 = cA*sj >> 10,
            x3 = si*x0 >> 10,
            x4 = R1*x2 - (sA*x3 >> 10),
            x5 = sA*sj >> 10,
            x6 = K2 + R1*1024*x5 + cA*x3,
            x7 = cj*si >> 10,
            x = 40 + 30*(cB*x1 - sB*x4)/x6,
            y = 12 + 15*(cB*x4 + sB*x1)/x6,
            N = (((-cA*x7 - cB*((-sA*x7>>10) + x2) - ci*(cj*sB >> 10)) >> 10) - x5) >> 7;

        int o = x + 80 * y;
        int8_t zz = (x6-K2)>>15;
        // Pastikan koordinat masuk akal (0-80 lebar, 0-22 tinggi)
        if (22 > y && y > 0 && x > 0 && 80 > x && zz < z[o]) {
          z[o] = zz;
          b[o] = ".,-~:;=!*#$@"[N > 0 ? N : 0];
        }
        R(5, 8, ci, si)
      }
      R(9, 7, cj, sj)
    }
    
    // 4. Render ke Layar
    
    for (int row = 0; row < 22; row++) {
        char line_buffer[81]; // 80 char + null terminator
        
        // Salin satu baris dari buffer b ke line_buffer
        memcpy(line_buffer, &b[row * 80], 80);
        line_buffer[80] = '\0'; // Pastikan null-terminated string
        
        // Cetak langsung ke baris 'row' kolom 0
        puts_at(line_buffer, row, 0);
    }
      
    // Update Rotasi
    R(5, 7, cA, sA);
    R(5, 8, cB, sB);
    
    // Syscall 22: sleep ~30 ms per frame (stabil di CPU mana pun, tidak busy-wait)
    syscall(22, 30, 0, 0);
  }
  
  // Bersihkan layar sebelum kembali ke shell
  clear_screen();
  return 0;
}
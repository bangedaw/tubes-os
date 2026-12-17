#include <stdint.h>
#include "header/driver/cmos.h" 

void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile("int $0x30" : : "a"(eax), "b"(ebx), "c"(ecx), "d"(edx) : "memory");
}

int strlen(char *str) {
    int len = 0;
    while (str[len] != 0) len++;
    return len;
}

void puts(char *str, uint8_t color) {
    syscall(6, (uint32_t)str, strlen(str), color);
}

void get_input(char *buf, int max) {
    int i = 0;
    while (i < max - 1) {
        char c = 0;
        syscall(4, (uint32_t)&c, 0, 0);
        if (c == 0) {
            syscall(22, 5, 0, 0); // belum ada input: sleep sebentar, jangan busy-loop
        } else {
            if (c == '\n') break;
            if (c == '\b') {
                if (i > 0) {
                    i--;
                    syscall(5, '\b', 0x07, 0); 
                }
            } else {
                buf[i++] = c;
                syscall(5, c, 0x07, 0); 
            }
        }
    }
    buf[i] = 0;
    syscall(5, '\n', 0x07, 0);
}

unsigned long int next = 1;
int rand(void) {
    next = next * 1103515245 + 12345;
    return (unsigned int)(next / 65536) % 32768;
}

void srand(unsigned int seed) {
    next = seed;
}

int atoi(char *str) {
    int res = 0;
    for (int i = 0; str[i] != '\0'; ++i) {
        if (str[i] >= '0' && str[i] <= '9')
            res = res * 10 + str[i] - '0';
    }
    return res;
}

int main(int argc, char *argv[]) {
    (void)argc; 
    (void)argv;

    struct CMOSMessage time;
    syscall(14, (uint32_t)&time, 0, 0); 
    srand(time.second + time.minute * 60 + time.hour * 3600);

    int target = (rand() % 100) + 1; 
    int guess = 0;
    char buffer[16];
    int attempts = 0;

    puts("\n--- GAME TEBAK ANGKA ---\n", 0x0E); 
    puts("Aku memikirkan angka 1 - 100.\n", 0x07);
    puts("Coba tebak!\n", 0x07);

    while (guess != target) {
        puts("Tebakanmu: ", 0x09); 
        get_input(buffer, 10);

        if (buffer[0] == 'q' && buffer[1] == '\0') {
        puts("\nKeluar dari permainan...\n", 0x0C);
        return 0;   
        }
        
        guess = atoi(buffer);
        attempts++;

        if (guess < target) {
            puts("Terlalu KECIL!\n", 0x0C); 
        } else if (guess > target) {
            puts("Terlalu BESAR!\n", 0x0C); 
        } else {
            puts("\nSELAMAT! Kamu benar!\n", 0x0A); 
            
            puts("Kamu menebak dalam ", 0x07);
            
            char s_att[10];
            int temp = attempts;
            int idx = 0;
            if (temp == 0) s_att[idx++] = '0';
            while (temp > 0) {
                s_att[idx++] = (temp % 10) + '0';
                temp /= 10;
            }
            for(int k=0; k<idx/2; k++) {
                char t = s_att[k]; s_att[k] = s_att[idx-1-k]; s_att[idx-1-k] = t;
            }
            s_att[idx] = 0;
            
            puts(s_att, 0x0E);
            puts(" percobaan.\n", 0x07);
        }
    }

    return 0;
}
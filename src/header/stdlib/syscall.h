#ifndef _SYSCALL_H
#define _SYSCALL_H

#include <stdint.h>

/*
 * System call numbers, shared by the kernel (dispatch table in interrupt.c) and
 * every user program. Calling convention: int 0x30 with
 *   eax = number, ebx / ecx / edx = arguments.
 * Results are written through pointers passed in the arguments.
 */
enum SyscallNumber {
    SYSCALL_READ              = 0,  // ebx = struct EXT2DriverRequest*, ecx = int8_t* result. On success req->buffer_size = file size
    SYSCALL_READ_DIRECTORY    = 1,  // ebx = struct EXT2DriverRequest*, ecx = int8_t* result. On success req->buffer_size = dir size
    SYSCALL_WRITE             = 2,  // ebx = struct EXT2DriverRequest* (buffer_size 0 = mkdir), ecx = int8_t* result
    SYSCALL_DELETE            = 3,  // ebx = struct EXT2DriverRequest*, ecx = int8_t* result
    SYSCALL_GETCHAR           = 4,  // ebx = char* (0 if no key pressed)
    SYSCALL_PUTCHAR           = 5,  // ebx = char, ecx = color
    SYSCALL_PUTS              = 6,  // ebx = char*, ecx = length, edx = color
    SYSCALL_KEYBOARD_ACTIVATE = 7,
    SYSCALL_FIND_ENTRY        = 8,  // ebx = struct EXT2DriverRequest* (parent_inode + name), ecx = uint32_t* inode (0 = not found)
    SYSCALL_CLEAR_SCREEN      = 9,
    SYSCALL_EXIT              = 10,
    SYSCALL_EXEC              = 11, // ebx = struct ProcessCreateRequest*, ecx = int32_t* pid (-1 on failure)
    SYSCALL_PS                = 12, // ebx = struct ProcessInfo[], ecx = max entries
    SYSCALL_KILL              = 13, // ebx = pid, ecx = bool* success
    SYSCALL_GET_TIME          = 14, // ebx = struct CMOSMessage*
    SYSCALL_PUTS_AT           = 15, // ebx = char*, ecx = row, edx = column
    SYSCALL_WAIT              = 16, // ebx = pid
    SYSCALL_BEEP              = 17,
    SYSCALL_SHUTDOWN          = 18,
    SYSCALL_FRAMEBUFFER_WRITE = 19, // ebx = uint8_t[80 * 25 * 2] (char, attribute)
    SYSCALL_TONE              = 20, // ebx = frequency Hz (0 = rest), ecx = duration ms
    SYSCALL_UPTIME_MS         = 21, // ebx = uint32_t*
    SYSCALL_SLEEP_MS          = 22, // ebx = milliseconds
    SYSCALL_RENAME            = 23, // ebx = struct EXT2RenameRequest*, ecx = int8_t* result
    SYSCALL_CURSOR_MOVE       = 24, // ebx = (int32_t) delta, moves the text cursor without erasing
    SYSCALL_COUNT
};

/**
 * Invoke a system call. A single asm statement with register constraints so the
 * compiler cannot clobber the argument registers, plus a "memory" clobber because
 * the kernel writes through the pointers passed as arguments.
 */
static inline void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile("int $0x30" : : "a"(eax), "b"(ebx), "c"(ecx), "d"(edx) : "memory");
}

#endif

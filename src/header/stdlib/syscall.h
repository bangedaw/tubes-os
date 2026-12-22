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
    SYSCALL_GETCHAR           = 4,  // ebx = char* (0 if no key pressed), ecx = flags (GETCHAR_BLOCKING)
    SYSCALL_PUTCHAR           = 5,  // ebx = char, ecx = color
    SYSCALL_PUTS              = 6,  // ebx = char*, ecx = length, edx = color
    SYSCALL_KEYBOARD_ACTIVATE = 7,
    SYSCALL_FIND_ENTRY        = 8,  // ebx = struct EXT2DriverRequest* (parent_inode + name), ecx = uint32_t* inode (0 = not found)
    SYSCALL_CLEAR_SCREEN      = 9,
    SYSCALL_EXIT              = 10, // ebx = exit code
    SYSCALL_EXEC              = 11, // ebx = struct ProcessCreateRequest*, ecx = int32_t* pid (-1 on failure)
    SYSCALL_PS                = 12, // ebx = struct ProcessInfo[], ecx = max entries
    SYSCALL_KILL              = 13, // ebx = pid, ecx = bool* success (exit code 137)
    SYSCALL_GET_TIME          = 14, // ebx = struct CMOSMessage*
    SYSCALL_PUTS_AT           = 15, // ebx = char*, ecx = row, edx = column
    SYSCALL_WAIT              = 16, // ebx = child pid (0 = any child), ecx = struct WaitResult* (may be 0), edx = flags (WAIT_NOHANG)
    SYSCALL_BEEP              = 17,
    SYSCALL_SHUTDOWN          = 18,
    SYSCALL_FRAMEBUFFER_WRITE = 19, // ebx = uint8_t[80 * 25 * 2] (char, attribute)
    SYSCALL_TONE              = 20, // ebx = frequency Hz (0 = rest), ecx = duration ms
    SYSCALL_UPTIME_MS         = 21, // ebx = uint32_t*
    SYSCALL_SLEEP_MS          = 22, // ebx = milliseconds
    SYSCALL_RENAME            = 23, // ebx = struct EXT2RenameRequest*, ecx = int8_t* result
    SYSCALL_CURSOR_MOVE       = 24, // ebx = (int32_t) delta, moves the text cursor without erasing
    SYSCALL_GETPID            = 25, // ebx = uint32_t* pid of the caller
    SYSCALL_SET_FOREGROUND    = 26, // ebx = pid that receives Ctrl+C (0 = none)
    SYSCALL_VIDEO_SET_MODE    = 27, // ebx = VIDEO_MODE_*, ecx = int8_t* result (0 = ok, -1 = not the foreground process / screen taken)
    SYSCALL_VIDEO_BLIT        = 28, // ebx = uint8_t[VIDEO_FRAME_SIZE], one palette index per pixel
    SYSCALL_VIDEO_PALETTE     = 29, // ebx = uint8_t[VIDEO_PALETTE_SIZE], (r, g, b) 0..63 per colour
    SYSCALL_KEYBOARD_RAW      = 30, // ebx = 1 on / 0 off, ecx = int8_t* result (0 = ok, -1 = not the foreground process)
    SYSCALL_KEY_EVENT         = 31, // ebx = uint16_t* next KEY_EVENT_* value (0 = none), needs KEYBOARD_RAW
    SYSCALL_SPEAKER_SET       = 32, // ebx = frequency Hz (0 = silence). Returns at once, the tone keeps playing
    SYSCALL_PAGE_ALLOC        = 33, // ebx = uint32_t* address of 4 MiB of zeroed memory (0 = none left)
    SYSCALL_MOUSE_READ        = 34, // ebx = struct MouseState*, movement since the last call. Needs KEYBOARD_RAW, otherwise 0
    SYSCALL_COUNT
};

// SYSCALL_MOUSE_READ result
struct MouseState {
    int32_t  dx;      // right = positive
    int32_t  dy;      // down = positive
    uint32_t buttons; // bit 0 left, bit 1 right, bit 2 middle
};

/*
 * SYSCALL_KEY_EVENT value: bits 0-6 = scancode (set 1), bit 7 = extended key (0xE0
 * prefix, e.g. the arrow keys), bit 8 = 1 pressed / 0 released. Holding a key repeats
 * the "pressed" event. KEY_EVENT_OVERFLOW: events were lost, assume all keys are up.
 */
#define KEY_EVENT_CODE_MASK 0x00FF
#define KEY_EVENT_PRESSED   0x0100
#define KEY_EVENT_OVERFLOW  0xFFFF

// SYSCALL_VIDEO_SET_MODE modes. The text console returns automatically when the process exits
#define VIDEO_MODE_TEXT     0
#define VIDEO_MODE_GRAPHICS 1 // 320x200, 256 colours

#define VIDEO_WIDTH        320
#define VIDEO_HEIGHT       200
#define VIDEO_FRAME_SIZE   (VIDEO_WIDTH * VIDEO_HEIGHT)
#define VIDEO_PALETTE_SIZE (256 * 3)

// SYSCALL_GETCHAR flags
#define GETCHAR_BLOCKING 0x1 // sleep until a key is pressed instead of returning 0

// SYSCALL_WAIT flags
#define WAIT_NOHANG 0x1 // do not block: result pid 0 if no child has exited yet

// SYSCALL_WAIT result
struct WaitResult {
    int32_t pid;       // reaped child, 0 = none exited yet (WAIT_NOHANG), -1 = no such child
    int32_t exit_code; // 0..255 from exit(), 130 Ctrl+C, 137 killed, 139 crashed
};

// SYSCALL_PS entry. state: 0 READY, 1 RUNNING, 2 BLOCKED, 4 ZOMBIE
struct ProcessInfo {
    uint32_t pid;
    uint32_t parent_pid;
    char     name[32];
    uint32_t state;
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

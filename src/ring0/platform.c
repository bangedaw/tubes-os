/* The only file of RING 0 that talks to tapOS. */
#include "game.h"
#include "header/stdlib/syscall.h"
#include "header/filesystem/ext2.h"

#define ROOT_INODE    1
#define PACK_MAX_SIZE (4u * 1024 * 1024) // one extra page
#define CATCH_UP_MAX  4                  // logic steps per frame, more than that is dropped

// gcc -O2 may emit calls to these
void *memset(void *dest, int value, size_t count) {
    void *out = dest;
    __asm__ volatile("cld; rep stosb" : "+D"(out), "+c"(count) : "a"(value) : "memory");
    return dest;
}

void *memcpy(void *restrict dest, const void *restrict src, size_t count) {
    void *out = dest;
    __asm__ volatile("cld; rep movsb" : "+D"(out), "+S"(src), "+c"(count) : : "memory");
    return dest;
}

static uint8_t frame[VIDEO_FRAME_SIZE];
static uint8_t palette[VIDEO_PALETTE_SIZE];
static struct Input input;

static uint32_t uptime(void) {
    uint32_t ms = 0;
    syscall(SYSCALL_UPTIME_MS, (uint32_t) &ms, 0, 0);
    return ms;
}

static void print(const char *text) {
    uint32_t length = 0;
    while (text[length] != '\0') length++;
    syscall(SYSCALL_PUTS, (uint32_t) text, length, 0x0C);
}

static int fail(const char *reason) {
    print("ring0: ");
    print(reason);
    print("\n");
    return 1;
}

static struct EXT2DriverRequest file_request(char *name, void *buffer, uint32_t size) {
    uint8_t length = 0;
    while (name[length] != '\0') length++;
    return (struct EXT2DriverRequest) {
        .buf = buffer, .name = name, .name_len = length, .parent_inode = ROOT_INODE, .buffer_size = size,
    };
}

/** @return file size, 0 if it cannot be read */
static uint32_t read_file(char *name, void *buffer, uint32_t capacity) {
    struct EXT2DriverRequest request = file_request(name, buffer, capacity);
    int8_t result = -1;
    syscall(SYSCALL_READ, (uint32_t) &request, (uint32_t) &result, 0);
    return result == 0 ? request.buffer_size : 0;
}

static void write_file(char *name, void *buffer, uint32_t size) {
    struct EXT2DriverRequest request = file_request(name, buffer, size);
    int8_t result;
    syscall(SYSCALL_DELETE, (uint32_t) &request, (uint32_t) &result, 0); // files cannot be overwritten
    request = file_request(name, buffer, size);
    syscall(SYSCALL_WRITE, (uint32_t) &request, (uint32_t) &result, 0);
}

/** Take over an exclusive device. The shell makes us the foreground process just after exec: retry a little */
static bool acquire(uint32_t number, uint32_t mode) {
    for (int i = 0; i < 20; i++) {
        int8_t result = -1;
        syscall(number, mode, (uint32_t) &result, 0);
        if (result == 0) return true;
        syscall(SYSCALL_SLEEP_MS, 25, 0, 0);
    }
    return false;
}

static void read_input(void) {
    uint16_t event = 0;
    while (syscall(SYSCALL_KEY_EVENT, (uint32_t) &event, 0, 0), event != 0) {
        if (event == KEY_EVENT_OVERFLOW) {
            memset(input.down, 0, sizeof(input.down));
            continue;
        }
        uint8_t code = event & KEY_EVENT_CODE_MASK;
        bool pressed = (event & KEY_EVENT_PRESSED) != 0;
        if (pressed && !input.down[code]) input.hit[code] = 1; // ignore keyboard auto-repeat
        input.down[code] = pressed;
    }

    struct MouseState mouse = {0};
    syscall(SYSCALL_MOUSE_READ, (uint32_t) &mouse, 0, 0);
    input.mouse_dx = mouse.dx;
    input.mouse_fire = mouse.buttons & 1;
}

int main(int argc, char **argv) {
    uint32_t pack = 0;
    syscall(SYSCALL_PAGE_ALLOC, (uint32_t) &pack, 0, 0);
    if (pack == 0) return fail("not enough memory");
    char pack_name[] = "ring0.dat", save_name[] = "ring0.sav";
    uint32_t pack_size = read_file(pack_name, (void*) pack, PACK_MAX_SIZE);
    if (pack_size == 0) return fail("cannot read /ring0.dat");
    const char *error = assets_open((const uint8_t*) pack, pack_size);
    if (error != NULL) return fail(error);

    static uint8_t save[SAVE_SIZE];
    game_init(save, read_file(save_name, save, sizeof(save)));
    if (argc > 1 && argv[1][0] >= '1' && argv[1][0] <= '0' + LEVEL_COUNT && argv[1][1] == '\0') {
        player_reset(); // "ring0 2" starts at level 2 without touching the save file
        if (!game_start_level(argv[1][0] - '1')) return fail("damaged level");
    }

    if (!acquire(SYSCALL_KEYBOARD_RAW, 1) || !acquire(SYSCALL_VIDEO_SET_MODE, VIDEO_MODE_GRAPHICS)) {
        return fail("must run in the foreground");
    }

    struct MouseState discard; // whatever was moved before the game started
    syscall(SYSCALL_MOUSE_READ, (uint32_t) &discard, 0, 0);

    // The logic runs at a fixed 40 steps per second, drawing as often as there is time for it
    uint32_t next_tick = uptime();
    int tone = 0;
    while (!game.quit) {
        int steps = 0;
        while ((int32_t) (uptime() - next_tick) >= 0) {
            if (++steps > CATCH_UP_MAX) {
                next_tick = uptime() + TICK_MS; // too slow: run in slow motion rather than skip ahead
                break;
            }
            next_tick += TICK_MS;
            read_input();
            game_tick(&input);
            int frequency = sound_tick();
            if (frequency != tone) syscall(SYSCALL_SPEAKER_SET, frequency, 0, 0);
            tone = frequency;
            if (game.save_dirty) {
                write_file(save_name, game.save, SAVE_SIZE);
                game.save_dirty = false;
                next_tick = uptime() + TICK_MS;
            }
        }
        if (steps > 0) {
            if (game_palette(palette)) syscall(SYSCALL_VIDEO_PALETTE, (uint32_t) palette, 0, 0);
            game_draw(frame);
            syscall(SYSCALL_VIDEO_BLIT, (uint32_t) frame, 0, 0);
        }
        int32_t wait = (int32_t) (next_tick - uptime());
        if (wait > 0 && wait <= TICK_MS) syscall(SYSCALL_SLEEP_MS, wait, 0, 0);
    }
    return 0; // the kernel gives back the screen, the keyboard and the speaker
}

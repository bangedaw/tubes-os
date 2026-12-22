#include "header/driver/video.h"
#include "header/driver/framebuffer.h"
#include "header/cpu/portio.h"

/* VGA register ports */
#define VGA_MISC_WRITE   0x3C2
#define VGA_SEQ_INDEX    0x3C4
#define VGA_SEQ_DATA     0x3C5
#define VGA_DAC_READ     0x3C7
#define VGA_DAC_WRITE    0x3C8
#define VGA_DAC_DATA     0x3C9
#define VGA_GC_INDEX     0x3CE
#define VGA_GC_DATA      0x3CF
#define VGA_CRTC_INDEX   0x3D4
#define VGA_CRTC_DATA    0x3D5
#define VGA_AC_WRITE     0x3C0
#define VGA_STATUS       0x3DA

#define VGA_SEQ_COUNT  5
#define VGA_CRTC_COUNT 25
#define VGA_GC_COUNT   9
#define VGA_AC_COUNT   21

#define FONT_GLYPH_COUNT  256
#define FONT_GLYPH_STRIDE 32 // the VGA reserves 32 bytes per glyph
#define FONT_SIZE         (FONT_GLYPH_COUNT * FONT_GLYPH_STRIDE)

struct VGAMode {
    uint8_t misc;
    uint8_t seq[VGA_SEQ_COUNT];
    uint8_t crtc[VGA_CRTC_COUNT];
    uint8_t gc[VGA_GC_COUNT];
    uint8_t ac[VGA_AC_COUNT];
};

// Standard VGA timings: 80x25 text, 9x16 font (BIOS mode 03h)
static const struct VGAMode mode_text = {
    .misc = 0x67,
    .seq  = {0x03, 0x00, 0x03, 0x00, 0x02},
    .crtc = {0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F, 0x00, 0x4F, 0x0D, 0x0E, 0x00,
             0x00, 0x00, 0x00, 0x9C, 0x8E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3, 0xFF},
    .gc   = {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x00, 0xFF},
    .ac   = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3A, 0x3B, 0x3C,
             0x3D, 0x3E, 0x3F, 0x0C, 0x00, 0x0F, 0x08, 0x00},
};

// Standard VGA timings: 320x200, 256 colours, linear (BIOS mode 13h)
static const struct VGAMode mode_graphics = {
    .misc = 0x63,
    .seq  = {0x03, 0x01, 0x0F, 0x00, 0x0E},
    .crtc = {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x41, 0x00, 0x00, 0x00,
             0x00, 0x00, 0x00, 0x9C, 0x8E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3, 0xFF},
    .gc   = {0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF},
    .ac   = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C,
             0x0D, 0x0E, 0x0F, 0x41, 0x00, 0x0F, 0x00, 0x00},
};

// Graphics mode overwrites both the text font (VGA plane 2) and the colour palette
static uint8_t saved_font[FONT_SIZE];
static uint8_t saved_palette[VIDEO_PALETTE_SIZE];

static bool     graphics_active = false;
static uint32_t owner_pid = 0;

static void copy_dwords(volatile void *dest, const volatile void *src, uint32_t count) {
    __asm__ volatile("cld; rep movsl" : "+D"(dest), "+S"(src), "+c"(count) : : "memory");
}

static void fill_dwords(volatile void *dest, uint32_t value, uint32_t count) {
    __asm__ volatile("cld; rep stosl" : "+D"(dest), "+c"(count) : "a"(value) : "memory");
}

static void write_indexed(uint16_t index_port, uint8_t index, uint8_t value) {
    out(index_port, index);
    out(index_port + 1, value);
}

static void write_mode(const struct VGAMode *mode) {
    out(VGA_MISC_WRITE, mode->misc);

    write_indexed(VGA_SEQ_INDEX, 0, 0x01); // hold the sequencer in reset while timings change
    for (uint8_t i = 1; i < VGA_SEQ_COUNT; i++) write_indexed(VGA_SEQ_INDEX, i, mode->seq[i]);
    write_indexed(VGA_SEQ_INDEX, 0, mode->seq[0]);

    // CRTC registers 0-7 are write protected by bit 7 of register 0x11
    out(VGA_CRTC_INDEX, 0x11);
    out(VGA_CRTC_DATA, in(VGA_CRTC_DATA) & 0x7F);
    for (uint8_t i = 0; i < VGA_CRTC_COUNT; i++) write_indexed(VGA_CRTC_INDEX, i, mode->crtc[i]);

    for (uint8_t i = 0; i < VGA_GC_COUNT; i++) write_indexed(VGA_GC_INDEX, i, mode->gc[i]);

    // Index and data share one port; reading the status register resets the flip-flop
    (void) in(VGA_STATUS);
    for (uint8_t i = 0; i < VGA_AC_COUNT; i++) {
        out(VGA_AC_WRITE, i);
        out(VGA_AC_WRITE, mode->ac[i]);
    }
    (void) in(VGA_STATUS);
    out(VGA_AC_WRITE, 0x20); // give the palette back to the display
}

/** Expose plane 2 (the font) as plain bytes at 0xA0000. Undone by the next write_mode(). */
static void map_font_plane(void) {
    write_indexed(VGA_SEQ_INDEX, 2, 0x04); // write only plane 2
    write_indexed(VGA_SEQ_INDEX, 4, 0x06); // sequential addressing
    write_indexed(VGA_GC_INDEX, 4, 0x02);  // read plane 2
    write_indexed(VGA_GC_INDEX, 5, 0x00);  // no odd/even
    write_indexed(VGA_GC_INDEX, 6, 0x04);  // 64 KiB window at 0xA0000
}

static void read_palette(uint8_t *palette) {
    out(VGA_DAC_READ, 0);
    for (uint32_t i = 0; i < VIDEO_PALETTE_SIZE; i++) palette[i] = in(VGA_DAC_DATA);
}

void video_set_palette(const uint8_t *palette) {
    out(VGA_DAC_WRITE, 0);
    for (uint32_t i = 0; i < VIDEO_PALETTE_SIZE; i++) out(VGA_DAC_DATA, palette[i] & 0x3F);
}

bool video_is_graphics(void) {
    return graphics_active;
}

bool video_owned_by(uint32_t pid) {
    return graphics_active && owner_pid == pid;
}

bool video_acquire(uint32_t pid) {
    if (graphics_active) return owner_pid == pid;

    read_palette(saved_palette);
    map_font_plane();
    copy_dwords(saved_font, VIDEO_MEMORY_OFFSET, FONT_SIZE / 4);

    graphics_active = true;
    owner_pid = pid;
    write_mode(&mode_graphics);
    fill_dwords(VIDEO_MEMORY_OFFSET, 0, VIDEO_FRAME_SIZE / 4);
    return true;
}

void video_force_text(void) {
    if (!graphics_active) return;

    write_mode(&mode_text);
    map_font_plane();
    copy_dwords(VIDEO_MEMORY_OFFSET, saved_font, FONT_SIZE / 4);
    write_mode(&mode_text); // back to odd/even text addressing at 0xB8000
    video_set_palette(saved_palette);

    graphics_active = false;
    owner_pid = 0;
    framebuffer_restore();
}

void video_release(uint32_t pid) {
    if (video_owned_by(pid)) video_force_text();
}

void video_blit(const uint8_t *frame) {
    copy_dwords(VIDEO_MEMORY_OFFSET, frame, VIDEO_FRAME_SIZE / 4);
}

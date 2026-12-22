#include "game.h"

/* Status bar, texts, map and menu screens. */

// Self-lit palette entries, see tools/ring0/draw.py
enum { C_WHITE = 248, C_RED, C_TEAL, C_AMBER, C_PURPLE, C_GREEN, C_BLUE, C_DARK };
#define RAMP(ramp, shade) ((ramp) * 16 + (shade))
enum { GRAY = 0, TEAL = 1, STEEL = 7, SLATE = 10 };

static void rect(uint8_t *frame, int x, int y, int w, int h, uint8_t colour) {
    for (int row = y < 0 ? 0 : y; row < y + h && row < SCREEN_H; row++) {
        for (int col = x < 0 ? 0 : x; col < x + w && col < SCREEN_W; col++) frame[row * SCREEN_W + col] = colour;
    }
}

static void darken(uint8_t *frame, int y0, int y1, int level) {
    const uint8_t *shade = assets.colormap + level * 256;
    for (int i = y0 * SCREEN_W; i < y1 * SCREEN_W; i++) {
        uint8_t pixel = frame[i];
        frame[i] = pixel >= 240 ? RAMP(SLATE, 3) : shade[pixel]; // lights go out as well
    }
}

int hud_text_width(const char *text, int scale) {
    int length = 0;
    while (text[length] != '\0') length++;
    return length > 0 ? (length * 6 - 1) * scale : 0;
}

void hud_text(uint8_t *frame, int x, int y, const char *text, uint8_t colour, int scale) {
    for (; *text != '\0'; text++, x += 6 * scale) {
        int glyph = (uint8_t) *text - 32;
        if (glyph <= 0 || glyph >= 96) continue;
        for (int row = 0; row < 7; row++) {
            uint8_t bits = assets.font[glyph * 7 + row];
            for (int col = 0; col < 5; col++) {
                if (bits & (16 >> col)) rect(frame, x + col * scale, y + row * scale, scale, scale, colour);
            }
        }
    }
}

static void centred(uint8_t *frame, int y, const char *text, uint8_t colour, int scale) {
    int x = (SCREEN_W - hud_text_width(text, scale)) / 2;
    hud_text(frame, x + scale, y + scale, text, RAMP(SLATE, 1), scale); // shadow
    hud_text(frame, x, y, text, colour, scale);
}

static char *write_number(char *out, int value) {
    char digits[12];
    int count = 0;
    if (value < 0) {
        *out++ = '-';
        value = -value;
    }
    do {
        digits[count++] = '0' + value % 10;
        value /= 10;
    } while (value > 0);
    while (count > 0) *out++ = digits[--count];
    *out = '\0';
    return out;
}

static char *write_text(char *out, const char *text) {
    while (*text != '\0') *out++ = *text++;
    *out = '\0';
    return out;
}

void hud_number(uint8_t *frame, int x, int y, int value, uint8_t colour, int scale) {
    char text[12];
    write_number(text, value);
    hud_text(frame, x, y, text, colour, scale);
}

/* ================================== status bar ================================= */

static void gauge(uint8_t *frame, int x, const char *label, int value, uint8_t colour) {
    hud_text(frame, x, VIEW_H + 5, label, RAMP(STEEL, 9), 1);
    hud_number(frame, x, VIEW_H + 14, value, colour, 2);
}

void hud_draw(uint8_t *frame) {
    rect(frame, 0, VIEW_H, SCREEN_W, SCREEN_H - VIEW_H, RAMP(SLATE, 4));
    rect(frame, 0, VIEW_H, SCREEN_W, 1, RAMP(STEEL, 9));
    rect(frame, 0, VIEW_H + 1, SCREEN_W, 1, RAMP(STEEL, 4));
    static const int16_t dividers[] = {56, 112, 176, 248};
    for (int i = 0; i < 4; i++) rect(frame, dividers[i], VIEW_H + 4, 1, 24, RAMP(STEEL, 5));

    gauge(frame, 8, "RAM", player.ram, player.ram > 50 ? C_GREEN : player.ram > 25 ? C_AMBER : C_RED);
    gauge(frame, 64, "CACHE", player.cache, C_BLUE);
    gauge(frame, 120, "CYCLE", player.cycles, player.cycles > 10 ? C_AMBER : C_RED);

    static const char *const names[W_COUNT] = {"POKE", "INTERRUPT", "BURST"};
    hud_text(frame, 184, VIEW_H + 5, names[player.weapon], RAMP(STEEL, 13), 1);
    for (int i = 0; i < W_COUNT; i++) {
        bool owned = player.weapons & (1 << i);
        uint8_t colour = !owned ? RAMP(SLATE, 7) : i == player.weapon ? C_TEAL : RAMP(STEEL, 9);
        hud_number(frame, 184 + i * 12, VIEW_H + 18, i + 1, colour, 1);
    }

    static const char *const letters[3] = {"R", "W", "X"};
    static const uint8_t colours[3] = {C_RED, C_AMBER, C_BLUE};
    hud_text(frame, 256, VIEW_H + 5, "IZIN", RAMP(STEEL, 9), 1);
    for (int i = 0; i < 3; i++) {
        bool owned = player.keys & (1 << i);
        hud_text(frame, 256 + i * 18, VIEW_H + 14, owned ? letters[i] : "-", owned ? colours[i] : RAMP(SLATE, 8), 2);
    }

    // Crosshair with the "Tahan Posisi" charge around it
    int x = SCREEN_W / 2, y = VIEW_H / 2;
    bool charged = player.hold >= HOLD_TICKS;
    uint8_t colour = charged ? C_TEAL : RAMP(STEEL, 12);
    int gap = charged ? 3 : 8 - player.hold * 5 / HOLD_TICKS;
    rect(frame, x - gap - 3, y, 3, 1, colour);
    rect(frame, x + gap + 1, y, 3, 1, colour);
    rect(frame, x, y - gap - 3, 1, 3, colour);
    rect(frame, x, y + gap + 1, 1, 3, colour);
    if (charged) hud_text(frame, x - 23, y - 24, "TAHAN X3", C_TEAL, 1);

    if (game.message_ticks > 0) centred(frame, 8, game.message, C_WHITE, 1);
    if (game.screen_ticks < 90 && game.screen == SCREEN_PLAY && world.ticks < 90) {
        centred(frame, 40, world.name, C_TEAL, 3);
        char text[16];
        write_number(write_text(text, "RING "), world.ring);
        centred(frame, 66, text, RAMP(STEEL, 12), 1);
    }
}

void hud_map(uint8_t *frame) {
    int size = 5;
    int left = (SCREEN_W - world.w * size) / 2, top = (VIEW_H - world.h * size) / 2;
    darken(frame, 0, VIEW_H, 20);
    for (int y = 0; y < world.h; y++) {
        for (int x = 0; x < world.w; x++) {
            int cell = CELL(x, y);
            if (!world.seen[cell]) continue;
            uint8_t colour = RAMP(STEEL, 8);
            if (world.door_at[cell] != 0) {
                static const uint8_t locks[4] = {C_TEAL, C_RED, C_AMBER, C_BLUE};
                colour = locks[world.doors[world.door_at[cell] - 1].lock];
            } else if (world.wall[cell] == TEX_EXIT + 1) colour = C_GREEN;
            rect(frame, left + x * size, top + y * size, size - 1, size - 1, colour);
        }
    }
    int px = left + ((player.x * size) >> 16), py = top + ((player.y * size) >> 16);
    for (int i = 0; i < 6; i++) {
        rect(frame, px + ((fx_cos(player.angle) * i) >> 16), py + ((fx_sin(player.angle) * i) >> 16), 1, 1, C_WHITE);
    }
    rect(frame, px - 1, py - 1, 3, 3, C_WHITE);
}

/* ==================================== menus =================================== */

static void menu(uint8_t *frame, int y, const char *const *entries, int count) {
    for (int i = 0; i < count; i++, y += 14) {
        bool selected = i == game.menu;
        centred(frame, y, entries[i], selected ? C_WHITE : RAMP(STEEL, 9), 1);
        if (!selected) continue;
        int half = hud_text_width(entries[i], 1) / 2;
        hud_text(frame, SCREEN_W / 2 - half - 14, y, ">", C_TEAL, 1);
        hud_text(frame, SCREEN_W / 2 + half + 9, y, "<", C_TEAL, 1);
    }
}

static void statistics(uint8_t *frame, int y) {
    char text[32], *end;
    end = write_number(write_text(text, "PROSES DIHENTIKAN  "), world.kills);
    write_number(write_text(end, "/"), world.enemies);
    centred(frame, y, text, RAMP(STEEL, 13), 1);
    end = write_number(write_text(text, "BARANG DIAMBIL  "), world.items_taken);
    write_number(write_text(end, "/"), world.items);
    centred(frame, y + 14, text, RAMP(STEEL, 13), 1);
    int seconds = world.ticks / TICKS_PER_SECOND;
    end = write_text(write_number(write_text(text, "WAKTU  "), seconds / 60), seconds % 60 < 10 ? ":0" : ":");
    write_number(end, seconds % 60);
    centred(frame, y + 28, text, RAMP(STEEL, 13), 1);
}

void hud_screens(uint8_t *frame) {
    static const char *const difficulties[3] = {"PRIORITAS: MUDAH", "PRIORITAS: NORMAL", "PRIORITAS: REALTIME"};
    static const char *const pause_entries[] = {"LANJUTKAN", "ULANGI LEVEL", "KE MENU UTAMA"};
    bool blink = game.screen_ticks / 20 % 2 == 0;

    switch (game.screen) {
        case SCREEN_TITLE: {
            darken(frame, 0, SCREEN_H, 17);
            centred(frame, 26, "RING 0", C_TEAL, 6);
            centred(frame, 74, "TAHAN POSISI", C_AMBER, 2);
            const char *entries[] = {"MULAI", game.has_save ? "LANJUTKAN" : "LANJUTKAN (KOSONG)",
                                     difficulties[game.difficulty], "PETUNJUK", "KELUAR"};
            menu(frame, 104, entries, 5);
            centred(frame, 186, "PANAH: PILIH   ENTER: OK", RAMP(STEEL, 7), 1);
            break;
        }
        case SCREEN_HELP: {
            darken(frame, 0, SCREEN_H, 22);
            centred(frame, 10, "PETUNJUK", C_TEAL, 2);
            static const char *const lines[][2] = {
                {"W A S D", "BERGERAK"}, {"PANAH / MOUSE", "BERPUTAR"}, {"SPASI / KLIK", "MENEMBAK"},
                {"E", "BUKA PINTU, PAKAI TOMBOL"}, {"1 2 3", "GANTI ALAT"}, {"TAB", "PETA"},
                {"M", "MUSIK"}, {"ESC", "JEDA"},
            };
            for (int i = 0; i < 8; i++) {
                hud_text(frame, 40, 36 + i * 12, lines[i][0], C_AMBER, 1);
                hud_text(frame, 140, 36 + i * 12, lines[i][1], RAMP(STEEL, 13), 1);
            }
            centred(frame, 140, "TAHAN POSISI", C_TEAL, 1);
            centred(frame, 152, "DIAM 1.5 DETIK: TEMBAKAN BERIKUTNYA X3", C_WHITE, 1);
            if (blink) centred(frame, 180, "TEKAN ENTER", RAMP(STEEL, 9), 1);
            break;
        }
        case SCREEN_PAUSE:
            darken(frame, 0, VIEW_H, 18);
            centred(frame, 36, "JEDA", C_TEAL, 3);
            menu(frame, 80, pause_entries, 3);
            break;
        case SCREEN_DEAD:
            centred(frame, 48, "PROSES DIHENTIKAN", C_RED, 2);
            centred(frame, 72, "KODE KELUAR 137", RAMP(STEEL, 13), 1);
            if (blink && game.screen_ticks > 30) centred(frame, 100, "ENTER: ULANGI LEVEL", C_WHITE, 1);
            break;
        case SCREEN_DONE:
            darken(frame, 0, SCREEN_H, 20);
            centred(frame, 30, world.name, C_TEAL, 2);
            centred(frame, 52, "RING DITEMBUS", C_AMBER, 1);
            statistics(frame, 80);
            if (blink && game.screen_ticks > 20) centred(frame, 150, "ENTER: TURUN KE RING BERIKUTNYA", C_WHITE, 1);
            break;
        case SCREEN_WIN:
            darken(frame, 0, SCREEN_H, 22);
            centred(frame, 22, "RING 0 AMAN", C_TEAL, 3);
            centred(frame, 54, "THE BLOATWARE SUDAH DIHAPUS.", RAMP(STEEL, 13), 1);
            centred(frame, 66, "MEMORI KEMBALI MILIK SEMUA PROSES.", RAMP(STEEL, 13), 1);
            centred(frame, 78, "TAPOS TETAP DI POSISINYA.", RAMP(STEEL, 13), 1);
            statistics(frame, 104);
            if (blink && game.screen_ticks > 20) centred(frame, 170, "ENTER: MENU UTAMA", C_WHITE, 1);
            break;
        default:
            break;
    }
}

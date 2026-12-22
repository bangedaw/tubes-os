#include "game.h"

struct Game game;

#define TITLE_TRACK LEVEL_COUNT

int game_random(int limit) { // xorshift32
    game.random ^= game.random << 13;
    game.random ^= game.random >> 17;
    game.random ^= game.random << 5;
    return (int) (game.random % (uint32_t) limit);
}

void game_message(const char *text) {
    int i = 0;
    for (; text[i] != '\0' && i < (int) sizeof(game.message) - 1; i++) game.message[i] = text[i];
    game.message[i] = '\0';
    game.message_ticks = 2 * TICKS_PER_SECOND;
}

static void show(enum Screen screen) {
    game.screen = screen;
    game.screen_ticks = 0;
    game.menu = 0;
}

/* =================================== progress ================================== */

/* Save: "R0S1", level, difficulty, ram, cache, cycles, weapons, checksum (2 bytes) */
static uint16_t checksum(const uint8_t *data, int size) {
    uint16_t sum = 0x5A5A;
    for (int i = 0; i < size; i++) sum = (uint16_t) ((sum << 3 | sum >> 13) ^ data[i]);
    return sum;
}

static void save_progress(void) {
    static const char magic[] = "R0S1";
    memcpy(game.save, magic, 4);
    game.save[4] = game.level;
    game.save[5] = game.difficulty;
    game.save[6] = player.ram;
    game.save[7] = player.cache;
    game.save[8] = player.cycles;
    game.save[9] = player.weapons;
    uint16_t sum = checksum(game.save, 10);
    game.save[10] = sum & 0xFF;
    game.save[11] = sum >> 8;
    game.has_save = true;
    game.save_dirty = true;
}

static bool save_valid(const uint8_t *save, uint32_t size) {
    if (size != SAVE_SIZE || save[0] != 'R' || save[1] != '0' || save[2] != 'S' || save[3] != '1') return false;
    if ((save[10] | save[11] << 8) != checksum(save, 10)) return false;
    return save[4] < LEVEL_COUNT && save[5] <= 2 && save[6] >= 1 && save[6] <= 100 && save[7] <= 100 &&
           save[8] <= 200 && (save[9] & ~((1 << W_COUNT) - 1)) == 0 && (save[9] & 1);
}

/** Restore the state in which the current level was entered */
static void load_progress(void) {
    player_reset();
    game.difficulty = game.save[5];
    player.ram = game.save[6];
    player.cache = game.save[7];
    player.cycles = game.save[8];
    player.weapons = game.save[9];
    player.weapon = (player.weapons & (1 << W_INTERRUPT)) ? W_INTERRUPT : W_POKE;
    game_start_level(game.save[4]);
}

bool game_start_level(int level) {
    if (level < 0 || level >= LEVEL_COUNT || !world_load(assets.maps[level], assets.map_sizes[level])) return false;
    game.level = level;
    game.show_map = false;
    game.message_ticks = 0;
    player_enter_level();
    sound_music(level);
    show(SCREEN_PLAY);
    return true;
}

static void open_title(void) {
    // The first level turns slowly behind the menu
    world_load(assets.maps[0], assets.map_sizes[0]);
    player_reset();
    player_enter_level();
    player.x = 12 << 16;
    player.y = 3 << 16;
    sound_music(TITLE_TRACK);
    show(SCREEN_TITLE);
}

void game_init(const uint8_t *save, uint32_t save_size) {
    memset(&game, 0, sizeof(game));
    game.random = 0x7A905;
    game.difficulty = 1;
    if (save != NULL && save_valid(save, save_size)) {
        memcpy(game.save, save, SAVE_SIZE);
        game.has_save = true;
    }
    open_title();
}

/* ==================================== screens =================================== */

static bool menu_input(const struct Input *input, int count) {
    if (input->hit[KEY_UP] || input->hit[KEY_W]) game.menu = (game.menu + count - 1) % count;
    else if (input->hit[KEY_DOWN] || input->hit[KEY_S]) game.menu = (game.menu + 1) % count;
    else return input->hit[KEY_ENTER] || input->hit[KEY_SPACE];
    sound_play(SND_STEP_MENU);
    return false;
}

static void tick_title(const struct Input *input) {
    player.angle = (player.angle + 3) & (ANGLE_FULL - 1);
    if (game.menu == 2 && (input->hit[KEY_LEFT] || input->hit[KEY_RIGHT])) {
        game.difficulty = (game.difficulty + (input->hit[KEY_LEFT] ? 2 : 1)) % 3;
        sound_play(SND_STEP_MENU);
        return;
    }
    if (!menu_input(input, 5)) return;
    sound_play(SND_ITEM);
    switch (game.menu) {
        case 0:
            player_reset();
            game.total_ticks = 0;
            game.level = 0;
            save_progress();
            game_start_level(0);
            break;
        case 1:
            if (game.has_save) load_progress();
            else sound_play(SND_LOCKED);
            break;
        case 2: game.difficulty = (game.difficulty + 1) % 3; break;
        case 3: show(SCREEN_HELP); break;
        default: game.quit = true; break;
    }
}

static void tick_play(const struct Input *input) {
    if (input->hit[KEY_ESC]) {
        show(SCREEN_PAUSE);
        return;
    }
    if (input->hit[KEY_TAB]) game.show_map = !game.show_map;
    if (world.ticks == 100 && game.level == 0) game_message("DIAM SEJENAK UNTUK MENGISI TEMBAKAN");

    struct Controls controls = {
        .forward = input->down[KEY_W] || input->down[KEY_UP],
        .back = input->down[KEY_S] || input->down[KEY_DOWN],
        .left = input->down[KEY_A],
        .right = input->down[KEY_D],
        .turn_left = input->down[KEY_LEFT],
        .turn_right = input->down[KEY_RIGHT],
        .fire = input->down[KEY_SPACE] || input->hit[KEY_SPACE] || input->mouse_fire,
        .use = input->hit[KEY_E],
        .mouse_turn = input->mouse_dx * 3,
    };
    for (int i = 0; i < W_COUNT; i++) {
        if (input->hit[KEY_1 + i]) controls.weapon = i + 1;
    }

    bool finished = player_tick(&controls);
    actors_tick();
    world_tick();
    game.total_ticks++;
    if (player.ram <= 0) {
        show(SCREEN_DEAD);
    } else if (finished) {
        sound_play(SND_WIN);
        if (game.level + 1 == LEVEL_COUNT) {
            show(SCREEN_WIN);
        } else {
            game.level++;
            save_progress();
            show(SCREEN_DONE);
        }
    }
}

void game_tick(struct Input *input) {
    game.screen_ticks++;
    if (game.message_ticks > 0) game.message_ticks--;
    if (input->hit[KEY_M]) music_on = !music_on;
    bool confirm = input->hit[KEY_ENTER] || input->hit[KEY_SPACE];

    switch (game.screen) {
        case SCREEN_TITLE: tick_title(input); break;
        case SCREEN_HELP:
            if (confirm || input->hit[KEY_ESC]) show(SCREEN_TITLE);
            break;
        case SCREEN_PLAY: tick_play(input); break;
        case SCREEN_PAUSE:
            if (input->hit[KEY_ESC]) {
                show(SCREEN_PLAY);
            } else if (menu_input(input, 3)) {
                if (game.menu == 0) show(SCREEN_PLAY);
                else if (game.menu == 1) load_progress();
                else open_title();
            }
            break;
        case SCREEN_DEAD:
            if (game.screen_ticks < 30) { // the world goes on for a moment
                struct Controls nothing = {0};
                player_tick(&nothing);
                actors_tick();
                world_tick();
            } else if (confirm) {
                load_progress();
            }
            break;
        case SCREEN_DONE:
            if (confirm && game.screen_ticks > 20) game_start_level(game.level);
            break;
        case SCREEN_WIN:
            if (confirm && game.screen_ticks > 20) open_title();
            break;
    }
    memset(input->hit, 0, sizeof(input->hit));
    input->mouse_dx = 0;
}

void game_draw(uint8_t *frame) {
    render_world(frame);
    if (game.screen == SCREEN_TITLE || game.screen == SCREEN_HELP) {
        memset(frame + VIEW_H * SCREEN_W, 10 * 16 + 2, (SCREEN_H - VIEW_H) * SCREEN_W);
    } else {
        if (game.show_map && game.screen == SCREEN_PLAY) hud_map(frame);
        else render_weapon(frame);
        hud_draw(frame);
    }
    if (game.screen != SCREEN_PLAY) hud_screens(frame);
}

/* ==================================== palette =================================== */

static uint8_t blend(uint8_t colour, int target, int amount) {
    return colour + (target - colour) * amount / 32;
}

bool game_palette(uint8_t *palette) {
    static int shown = -1;
    int hurt = game.screen == SCREEN_DEAD ? 14 : player.flash_hurt;
    int phase = (game.screen_ticks / 8) & 3;
    int state = phase | hurt << 2 | player.flash_item << 8;
    if (state == shown) return false;
    shown = state;

    memcpy(palette, assets.palette, 768);
    for (int i = 0; i < 8; i++) { // running lights: rotate the two groups of four LED colours
        const uint8_t *from = assets.palette + (240 + (i & 4) + ((i + phase) & 3)) * 3;
        memcpy(palette + (240 + i) * 3, from, 3);
    }
    if (hurt == 0 && player.flash_item == 0) return true;
    for (int i = 0; i < 256; i++) {
        uint8_t *rgb = palette + i * 3;
        if (hurt > 0) {
            rgb[0] = blend(rgb[0], 63, hurt);
            rgb[1] = blend(rgb[1], 0, hurt);
            rgb[2] = blend(rgb[2], 4, hurt);
        } else {
            rgb[0] = blend(rgb[0], 40, player.flash_item);
            rgb[1] = blend(rgb[1], 63, player.flash_item);
            rgb[2] = blend(rgb[2], 56, player.flash_item);
        }
    }
    return true;
}

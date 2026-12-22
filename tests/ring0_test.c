/*
 * Host tests of the RING 0 game logic (src/ring0, everything except platform.c), built
 * with AddressSanitizer + UBSan.  A bot plays all levels through the normal input path.
 *
 * Usage: ring0_test <ring0.dat> [directory for screenshots]
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ring0/game.h"

static int failures = 0;
#define CHECK(condition, ...) do { \
    if (condition) printf("PASS "); else { printf("FAIL "); failures++; } \
    printf(__VA_ARGS__); printf("\n"); } while (0)

static uint8_t *pack;
static uint32_t pack_size;
static uint8_t frame[SCREEN_W * SCREEN_H], palette[768];
static struct Input input;
static const char *shot_dir;

static void screenshot(const char *name) {
    if (shot_dir == NULL) return;
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", shot_dir, name);
    FILE *f = fopen(path, "wb");
    if (f == NULL) return;
    game_draw(frame);
    game_palette(palette);
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        for (int c = 0; c < 3; c++) fputc(palette[frame[i] * 3 + c] * 255 / 63, f);
    }
    fclose(f);
}

static void tick(void) {
    game_tick(&input);
    sound_tick();
}

static void press(uint8_t key) {
    input.hit[key] = 1;
    tick();
}

/* ------------------------------------------------------------------ units */

static void test_fixed(void) {
    bool ok = true;
    for (int i = 0; i < 2000000 && ok; i++) {
        fx a = (fx) ((uint32_t) rand() << 16 ^ (uint32_t) rand()) >> (rand() % 24);
        fx b = (fx) ((uint32_t) rand() << 16 ^ (uint32_t) rand()) >> (rand() % 31);
        if (a == INT32_MIN || b == INT32_MIN) continue;
        fx result = fx_div(a, b);
        if (b == 0 || llabs((int64_t) a) >> 15 >= llabs((int64_t) b)) ok = result == FX_MAX || result == -FX_MAX;
        else ok = result == (int64_t) a * 65536 / b;
    }
    CHECK(ok && fx_div(5, 0) == FX_MAX && fx_div(-5, 0) == -FX_MAX, "fixed-point division, saturates on overflow and zero");
}

static void test_assets(void) {
    uint8_t *copy = malloc(pack_size);
    bool ok = true;
    for (uint32_t size = 0; size < pack_size; size += size < 2000 ? 7 : 4999) {
        uint8_t *cut = malloc(size ? size : 1); // exact size, so ASan sees any read past the end
        memcpy(cut, pack, size);
        if (assets_open(cut, size) == NULL) ok = false;
        free(cut);
    }
    CHECK(ok, "truncated asset packs are rejected");

    int rejected = 0;
    for (int round = 0; round < 3000; round++) {
        memcpy(copy, pack, pack_size);
        copy[rand() % 1800] ^= 1 << (rand() % 8);
        if (assets_open(copy, pack_size) != NULL) rejected++;
    }
    CHECK(rejected > 1000, "damaged pack headers never crash (%d of 3000 rejected)", rejected);

    assets_open(pack, pack_size);
    for (int round = 0; round < 6000; round++) {
        int level = rand() % LEVEL_COUNT;
        uint32_t size = assets.map_sizes[level];
        uint8_t *map = malloc(size);
        memcpy(map, assets.maps[level], size);
        for (int i = rand() % 4; i >= 0; i--) map[rand() % (round % 2 ? 28 : size)] = rand();
        if (world_load(map, round % 5 ? size : rand() % size)) {
            player_reset();
            player_enter_level();
            for (int i = 0; i < 3; i++) {
                actors_tick();
                world_tick();
            }
            if (round % 50 == 0) render_world(frame);
        }
        free(map);
    }
    CHECK(true, "damaged maps never crash");
    free(copy);
}

static void test_save(void) {
    game_init(NULL, 0);
    CHECK(!game.has_save, "no save: nothing to continue");
    press(KEY_ENTER); // start a new game
    CHECK(game.screen == SCREEN_PLAY && game.save_dirty, "starting a game writes a save");
    uint8_t save[SAVE_SIZE];
    memcpy(save, game.save, SAVE_SIZE);
    game_init(save, SAVE_SIZE);
    CHECK(game.has_save, "a valid save is accepted");
    bool ok = true;
    for (int byte = 0; byte < SAVE_SIZE; byte++) {
        for (int bit = 0; bit < 8; bit++) {
            save[byte] ^= 1 << bit;
            game_init(save, SAVE_SIZE);
            ok = ok && !game.has_save;
            save[byte] ^= 1 << bit;
        }
    }
    CHECK(ok, "every single-bit error in a save is detected");
}

/* ------------------------------------------------------------------ simulation */

static void test_wandering(void) {
    bool inside_wall = false;
    int fewest_colours = 256;
    for (int level = 0; level < LEVEL_COUNT; level++) {
        game_init(NULL, 0);
        player_reset();
        game_start_level(level);
        for (int i = 0; i < 24000; i++) {
            player.ram = 100;
            player.keys = 7;
            if (i % 11 == 0) for (int k = 0; k < 256; k++) input.down[k] = rand() % 3 == 0;
            input.hit[KEY_E] = rand() % 4 == 0;
            input.down[KEY_ESC] = 0;
            tick();
            if (game.screen != SCREEN_PLAY) game_start_level(level);
            if (world_blocked(player.x, player.y, PLAYER_RADIUS - 200)) inside_wall = true;
            for (int k = 0; k < ACTORS_MAX; k++) {
                if (actor_is_enemy(&world.actors[k]) && world.wall[CELL(world.actors[k].x >> 16, world.actors[k].y >> 16)]) inside_wall = true;
            }
            if (i % 60 == 0) {
                game_draw(frame);
                uint8_t used[256] = {0};
                int colours = 0;
                for (int p = 0; p < SCREEN_W * VIEW_H; p++) if (!used[frame[p]]) { used[frame[p]] = 1; colours++; }
                if (colours < fewest_colours) fewest_colours = colours;
            }
        }
    }
    memset(&input, 0, sizeof(input));
    CHECK(!inside_wall, "72000 random ticks: nobody ever enters a wall");
    CHECK(fewest_colours > 8, "every view shows something (at least %d colours)", fewest_colours);
}

static void test_render(void) {
    static uint8_t first[SCREEN_W * SCREEN_H];
    for (int round = 0; round < 2; round++) {
        game_init(NULL, 0);
        player_reset();
        game_start_level(1);
        for (int i = 0; i < 50; i++) tick();
        memset(frame, round, sizeof(frame)); // every pixel must be drawn again
        game_draw(frame);
        if (round == 0) memcpy(first, frame, sizeof(frame));
    }
    CHECK(memcmp(first, frame, sizeof(frame)) == 0, "the same position gives the same picture, every pixel drawn");
}

static void test_mechanics(void) {
    game_init(NULL, 0);
    player_reset();
    game_start_level(0);
    for (int i = 0; i < HOLD_TICKS + 2; i++) tick();
    CHECK(player.hold == HOLD_TICKS, "standing still charges the shot");
    for (int i = 0; i < ACTORS_MAX; i++) if (actor_is_enemy(&world.actors[i])) world.actors[i].type = T_NONE;
    struct Actor *target = actor_spawn(T_FORKER, player.x + FX(2, 0), player.y);
    player.angle = 0;
    input.down[KEY_SPACE] = 1;
    tick();
    input.down[KEY_SPACE] = 0;
    CHECK(target->hp == 75 - 45, "a charged shot does triple damage (hp left %d)", target->hp);
    CHECK(player.hold == 0 && player.cycles == 49, "the charge is used up, one cycle spent");
    actor_damage(target, 100);
    for (int i = 0; i < 20; i++) tick();
    CHECK(actors_alive(T_FORKLET) == 2, "a Forker splits in two");
    player.ram = 1;
    player_damage(50);
    tick();
    CHECK(game.screen == SCREEN_DEAD, "running out of RAM ends the run");
    for (int i = 0; i < 40; i++) tick();
    press(KEY_ENTER);
    CHECK(game.screen != SCREEN_DEAD || !game.has_save, "enter restarts the level");
}

/* ------------------------------------------------------------------ bot */

static uint8_t bot_scenery[MAP_CELLS]; // cells with something that cannot be walked through

static bool bot_passable(int cell) {
    if (world.wall[cell] != 0 || bot_scenery[cell]) return false;
    if (world.door_at[cell] == 0) return true;
    int lock = world.doors[world.door_at[cell] - 1].lock;
    return lock == 0 || (player.keys & (1 << (lock - 1)));
}

/** Direction (cell) of the first step to the most useful goal, -1 if there is none */
static int bot_next_cell(int *goal_out) {
    static int from[MAP_CELLS], queue[MAP_CELLS];
    for (int i = 0; i < MAP_CELLS; i++) from[i] = -1;
    memset(bot_scenery, 0, sizeof(bot_scenery));
    for (int i = 0; i < ACTORS_MAX; i++) {
        const struct Actor *actor = &world.actors[i];
        if (actor->type == T_LAMP || (actor->type == T_CAPACITOR && actor->state != ST_DEAD)) {
            bot_scenery[CELL(actor->x >> 16, actor->y >> 16)] = 1;
        }
    }
    int start = CELL(player.x >> 16, player.y >> 16), head = 0, tail = 0, best = -1, best_value = 0;
    queue[tail++] = start;
    from[start] = start;
    static const int step[4] = {1, -1, MAP_SIZE, -MAP_SIZE};
    while (head < tail) {
        int cell = queue[head++], value = 0;
        for (int i = 0; i < ACTORS_MAX; i++) {
            const struct Actor *actor = &world.actors[i];
            if (CELL(actor->x >> 16, actor->y >> 16) != cell) continue;
            if (actor->type == T_BURST) value = 9;
            else if (actor->type == T_CYCLE && player.cycles < 120) value = 8;
            else if ((actor->type == T_RAM || actor->type == T_RAM_BIG) && player.ram < 70) value = 8;
            else if (actor->type == T_CACHE && player.cache < 50) value = 7;
            else if (actor->type >= T_KEY_R && actor->type <= T_KEY_X) value = 6;
            else if (actor_is_enemy(actor) && actor_is_target(actor)) value = 4;
        }
        for (int i = 0; i < 4; i++) {
            int next = cell + step[i];
            if (world.wall[next] == TEX_EXIT + 1 && value == 0) value = 1;
            if (from[next] >= 0 || !bot_passable(next)) continue;
            from[next] = cell;
            queue[tail++] = next;
        }
        if (value > best_value) {
            best_value = value;
            best = cell;
        }
    }
    if (best < 0) return -1;
    *goal_out = best_value;
    int cell = best;
    while (from[cell] != start && cell != start) cell = from[cell];
    return cell;
}

static int angle_to(fx x, fx y) {
    return (int) lround(atan2(y - player.y, x - player.x) * 4096 / (2 * M_PI)) & 4095;
}

static int bot_reaction; // ticks since an enemy came into view

static void bot_control(void) {
    memset(input.down, 0, sizeof(input.down));
    const struct Actor *enemy = NULL;
    fx nearest = FX(9, 0);
    for (int i = 0; i < ACTORS_MAX; i++) {
        const struct Actor *actor = &world.actors[i];
        if (!actor_is_enemy(actor) || !actor_is_target(actor)) continue;
        fx distance = fx_length(actor->x - player.x, actor->y - player.y);
        if (distance < nearest && world_visible(player.x, player.y, actor->x, actor->y)) {
            nearest = distance;
            enemy = actor;
        }
    }
    if (enemy != NULL) { // fight: aim, shoot, back off when it gets close
        // Roughly human: needs a moment to react, and the aim wanders around the target
        static int aim_error;
        if (world.ticks % 12 == 0) aim_error = rand() % 201 - 100;
        player.angle = (angle_to(enemy->x, enemy->y) + aim_error) & 4095;
        input.down[KEY_SPACE] = ++bot_reaction > 20;
        if (nearest < FX(2, 500)) input.down[KEY_S] = 1;
        else if (world.ticks / 30 % 2) input.down[KEY_A] = 1;
        else input.down[KEY_D] = 1;
        if (player.cycles == 0) {
            input.hit[KEY_1] = 1;
            memset(&input.down, 0, sizeof(input.down));
            input.down[KEY_SPACE] = input.down[KEY_W] = 1;
            player.angle = angle_to(enemy->x, enemy->y);
        } else if (player.weapons & (1 << W_BURST) && nearest < FX(4, 0)) input.hit[KEY_1 + 2] = 1;
        else input.hit[KEY_1 + 1] = 1;
        return;
    }
    bot_reaction = 0;
    static int goal, cell, planned_from = -1;
    int here = CELL(player.x >> 16, player.y >> 16);
    if (here != planned_from || world.ticks % 16 == 0) {
        goal = 0;
        cell = bot_next_cell(&goal);
        planned_from = here;
    }
    if (cell < 0) return;
    if (cell == here && goal == 1) { // next to the exit: face it
        static const int step[4] = {1, MAP_SIZE, -1, -MAP_SIZE};
        for (int i = 0; i < 4; i++) if (world.wall[here + step[i]] == TEX_EXIT + 1) player.angle = i * 1024;
        input.hit[KEY_E] = 1;
        return;
    }
    fx x = ((cell % MAP_SIZE) << 16) + FX1 / 2, y = ((cell / MAP_SIZE) << 16) + FX1 / 2;
    player.angle = angle_to(x, y);
    if (world_solid(cell % MAP_SIZE, cell / MAP_SIZE)) {
        if (world.ticks % 10 == 0) input.hit[KEY_E] = 1;
        // centre in front of the door first
        fx cx = ((here % MAP_SIZE) << 16) + FX1 / 2, cy = ((here / MAP_SIZE) << 16) + FX1 / 2;
        if (world.ticks % 10 > 1 && fx_length(player.x - cx, player.y - cy) > FX(0, 150)) {
            player.angle = angle_to(cx, cy);
            input.down[KEY_W] = 1;
        }
        return;
    }
    input.down[KEY_W] = 1;
    if (world.ticks % 200 > 185) input.down[rand() % 2 ? KEY_A : KEY_D] = 1; // work loose from scenery
}

/** @return number of levels finished, stops at death unless immortal */
static int bot_play(int difficulty, bool immortal, bool shots) {
    game_init(NULL, 0);
    game.difficulty = difficulty;
    memset(&input, 0, sizeof(input));
    press(KEY_ENTER);
    int finished = 0;
    for (int level = 0; level < LEVEL_COUNT; level++) {
        int damage = 0;
        for (int i = 0; i < 6 * 60 * TICKS_PER_SECOND && game.screen == SCREEN_PLAY; i++) {
            bot_control();
            int before = player.ram;
            tick();
            damage += before > player.ram ? before - player.ram : 0;
            if (immortal && player.ram < 100) player.ram = 100;
            if (shots) {
                char name[32];
                if (i % 400 == 60) {
                    snprintf(name, sizeof(name), "play%d_%05d", level + 1, i);
                    screenshot(name);
                }
            }
        }
        memset(&input, 0, sizeof(input));
        printf("     level %d %s after %d:%02d, %d/%d enemies, %d damage taken, ram %d, cycles %d\n", level + 1,
               game.screen == SCREEN_DEAD ? "lost" : game.screen == SCREEN_PLAY ? "stuck" : "finished",
               world.ticks / 2400, world.ticks / 40 % 60, world.kills, world.enemies, damage, player.ram, player.cycles);
        if (game.screen != SCREEN_DONE && game.screen != SCREEN_WIN) break;
        finished++;
        if (shots) screenshot(level + 1 == LEVEL_COUNT ? "win" : "done");
        for (int i = 0; i < 30; i++) tick();
        if (game.screen == SCREEN_DONE) press(KEY_ENTER);
    }
    return finished;
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    if (argc > 2) shot_dir = argv[2];
    setvbuf(stdout, NULL, _IOLBF, 0);
    FILE *f = fopen(argv[1], "rb");
    if (f == NULL) return 2;
    fseek(f, 0, SEEK_END);
    pack_size = ftell(f);
    rewind(f);
    pack = malloc(pack_size);
    if (fread(pack, 1, pack_size, f) != pack_size) return 2;
    fclose(f);
    srand(2130);

    test_fixed();
    const char *error = assets_open(pack, pack_size);
    CHECK(error == NULL, "asset pack opens%s%s", error ? ": " : "", error ? error : "");
    if (error != NULL) return 1;
    test_assets();
    test_save();
    test_render();
    test_mechanics();
    test_wandering();
    CHECK(bot_play(1, true, false) == LEVEL_COUNT, "all levels can be finished");
    int mortal = bot_play(0, false, true);
    CHECK(mortal == LEVEL_COUNT, "a mortal bot wins on easy (%d of %d levels)", mortal, LEVEL_COUNT);
    printf("     for balancing, on the hardest setting:\n");
    bot_play(2, false, false);

    if (shot_dir != NULL) {
        game_init(NULL, 0);
        screenshot("title");
        game.menu = 3;
        press(KEY_ENTER);
        screenshot("help");
    }
    printf(failures ? "\n%d RING 0 TESTS FAILED\n" : "\nALL RING 0 TESTS PASSED\n", failures);
    return failures != 0;
}

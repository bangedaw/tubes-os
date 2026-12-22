#ifndef RING0_GAME_H
#define RING0_GAME_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "fixed.h"

/*
 * RING 0: Tahan Posisi - an original first-person shooter for tapOS.
 *
 * Everything except platform.c is plain C without system calls, so the same code runs in
 * tests/ring0_test.c on the host.  platform.c -> game.c -> world / actor / player ->
 * render / hud / sound.
 */

#define SCREEN_W  320
#define SCREEN_H  200
#define VIEW_H    168 // 3D view, the rest is the status bar
#define TICK_MS   25
#define TICKS_PER_SECOND 40

#define LEVEL_COUNT 3

void *memset(void *dest, int value, size_t count);
void *memcpy(void *restrict dest, const void *restrict src, size_t count);

/* ================================== assets ================================== */

enum Texture { // order of tools/ring0/textures.py
    TEX_PANEL, TEX_CIRCUIT, TEX_VENT, TEX_RACK, TEX_HAZARD, TEX_CORE, TEX_BUS, TEX_MEMORY,
    TEX_EXIT, TEX_DOOR, TEX_DOOR_R, TEX_DOOR_W, TEX_DOOR_X,
    TEX_FLOOR_TILE, TEX_FLOOR_GRATE, TEX_FLOOR_TRACE, TEX_FLOOR_CORE,
    TEX_CEIL_PANEL, TEX_CEIL_LIGHT, TEX_CEIL_DARK, TEX_COUNT
};

enum SpriteId { // names in assets.c. Creatures: 0-1 walk, 2 attack, 3 hurt, 4 falling, 5 remains
    SPR_ORPHAN = 0, SPR_FORKER = 6, SPR_POINTER = 12, SPR_BLOATWARE = 18,
    SPR_RAM = 24, SPR_RAM_BIG, SPR_CACHE, SPR_CYCLE, SPR_BURST_ITEM, SPR_KEY_R, SPR_KEY_W, SPR_KEY_X,
    SPR_LAMP, SPR_CAPACITOR, SPR_CAPACITOR_DEAD,
    SPR_BOLT, SPR_SPAM = SPR_BOLT + 2, SPR_SPARK = SPR_SPAM + 2, SPR_BLAST = SPR_SPARK + 3,
    SPR_WEAPON = SPR_BLAST + 4, // 3 weapons x (idle, fire, recover)
    SPR_COUNT = SPR_WEAPON + 9
};

struct Sprite {
    uint16_t w, h;
    const uint8_t *pixels; // column-major, 0 = transparent
};

struct Assets {
    const uint8_t *palette;  // 768 bytes, 6 bits per channel
    const uint8_t *colormap; // 32 light levels x 256
    const uint8_t *font;     // 96 glyphs x 7 rows
    const uint8_t *textures; // TEX_COUNT x 64 x 64, column-major
    struct Sprite sprites[SPR_COUNT];
    const uint8_t *maps[LEVEL_COUNT];
    uint32_t map_sizes[LEVEL_COUNT];
};

extern struct Assets assets;

/**
 * Check and index an asset pack that stays in memory (4-byte aligned).
 * @return NULL on success, otherwise what is wrong with it
 */
const char *assets_open(const uint8_t *pack, uint32_t size);

/* =================================== world =================================== */

#define MAP_SHIFT  6
#define MAP_SIZE   (1 << MAP_SHIFT)
#define MAP_CELLS  (MAP_SIZE * MAP_SIZE)
#define CELL(x, y) (((y) << MAP_SHIFT) | (x))
#define DOORS_MAX  48
#define ACTORS_MAX 160
#define PATH_NONE  0xFFFF

enum ThingType { // 1-14 also appear in map files, see tools/ring0/mkassets.py
    T_NONE, T_ORPHAN, T_FORKER, T_POINTER, T_BLOATWARE,
    T_RAM, T_RAM_BIG, T_CACHE, T_CYCLE, T_BURST, T_KEY_R, T_KEY_W, T_KEY_X,
    T_LAMP, T_CAPACITOR,
    T_FORKLET, T_BOLT, T_SPAM, T_SPARK, T_BLAST, T_COUNT
};

enum ActorState { ST_IDLE, ST_CHASE, ST_ATTACK, ST_HURT, ST_DYING, ST_DEAD };

struct Actor {
    uint8_t type; // T_NONE = free slot
    uint8_t state;
    int16_t hp;
    int16_t timer;    // ticks left in the current state
    int16_t cooldown; // ticks until the next attack
    int32_t age;
    fx x, y, vx, vy;
};

struct Door {
    uint8_t cell_x, cell_y;
    uint8_t lock;     // 0 = none, 1-3 = needs key r, w, x
    bool    vertical; // the door leaf lies along the y axis (you walk through it along x)
    bool    opening;
    int16_t timer;    // ticks until it closes again
    fx      open;     // 0 = closed, FX1 = open
};

struct World {
    char name[17];
    uint8_t w, h, ring;
    uint8_t start_x, start_y;
    int     start_angle;
    uint8_t wall[MAP_CELLS];    // 0 = open, otherwise texture + 1
    uint8_t floor[MAP_CELLS];
    uint8_t ceil[MAP_CELLS];
    uint8_t door_at[MAP_CELLS]; // 0 = none, otherwise door index + 1
    uint8_t seen[MAP_CELLS];    // for the map screen
    uint16_t path[MAP_CELLS];   // steps to the player, PATH_NONE = no way
    struct Door  doors[DOORS_MAX];
    int          door_count;
    struct Actor actors[ACTORS_MAX];
    int enemies, kills, items, items_taken;
    int32_t ticks;
};

struct RayHit {
    fx  dist;    // in units of the direction vector's length
    int cell;
    int texture; // -1 = nothing
    int u;       // texture column 0-63
    bool side;   // hit a face that looks north / south (drawn darker)
};

extern struct World world;

/** @return false if the map lump is damaged */
bool world_load(const uint8_t *map, uint32_t size);
void world_tick(void);
void world_cast(fx x, fx y, fx dx, fx dy, struct RayHit *hit);
bool world_solid(int cell_x, int cell_y);
bool world_blocked(fx x, fx y, fx radius);
bool world_visible(fx x0, fx y0, fx x1, fx y1);
/** Fill world.path with the number of steps to a cell */
void world_find_paths(int cell_x, int cell_y, uint16_t *out, bool closed_doors_block);

enum UseResult { USE_NOTHING, USE_DOOR, USE_LOCKED, USE_EXIT };
/** Use whatever is in front of (x, y). For USE_LOCKED *lock is the missing key (1-3). */
enum UseResult world_use(fx x, fx y, int angle, uint8_t keys, int *lock);
bool world_open_door(int cell_x, int cell_y); // for creatures, only unlocked doors

/* =================================== actors ================================== */

struct ActorInfo {
    int16_t hp;
    int16_t damage;
    fx      speed;  // cells per tick
    fx      radius;
    fx      scale;  // 1.0: 64 sprite pixels are one cell
    uint8_t sprite;
};

extern const struct ActorInfo actor_info[T_COUNT];

bool actor_is_enemy(const struct Actor *actor);
bool actor_is_target(const struct Actor *actor); // can be shot right now
struct Actor *actor_spawn(int type, fx x, fx y);
void actors_tick(void);
void actor_damage(struct Actor *actor, int damage);
void actors_alert(void); // the player made noise
int  actor_sprite(const struct Actor *actor);
fx   actor_scale(const struct Actor *actor);
fx   actor_lift(const struct Actor *actor); // height of the sprite above the floor
bool actors_block(const struct Actor *self, fx x, fx y, fx radius);
int  actors_alive(int type);

/* =================================== player ================================== */

enum Weapon { W_POKE, W_INTERRUPT, W_BURST, W_COUNT };

#define HOLD_TICKS    60 // stand still for 1.5 s to charge the next shot
#define PLAYER_RADIUS FX(0, 260)

struct Player {
    fx  x, y, vx, vy;
    int angle, turn;
    int ram, cache, cycles; // health, armour, ammunition
    uint8_t keys;           // bit 0 = r, 1 = w, 2 = x
    uint8_t weapons;        // bit per enum Weapon
    int weapon;
    int cooldown;           // ticks until the next shot, also drives the weapon animation
    int hold;               // ticks spent standing still, HOLD_TICKS = charged
    int bob;
    int flash_hurt, flash_item, muzzle;
};

struct Controls {
    bool forward, back, left, right, turn_left, turn_right, fire;
    bool use;       // pressed in this tick
    int  weapon;    // 1-3 = switch, 0 = keep
    int  mouse_turn; // extra rotation in angle units
};

extern struct Player player;

void player_reset(void);         // new game
void player_enter_level(void);   // keeps health and ammunition
/** @return true when the exit was used */
bool player_tick(const struct Controls *controls);
void player_damage(int damage);

/* ============================== game state, input ============================== */

enum Screen { SCREEN_TITLE, SCREEN_HELP, SCREEN_PLAY, SCREEN_PAUSE, SCREEN_DEAD, SCREEN_DONE, SCREEN_WIN };

#define KEY_ESC   0x01
#define KEY_1     0x02
#define KEY_TAB   0x0F
#define KEY_W     0x11
#define KEY_E     0x12
#define KEY_ENTER 0x1C
#define KEY_A     0x1E
#define KEY_S     0x1F
#define KEY_D     0x20
#define KEY_M     0x32
#define KEY_SPACE 0x39
#define KEY_UP    0xC8
#define KEY_LEFT  0xCB
#define KEY_RIGHT 0xCD
#define KEY_DOWN  0xD0

struct Input {
    uint8_t down[256];
    uint8_t hit[256]; // went down since the last tick
    int  mouse_dx;    // since the last tick
    bool mouse_fire;
};

struct Game {
    enum Screen screen;
    int  level;       // 0-based
    int  difficulty;  // 0 easy, 1 normal, 2 hard
    int  menu;        // selected entry
    int  screen_ticks;
    bool show_map;
    bool quit;
    int  message_ticks;
    char message[40];
    int32_t total_ticks;
    uint32_t random;
    bool has_save;
    uint8_t save[16];
    bool save_dirty;  // the platform must write game.save to disk
};

#define SAVE_SIZE 12

extern struct Game game;

/** assets_open() must have succeeded. save may be NULL, damaged saves are ignored. */
void game_init(const uint8_t *save, uint32_t save_size);
bool game_start_level(int level);
void game_tick(struct Input *input);
void game_draw(uint8_t *frame);
/** Palette for the current moment. @return true if it changed since the last call */
bool game_palette(uint8_t *palette);
void game_message(const char *text);
int  game_random(int limit); // 0 .. limit - 1

/* ================================ render, hud ================================ */

void render_world(uint8_t *frame);
void render_weapon(uint8_t *frame);

void hud_text(uint8_t *frame, int x, int y, const char *text, uint8_t colour, int scale);
int  hud_text_width(const char *text, int scale);
void hud_number(uint8_t *frame, int x, int y, int value, uint8_t colour, int scale);
void hud_draw(uint8_t *frame);    // status bar, message, crosshair
void hud_map(uint8_t *frame);
void hud_screens(uint8_t *frame); // title, help, pause, ...

/* =================================== sound =================================== */

enum Sound { // ascending priority
    SND_NONE, SND_STEP_MENU, SND_DOOR, SND_LOCKED, SND_ITEM, SND_ALERT, SND_POKE, SND_SHOT,
    SND_BURST, SND_ENEMY_SHOT, SND_ENEMY_HURT, SND_ENEMY_DEAD, SND_CHARGED, SND_KEY, SND_BLAST,
    SND_HURT, SND_DEAD, SND_WIN, SND_COUNT
};

extern bool music_on;
void sound_play(enum Sound sound);
void sound_music(int track); // -1 = silence
/** Advance one tick. @return frequency the speaker should play now, 0 = silence */
int  sound_tick(void);

#endif

#include "game.h"

struct World world;

#define DOOR_SPEED      (FX1 / 16)
#define DOOR_OPEN_TICKS (4 * TICKS_PER_SECOND)
#define DOOR_PASSABLE   FX(0, 800)
#define RAY_FAR         (4096 << 16) // longer than any ray inside a 64x64 map
#define USE_RANGE       FX(1, 300)

/* ================================== loading ================================== */

bool world_load(const uint8_t *map, uint32_t size) {
    if (size < 28) return false;
    const uint8_t *head = map + 16;
    uint32_t w = head[0], h = head[1], cells = w * h;
    uint32_t things = head[8] | head[9] << 8;
    if (w < 3 || h < 3 || w > MAP_SIZE || h > MAP_SIZE) return false;
    if (size < 28 + cells * 3 + things * 4) return false;
    if (head[3] >= w || head[4] >= h) return false;

    memset(&world, 0, sizeof(world));
    memcpy(world.name, map, 16);
    world.w = w;
    world.h = h;
    world.ring = head[2];
    world.start_x = head[3];
    world.start_y = head[4];
    world.start_angle = head[5] * 16;
    memset(world.wall, TEX_PANEL + 1, sizeof(world.wall)); // solid outside of the map

    const uint8_t *walls = map + 28, *floors = walls + cells, *ceils = floors + cells;
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            uint32_t from = y * w + x, cell = CELL(x, y);
            uint8_t wall = walls[from];
            bool border = x == 0 || y == 0 || x == w - 1 || y == h - 1;
            if (wall > TEX_EXIT + 4 + 1 || floors[from] >= TEX_COUNT || ceils[from] >= TEX_COUNT) return false;
            if (border && (wall == 0 || wall >= TEX_DOOR + 1)) return false; // nobody may leave the map
            world.wall[cell] = wall;
            world.floor[cell] = floors[from];
            world.ceil[cell] = ceils[from];
        }
    }
    if (world.wall[CELL(world.start_x, world.start_y)] != 0) return false;

    // Doors become open cells with a sliding leaf in the middle
    for (uint32_t y = 1; y < h - 1; y++) {
        for (uint32_t x = 1; x < w - 1; x++) {
            uint32_t cell = CELL(x, y);
            if (world.wall[cell] < TEX_DOOR + 1) continue;
            if (world.door_count == DOORS_MAX) return false;
            struct Door *door = &world.doors[world.door_count++];
            door->cell_x = x;
            door->cell_y = y;
            door->lock = world.wall[cell] - (TEX_DOOR + 1);
            door->vertical = walls[(y - 1) * w + x] != 0 && walls[(y + 1) * w + x] != 0;
            world.door_at[cell] = world.door_count;
            world.wall[cell] = 0;
        }
    }

    const uint8_t *thing = ceils + cells;
    for (uint32_t i = 0; i < things; i++, thing += 4) {
        if (thing[0] == T_NONE || thing[0] > T_CAPACITOR || thing[1] >= w || thing[2] >= h) return false;
        if (world_solid(thing[1], thing[2])) return false;
        struct Actor *actor = actor_spawn(thing[0], (thing[1] << 16) + FX1 / 2, (thing[2] << 16) + FX1 / 2);
        if (actor == NULL) return false;
        if (actor_is_enemy(actor)) world.enemies++;
        else if (thing[0] >= T_RAM && thing[0] <= T_KEY_X) world.items++;
    }
    return true;
}

/* ================================= geometry ================================= */

bool world_solid(int cell_x, int cell_y) {
    if ((unsigned) cell_x >= MAP_SIZE || (unsigned) cell_y >= MAP_SIZE) return true;
    int cell = CELL(cell_x, cell_y);
    if (world.wall[cell] != 0) return true;
    return world.door_at[cell] != 0 && world.doors[world.door_at[cell] - 1].open < DOOR_PASSABLE;
}

bool world_blocked(fx x, fx y, fx radius) {
    for (int cy = (y - radius) >> 16; cy <= (y + radius) >> 16; cy++) {
        for (int cx = (x - radius) >> 16; cx <= (x + radius) >> 16; cx++) {
            if (world_solid(cx, cy)) return true;
        }
    }
    return false;
}

/** Texture column of a hit at `along` (0..1), oriented so that writing is never mirrored */
static int texture_column(fx along, bool mirrored) {
    int u = ((along & 0xFFFF) * 64) >> 16;
    return mirrored ? 63 - u : u;
}

static bool cast_door(const struct Door *door, fx x, fx y, fx dx, fx dy, fx delta_x, fx delta_y, struct RayHit *hit) {
    // Distance to the plane through the middle of the cell
    fx to_plane = door->vertical ? (door->cell_x << 16) + FX1 / 2 - x : (door->cell_y << 16) + FX1 / 2 - y;
    fx direction = door->vertical ? dx : dy;
    if (direction == 0 || (to_plane ^ direction) < 0) return false;

    fx dist = fx_mul(fx_abs(to_plane), door->vertical ? delta_x : delta_y);
    fx along = door->vertical ? y + fx_mul(dist, dy) : x + fx_mul(dist, dx);
    if ((along >> 16) != (door->vertical ? door->cell_y : door->cell_x)) return false;
    fx on_leaf = (along & 0xFFFF) - door->open;
    if (on_leaf < 0) return false; // through the gap

    hit->dist = dist;
    hit->cell = CELL(door->cell_x, door->cell_y);
    hit->texture = TEX_DOOR + door->lock;
    hit->side = !door->vertical;
    hit->u = texture_column(on_leaf, door->vertical ? dx < 0 : dy > 0);
    return true;
}

/** Walk the ray from cell to cell (DDA) until it meets a wall or a door leaf */
void world_cast(fx x, fx y, fx dx, fx dy, struct RayHit *hit) {
    int cell_x = x >> 16, cell_y = y >> 16;
    int step_x = dx < 0 ? -1 : 1, step_y = dy < 0 ? -1 : 1;
    fx delta_x = fx_div(FX1, fx_abs(dx)), delta_y = fx_div(FX1, fx_abs(dy));
    if (delta_x > RAY_FAR) delta_x = RAY_FAR;
    if (delta_y > RAY_FAR) delta_y = RAY_FAR;
    fx next_x = fx_mul(dx < 0 ? x & 0xFFFF : FX1 - (x & 0xFFFF), delta_x);
    fx next_y = fx_mul(dy < 0 ? y & 0xFFFF : FX1 - (y & 0xFFFF), delta_y);

    for (int i = 0; i < 2 * MAP_SIZE; i++) {
        if ((unsigned) cell_x >= MAP_SIZE || (unsigned) cell_y >= MAP_SIZE) break;
        int here = world.door_at[CELL(cell_x, cell_y)];
        if (here != 0 && cast_door(&world.doors[here - 1], x, y, dx, dy, delta_x, delta_y, hit)) return;

        bool side = next_y < next_x;
        fx dist;
        if (side) {
            dist = next_y;
            next_y += delta_y;
            cell_y += step_y;
        } else {
            dist = next_x;
            next_x += delta_x;
            cell_x += step_x;
        }
        if ((unsigned) cell_x >= MAP_SIZE || (unsigned) cell_y >= MAP_SIZE) break;
        int cell = CELL(cell_x, cell_y);
        if (world.wall[cell] != 0) {
            hit->dist = dist;
            hit->cell = cell;
            hit->texture = world.wall[cell] - 1;
            hit->side = side;
            hit->u = side ? texture_column(x + fx_mul(dist, dx), dy > 0)
                          : texture_column(y + fx_mul(dist, dy), dx < 0);
            return;
        }
    }
    hit->dist = RAY_FAR;
    hit->cell = 0;
    hit->texture = -1;
    hit->side = false;
    hit->u = 0;
}

bool world_visible(fx x0, fx y0, fx x1, fx y1) {
    struct RayHit hit;
    // The direction is the whole way, so the target is at distance 1.0
    world_cast(x0, y0, x1 - x0, y1 - y0, &hit);
    return hit.dist >= FX1;
}

void world_find_paths(int cell_x, int cell_y, uint16_t *out, bool closed_doors_block) {
    static uint16_t queue[MAP_CELLS];
    memset(out, 0xFF, MAP_CELLS * sizeof(uint16_t));
    int head = 0, tail = 0;
    queue[tail++] = CELL(cell_x, cell_y);
    out[CELL(cell_x, cell_y)] = 0;

    static const int neighbour[4] = {1, -1, MAP_SIZE, -MAP_SIZE};
    while (head < tail) {
        int cell = queue[head++];
        for (int i = 0; i < 4; i++) {
            int next = cell + neighbour[i]; // the border is solid, so this never leaves the map
            if (next < 0 || next >= MAP_CELLS || out[next] != PATH_NONE || world.wall[next] != 0) continue;
            if (world.door_at[next] != 0) {
                const struct Door *door = &world.doors[world.door_at[next] - 1];
                if (door->open < DOOR_PASSABLE && (closed_doors_block || door->lock != 0)) continue;
            }
            out[next] = out[cell] + 1;
            queue[tail++] = next;
        }
    }
}

/* =================================== doors =================================== */

static void open_door(struct Door *door) {
    if (!door->opening) sound_play(SND_DOOR);
    door->opening = true;
    door->timer = DOOR_OPEN_TICKS;
}

bool world_open_door(int cell_x, int cell_y) {
    int index = world.door_at[CELL(cell_x, cell_y)];
    if (index == 0 || world.doors[index - 1].lock != 0) return false;
    open_door(&world.doors[index - 1]);
    return true;
}

enum UseResult world_use(fx x, fx y, int angle, uint8_t keys, int *lock) {
    struct RayHit hit;
    world_cast(x, y, fx_cos(angle), fx_sin(angle), &hit);
    if (hit.texture < 0 || hit.dist > USE_RANGE) return USE_NOTHING;
    if (hit.texture == TEX_EXIT) return USE_EXIT;
    if (world.door_at[hit.cell] == 0) return USE_NOTHING;

    struct Door *door = &world.doors[world.door_at[hit.cell] - 1];
    if (door->lock != 0 && !(keys & (1 << (door->lock - 1)))) {
        *lock = door->lock;
        return USE_LOCKED;
    }
    door->lock = 0; // stays unlocked, and creatures may now follow
    open_door(door);
    return USE_DOOR;
}

static bool doorway_occupied(const struct Door *door) {
    fx x = (door->cell_x << 16) + FX1 / 2, y = (door->cell_y << 16) + FX1 / 2;
    if (fx_abs(player.x - x) < FX(0, 850) && fx_abs(player.y - y) < FX(0, 850)) return true;
    for (int i = 0; i < ACTORS_MAX; i++) {
        const struct Actor *actor = &world.actors[i];
        if (actor_is_enemy(actor) && fx_abs(actor->x - x) < FX(0, 950) && fx_abs(actor->y - y) < FX(0, 950)) return true;
    }
    return false;
}

void world_tick(void) {
    world.ticks++;
    for (int i = 0; i < world.door_count; i++) {
        struct Door *door = &world.doors[i];
        if (door->opening) {
            if (door->open < FX1) door->open += DOOR_SPEED;
            else if (doorway_occupied(door)) door->timer = TICKS_PER_SECOND;
            else if (--door->timer <= 0) door->opening = false;
        } else if (door->open > 0) {
            if (doorway_occupied(door)) door->opening = true;
            else door->open -= DOOR_SPEED;
        }
    }
    if (world.ticks % 8 == 1) world_find_paths(player.x >> 16, player.y >> 16, world.path, false);
}

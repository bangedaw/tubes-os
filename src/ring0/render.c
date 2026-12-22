#include "game.h"

/*
 * Software renderer: one ray per screen column for the walls, one scanline at a time for
 * floor and ceiling, then sprites from far to near, clipped by the wall distances.
 */

#define HORIZON     (VIEW_H / 2)
#define PROJECTION  240            // pixels per cell at distance 1.0
#define PLANE       FX(0, 667)     // half screen width / PROJECTION: 67 degrees field of view
#define NEAR_WALL   (FX1 / 16)
#define NEAR_SPRITE (FX1 / 5)

static fx       wall_distance[SCREEN_W];
static uint8_t  wall_top[SCREEN_W], wall_bottom[SCREEN_W];
static fx       row_distance[VIEW_H / 2]; // distance of the floor, by rows below the horizon

static const uint8_t *light(fx distance, int extra) {
    int level = ((distance >> 8) * 3 >> 9) + extra;
    if (player.muzzle > 0) level -= 6;
    if (level < 0) level = 0;
    if (level > 31) level = 31;
    return assets.colormap + level * 256;
}

static void draw_walls(uint8_t *frame, fx c, fx s) {
    fx plane_x = -fx_mul(s, PLANE), plane_y = fx_mul(c, PLANE);
    for (int x = 0; x < SCREEN_W; x++) {
        fx camera = ((2 * x + 1 - SCREEN_W) * FX1) / SCREEN_W;
        struct RayHit hit;
        world_cast(player.x, player.y, c + fx_mul(plane_x, camera), s + fx_mul(plane_y, camera), &hit);
        fx distance = hit.dist < NEAR_WALL ? NEAR_WALL : hit.dist;
        wall_distance[x] = distance;
        if (hit.texture < 0) {
            wall_top[x] = wall_bottom[x] = HORIZON;
            continue;
        }
        world.seen[hit.cell] = 1;

        fx height = fx_div(PROJECTION << 16, distance);
        int top = HORIZON - (height >> 17), bottom = HORIZON + (height >> 17);
        if (top < 0) top = 0;
        if (bottom > VIEW_H) bottom = VIEW_H;
        wall_top[x] = top;
        wall_bottom[x] = bottom;

        const uint8_t *texture = assets.textures + hit.texture * 4096 + hit.u * 64;
        const uint8_t *shade = light(distance, hit.side ? 3 : 0);
        fx step = fx_div(64 << 16, height);
        fx v = fx_mul((top - HORIZON) * FX1 + (height >> 1), step);
        uint8_t *out = frame + top * SCREEN_W + x;
        for (int y = top; y < bottom; y++) {
            *out = shade[texture[(v >> 16) & 63]];
            out += SCREEN_W;
            v += step;
        }
    }
}

static void draw_planes(uint8_t *frame, fx c, fx s) {
    if (row_distance[0] == 0) {
        for (int i = 0; i < VIEW_H / 2; i++) row_distance[i] = (PROJECTION << 16) / (2 * i + 1);
    }
    fx plane_x = -fx_mul(s, PLANE), plane_y = fx_mul(c, PLANE);
    for (int i = 0; i < VIEW_H / 2; i++) {
        fx distance = row_distance[i];
        if (distance > MAP_SIZE << 16) continue; // always hidden behind a wall
        const uint8_t *shade = light(distance, 2);
        fx step_x = fx_mul(distance, plane_x) / (SCREEN_W / 2), step_y = fx_mul(distance, plane_y) / (SCREEN_W / 2);
        fx x = player.x + fx_mul(distance, c - plane_x), y = player.y + fx_mul(distance, s - plane_y);
        uint8_t *below = frame + (HORIZON + i) * SCREEN_W, *above = frame + (HORIZON - 1 - i) * SCREEN_W;
        for (int column = 0; column < SCREEN_W; column++, x += step_x, y += step_y) {
            bool floor_visible = HORIZON + i >= wall_bottom[column];
            bool ceil_visible = HORIZON - 1 - i < wall_top[column];
            if (!floor_visible && !ceil_visible) continue;
            // Masked, so rounding at the edge of the map cannot leave the arrays
            int cell = ((y >> 16) & (MAP_SIZE - 1)) << MAP_SHIFT | ((x >> 16) & (MAP_SIZE - 1));
            int texel = ((x >> 10) & 63) << 6 | ((y >> 10) & 63);
            if (floor_visible) below[column] = shade[assets.textures[world.floor[cell] * 4096 + texel]];
            if (ceil_visible) above[column] = shade[assets.textures[world.ceil[cell] * 4096 + texel]];
        }
    }
}

static void draw_sprite(uint8_t *frame, const struct Actor *actor, fx depth, fx aside) {
    const struct Sprite *sprite = &assets.sprites[actor_sprite(actor)];
    // Screen pixels per sprite pixel
    fx zoom = fx_div(fx_mul(actor_scale(actor), PROJECTION * FX1 / 64), depth);
    int width = (sprite->w * (zoom >> 4)) >> 12, height = (sprite->h * (zoom >> 4)) >> 12;
    if (width <= 0 || height <= 0) return;
    int centre = SCREEN_W / 2 + ((fx_div(aside, depth) >> 4) * PROJECTION >> 12);
    int base = HORIZON + (fx_div(PROJECTION * (FX1 / 2 - actor_lift(actor)), depth) >> 16);
    int left = centre - width / 2, top = base - height;

    int x0 = left < 0 ? 0 : left, x1 = left + width > SCREEN_W ? SCREEN_W : left + width;
    int y0 = top < 0 ? 0 : top, y1 = base > VIEW_H ? VIEW_H : base;
    if (x0 >= x1 || y0 >= y1) return;

    fx step_u = (sprite->w << 16) / width, step_v = (sprite->h << 16) / height;
    const uint8_t *shade = light(depth, 0);
    for (int x = x0; x < x1; x++) {
        if (depth >= wall_distance[x]) continue;
        int u = ((x - left) * step_u) >> 16;
        if (u >= sprite->w) u = sprite->w - 1;
        const uint8_t *pixels = sprite->pixels + u * sprite->h;
        fx v = (y0 - top) * step_v, limit = (sprite->h << 16) - 1;
        uint8_t *out = frame + y0 * SCREEN_W + x;
        for (int y = y0; y < y1; y++, out += SCREEN_W, v += step_v) {
            uint8_t pixel = pixels[(v > limit ? limit : v) >> 16];
            if (pixel != 0) *out = shade[pixel];
        }
    }
}

static void draw_actors(uint8_t *frame, fx c, fx s) {
    static struct { fx depth, aside; const struct Actor *actor; } visible[ACTORS_MAX];
    int count = 0;
    for (int i = 0; i < ACTORS_MAX; i++) {
        const struct Actor *actor = &world.actors[i];
        if (actor->type == T_NONE) continue;
        fx dx = actor->x - player.x, dy = actor->y - player.y;
        fx depth = fx_mul(dx, c) + fx_mul(dy, s), aside = fx_mul(dy, c) - fx_mul(dx, s);
        if (depth < NEAR_SPRITE || fx_abs(aside) > depth + FX1 * 2) continue;
        // Insertion sort, far to near
        int k = count++;
        while (k > 0 && visible[k - 1].depth < depth) {
            visible[k] = visible[k - 1];
            k--;
        }
        visible[k].depth = depth;
        visible[k].aside = aside;
        visible[k].actor = actor;
    }
    for (int i = 0; i < count; i++) draw_sprite(frame, visible[i].actor, visible[i].depth, visible[i].aside);
}

void render_world(uint8_t *frame) {
    fx c = fx_cos(player.angle), s = fx_sin(player.angle);
    draw_walls(frame, c, s);
    draw_planes(frame, c, s);
    draw_actors(frame, c, s);
}

void render_weapon(uint8_t *frame) {
    if (player.ram <= 0) return;
    static const uint8_t cooldowns[W_COUNT] = {14, 10, 26};
    int since_shot = cooldowns[player.weapon] - player.cooldown;
    int pose = player.cooldown == 0 ? 0 : since_shot < 4 ? 1 : since_shot < 9 ? 2 : 0;
    const struct Sprite *sprite = &assets.sprites[SPR_WEAPON + player.weapon * 3 + pose];

    // One and a half times larger than drawn, swaying with every step
    int width = sprite->w * 3 / 2, height = sprite->h * 3 / 2;
    int left = (SCREEN_W - width) / 2 + (fx_sin(player.bob) >> 13);
    int top = VIEW_H - height + 27 + (fx_abs(fx_cos(player.bob)) >> 14);
    const uint8_t *shade = light(0, world.ring == 0 ? 3 : 0);
    for (int y = top < 0 ? 0 : top; y < VIEW_H; y++) {
        for (int x = left < 0 ? 0 : left; x < left + width && x < SCREEN_W; x++) {
            uint8_t pixel = sprite->pixels[(x - left) * 2 / 3 * sprite->h + (y - top) * 2 / 3];
            if (pixel != 0) frame[y * SCREEN_W + x] = shade[pixel];
        }
    }
}

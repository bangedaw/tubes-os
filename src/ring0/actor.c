#include "game.h"

/* Creatures, projectiles, items and effects. */

const struct ActorInfo actor_info[T_COUNT] = {
    //                hp  dmg  speed        radius      scale        sprite
    [T_ORPHAN]    = { 45, 12, FX(0, 48),  FX(0, 280), FX(0, 850),  SPR_ORPHAN },
    [T_FORKER]    = { 75, 14, FX(0, 64),  FX(0, 320), FX(0, 850),  SPR_FORKER },
    [T_FORKLET]   = { 25,  8, FX(0, 78),  FX(0, 200), FX(0, 480),  SPR_FORKER },
    [T_POINTER]   = { 50, 12, FX(0, 45),  FX(0, 280), FX(0, 800),  SPR_POINTER },
    [T_BLOATWARE] = {900, 14, FX(0, 52),  FX(0, 420), FX(0, 850),  SPR_BLOATWARE },
    [T_RAM]       = {  0,  0, 0,          FX(0, 300), FX(0, 700),  SPR_RAM },
    [T_RAM_BIG]   = {  0,  0, 0,          FX(0, 300), FX(0, 850),  SPR_RAM_BIG },
    [T_CACHE]     = {  0,  0, 0,          FX(0, 300), FX(0, 800),  SPR_CACHE },
    [T_CYCLE]     = {  0,  0, 0,          FX(0, 300), FX(0, 700),  SPR_CYCLE },
    [T_BURST]     = {  0,  0, 0,          FX(0, 300), FX(0, 850),  SPR_BURST_ITEM },
    [T_KEY_R]     = {  0,  0, 0,          FX(0, 300), FX(0, 750),  SPR_KEY_R },
    [T_KEY_W]     = {  0,  0, 0,          FX(0, 300), FX(0, 750),  SPR_KEY_W },
    [T_KEY_X]     = {  0,  0, 0,          FX(0, 300), FX(0, 750),  SPR_KEY_X },
    [T_LAMP]      = {  0,  0, 0,          FX(0, 160), FX(0, 800),  SPR_LAMP },
    [T_CAPACITOR] = { 15, 70, 0,          FX(0, 220), FX(0, 850),  SPR_CAPACITOR },
    [T_BOLT]      = {  0, 12, FX(0, 170), FX(0, 100), FX(0, 700),  SPR_BOLT },
    [T_SPAM]      = {  0, 14, FX(0, 180), FX(0, 120), FX(0, 900),  SPR_SPAM },
    [T_SPARK]     = {  0,  0, 0,          0,          FX(0, 450),  SPR_SPARK },
    [T_BLAST]     = {  0,  0, 0,          0,          FX(1, 500),  SPR_BLAST },
};

#define SIGHT_RANGE    FX(15, 0)
#define MELEE_RANGE    FX(1, 50)
#define BLAST_RANGE    FX(2, 200)
#define BOSS_GROW_TIME (60 * TICKS_PER_SECOND) // until The Bloatware reaches its full size
#define BOSS_ORPHANS   4
#define NOISE_STEPS    16

enum { ATTACK_TICKS = 16, ATTACK_HIT = 7, HURT_TICKS = 10, DYING_TICKS = 12 };

bool actor_is_enemy(const struct Actor *actor) {
    return (actor->type >= T_ORPHAN && actor->type <= T_BLOATWARE) || actor->type == T_FORKLET;
}

bool actor_is_target(const struct Actor *actor) {
    if (!actor_is_enemy(actor) && actor->type != T_CAPACITOR) return false;
    return actor->state != ST_DYING && actor->state != ST_DEAD;
}

struct Actor *actor_spawn(int type, fx x, fx y) {
    struct Actor *slot = NULL;
    for (int i = 0; i < ACTORS_MAX && slot == NULL; i++) {
        if (world.actors[i].type == T_NONE) slot = &world.actors[i];
    }
    if (slot == NULL) return NULL;
    memset(slot, 0, sizeof(*slot));
    slot->type = type;
    slot->hp = actor_info[type].hp;
    slot->x = x;
    slot->y = y;
    slot->cooldown = 12;
    return slot;
}

int actors_alive(int type) {
    int count = 0;
    for (int i = 0; i < ACTORS_MAX; i++) {
        if (world.actors[i].type == type && actor_is_target(&world.actors[i])) count++;
    }
    return count;
}

/* ================================= appearance ================================ */

fx actor_scale(const struct Actor *actor) {
    fx scale = actor_info[actor->type].scale;
    if (actor->type == T_BLOATWARE) {
        int grown = actor->age < BOSS_GROW_TIME ? actor->age : BOSS_GROW_TIME;
        scale += FX(0, 550) * grown / BOSS_GROW_TIME; // never stops asking for more memory
    }
    return scale;
}

fx actor_lift(const struct Actor *actor) {
    switch (actor->type) {
        case T_BOLT: case T_SPAM: return FX(0, 330);
        case T_SPARK: return FX(0, 380);
        case T_POINTER: return actor->state >= ST_DYING ? 0 : FX(0, 130) + fx_sin(actor->age * 64) / 24;
        default: return 0;
    }
}

int actor_sprite(const struct Actor *actor) {
    int first = actor_info[actor->type].sprite;
    switch (actor->type) {
        case T_BOLT: case T_SPAM: return first + (actor->age / 3) % 2;
        case T_SPARK: return first + (actor->age < 9 ? actor->age / 3 : 2);
        case T_BLAST: return first + (actor->age < 16 ? actor->age / 4 : 3);
        case T_CAPACITOR: return actor->state == ST_DEAD ? SPR_CAPACITOR_DEAD : first;
        default: break;
    }
    if (!actor_is_enemy(actor)) return first;
    switch (actor->state) {
        case ST_ATTACK: return first + 2;
        case ST_HURT:   return first + 3;
        case ST_DYING:  return first + 4;
        case ST_DEAD:   return first + 5;
        case ST_CHASE:  return first + (actor->age / 7) % 2;
        default:        return first + (actor->age / 24) % 2;
    }
}

/* ================================== movement ================================= */

/** Living creatures and scenery cannot be walked through */
bool actors_block(const struct Actor *self, fx x, fx y, fx radius) {
    for (int i = 0; i < ACTORS_MAX; i++) {
        const struct Actor *other = &world.actors[i];
        if (other == self || (!actor_is_target(other) && other->type != T_LAMP)) continue;
        fx reach = radius + actor_info[other->type].radius;
        fx dx = fx_abs(other->x - x), dy = fx_abs(other->y - y);
        if (dx >= reach || dy >= reach) continue;
        // Already overlapping: allow moving apart, otherwise both would be stuck
        if (self != NULL && fx_length(other->x - self->x, other->y - self->y) < fx_length(dx, dy)) continue;
        return true;
    }
    return false;
}

static bool try_position(struct Actor *actor, fx x, fx y) {
    fx radius = actor_info[actor->type].radius;
    if (world_blocked(x, y, radius) || actors_block(actor, x, y, radius)) return false;
    fx reach = radius + PLAYER_RADIUS;
    if (fx_abs(player.x - x) < reach && fx_abs(player.y - y) < reach &&
        fx_length(player.x - x, player.y - y) < fx_length(player.x - actor->x, player.y - actor->y)) return false;
    actor->x = x;
    actor->y = y;
    return true;
}

static bool walk(struct Actor *actor, fx target_x, fx target_y, fx speed) {
    fx dx = target_x - actor->x, dy = target_y - actor->y;
    fx length = fx_length(dx, dy);
    if (length < speed) return true;
    fx step_x = fx_mul(fx_div(dx, length), speed), step_y = fx_mul(fx_div(dy, length), speed);
    if (try_position(actor, actor->x + step_x, actor->y + step_y)) return true;
    // Slide along whatever is in the way
    bool moved = step_x != 0 && try_position(actor, actor->x + step_x, actor->y);
    return (step_y != 0 && try_position(actor, actor->x, actor->y + step_y)) || moved;
}

static void chase(struct Actor *actor, bool sees_player, fx speed) {
    if (sees_player && walk(actor, player.x, player.y, speed)) return;

    // Follow the distance field: go to the neighbouring cell that is closest to the player
    int cell_x = actor->x >> 16, cell_y = actor->y >> 16;
    int best = world.path[CELL(cell_x, cell_y)], best_x = cell_x, best_y = cell_y;
    static const int8_t around[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int i = 0; i < 4; i++) {
        int x = cell_x + around[i][0], y = cell_y + around[i][1];
        if ((unsigned) x >= MAP_SIZE || (unsigned) y >= MAP_SIZE) continue;
        int steps = world.path[CELL(x, y)];
        if (steps < best) {
            best = steps;
            best_x = x;
            best_y = y;
        }
    }
    if (best == PATH_NONE) return;
    if (world_solid(best_x, best_y)) {
        world_open_door(best_x, best_y);
        return;
    }
    walk(actor, (best_x << 16) + FX1 / 2, (best_y << 16) + FX1 / 2, speed);
}

/* =================================== combat ================================== */

void actors_alert(void) {
    static uint16_t noise[MAP_CELLS];
    world_find_paths(player.x >> 16, player.y >> 16, noise, true);
    for (int i = 0; i < ACTORS_MAX; i++) {
        struct Actor *actor = &world.actors[i];
        if (actor_is_enemy(actor) && actor->state == ST_IDLE &&
            noise[CELL(actor->x >> 16, actor->y >> 16)] <= NOISE_STEPS) actor->state = ST_CHASE;
    }
}

static void shoot(struct Actor *actor, int type, int angle_offset) {
    fx dx = player.x - actor->x, dy = player.y - actor->y;
    fx length = fx_length(dx, dy);
    if (length == 0) return;
    dx = fx_div(dx, length);
    dy = fx_div(dy, length);
    fx c = fx_cos(angle_offset), s = fx_sin(angle_offset);
    fx turned_x = fx_mul(dx, c) - fx_mul(dy, s), turned_y = fx_mul(dx, s) + fx_mul(dy, c);
    struct Actor *shot = actor_spawn(type, actor->x + turned_x / 4, actor->y + turned_y / 4);
    if (shot == NULL) return;
    shot->vx = fx_mul(turned_x, actor_info[type].speed);
    shot->vy = fx_mul(turned_y, actor_info[type].speed);
    sound_play(SND_ENEMY_SHOT);
}

static void explode(struct Actor *source) {
    source->state = ST_DEAD;
    actor_spawn(T_BLAST, source->x, source->y);
    sound_play(SND_BLAST);
    for (int i = 0; i < ACTORS_MAX; i++) {
        struct Actor *actor = &world.actors[i];
        if (!actor_is_target(actor)) continue;
        fx distance = fx_length(actor->x - source->x, actor->y - source->y);
        if (distance < BLAST_RANGE && world_visible(source->x, source->y, actor->x, actor->y)) {
            actor_damage(actor, fx_mul(actor_info[T_CAPACITOR].damage, FX1 - fx_div(distance, BLAST_RANGE)) + 8);
        }
    }
    fx distance = fx_length(player.x - source->x, player.y - source->y);
    if (distance < BLAST_RANGE && world_visible(source->x, source->y, player.x, player.y)) {
        player_damage(fx_mul(actor_info[T_CAPACITOR].damage / 2, FX1 - fx_div(distance, BLAST_RANGE)));
    }
}

/** A Dangling Pointer that was hit points somewhere else: jump to a free cell nearby */
static void relocate(struct Actor *actor) {
    for (int attempt = 0; attempt < 8; attempt++) {
        int x = (actor->x >> 16) + game_random(7) - 3, y = (actor->y >> 16) + game_random(7) - 3;
        if (world_solid(x, y) || world.door_at[CELL(x, y)] != 0) continue;
        fx to_x = (x << 16) + FX1 / 2, to_y = (y << 16) + FX1 / 2;
        if (!world_visible(actor->x, actor->y, to_x, to_y)) continue;
        fx from_x = actor->x, from_y = actor->y;
        if (fx_length(player.x - to_x, player.y - to_y) > FX(1, 500) && try_position(actor, to_x, to_y)) {
            actor_spawn(T_SPARK, from_x, from_y);
            return;
        }
    }
}

static void split(const struct Actor *parent) {
    for (int side = -1; side <= 1; side += 2) {
        fx x = parent->x + side * FX(0, 230), y = parent->y;
        if (world_blocked(x, y, actor_info[T_FORKLET].radius)) x = parent->x;
        struct Actor *child = actor_spawn(T_FORKLET, x, y);
        if (child == NULL) return;
        child->state = ST_CHASE;
        world.enemies++;
    }
}

void actor_damage(struct Actor *actor, int damage) {
    if (!actor_is_target(actor) || damage <= 0) return;
    actor->hp -= damage;
    if (actor->type == T_CAPACITOR) {
        if (actor->hp <= 0) explode(actor);
        return;
    }
    if (actor->hp <= 0) {
        actor->hp = 0;
        actor->state = ST_DYING;
        actor->timer = DYING_TICKS;
        world.kills++;
        sound_play(SND_ENEMY_DEAD);
        return;
    }
    sound_play(SND_ENEMY_HURT);
    // The boss shrugs off most hits
    if (actor->type == T_BLOATWARE && damage < 40) {
        if (actor->state == ST_IDLE) actor->state = ST_CHASE;
        return;
    }
    actor->state = ST_HURT;
    actor->timer = HURT_TICKS;
}

static void attack(struct Actor *actor, bool sees_player, fx distance) {
    int damage = actor_info[actor->type].damage;
    switch (actor->type) {
        case T_POINTER:
            if (sees_player) shoot(actor, T_BOLT, 0);
            break;
        case T_BLOATWARE:
            if (game_random(3) == 0 && actors_alive(T_ORPHAN) < BOSS_ORPHANS) {
                struct Actor *child = actor_spawn(T_ORPHAN, actor->x, actor->y);
                if (child != NULL) {
                    child->state = ST_CHASE;
                    world.enemies++;
                }
            } else if (sees_player) {
                for (int i = -1; i <= 1; i++) shoot(actor, T_SPAM, i * 110);
            }
            break;
        default:
            if (sees_player && distance < MELEE_RANGE + FX(0, 250)) player_damage(damage);
            break;
    }
}

static void think(struct Actor *actor) {
    fx distance = fx_length(player.x - actor->x, player.y - actor->y);
    bool sees_player = distance < SIGHT_RANGE && world_visible(actor->x, actor->y, player.x, player.y);
    if (actor->cooldown > 0) actor->cooldown--;

    switch (actor->state) {
        case ST_IDLE:
            if (sees_player) {
                actor->state = ST_CHASE;
                sound_play(SND_ALERT);
            }
            break;

        case ST_CHASE: {
            bool shooter = actor->type == T_POINTER || actor->type == T_BLOATWARE;
            if (actor->cooldown == 0 && (shooter ? sees_player : sees_player && distance < MELEE_RANGE)) {
                actor->state = ST_ATTACK;
                actor->timer = ATTACK_TICKS;
                break;
            }
            fx speed = actor_info[actor->type].speed;
            if (actor->type == T_BLOATWARE && actor->age > BOSS_GROW_TIME / 2) speed /= 2; // too big to run
            // Shooters keep some distance
            if (!(actor->type == T_POINTER && sees_player && distance < FX(3, 500))) chase(actor, sees_player, speed);
            break;
        }

        case ST_ATTACK:
            if (--actor->timer == ATTACK_HIT) attack(actor, sees_player, distance);
            if (actor->timer <= 0) {
                actor->state = ST_CHASE;
                actor->cooldown = actor->type == T_POINTER ? 25 + game_random(35) : actor->type == T_BLOATWARE ? 28 : 10;
            }
            break;

        case ST_HURT:
            if (--actor->timer <= 0) {
                actor->state = ST_CHASE;
                if (actor->type == T_POINTER) relocate(actor);
            }
            break;

        case ST_DYING:
            if (--actor->timer <= 0) {
                actor->state = ST_DEAD;
                if (actor->type == T_FORKER) split(actor);
            }
            break;
        default:
            break;
    }
}

static void fly(struct Actor *shot) {
    shot->x += shot->vx;
    shot->y += shot->vy;
    fx reach = PLAYER_RADIUS + actor_info[shot->type].radius;
    if (fx_abs(player.x - shot->x) < reach && fx_abs(player.y - shot->y) < reach) {
        player_damage(actor_info[shot->type].damage);
    } else if (!world_blocked(shot->x, shot->y, FX(0, 50)) && shot->age < 10 * TICKS_PER_SECOND) {
        return; // still flying
    }
    fx x = shot->x - shot->vx, y = shot->y - shot->vy;
    shot->type = T_NONE;
    actor_spawn(T_SPARK, x, y);
}

void actors_tick(void) {
    for (int i = 0; i < ACTORS_MAX; i++) {
        struct Actor *actor = &world.actors[i];
        if (actor->type == T_NONE) continue;
        if (actor->state != ST_IDLE || actor->type != T_BLOATWARE) actor->age++;
        if (actor_is_enemy(actor)) think(actor);
        else if (actor->type == T_BOLT || actor->type == T_SPAM) fly(actor);
        else if (actor->type == T_SPARK && actor->age >= 9) actor->type = T_NONE;
        else if (actor->type == T_BLAST && actor->age >= 16) actor->type = T_NONE;
    }
}

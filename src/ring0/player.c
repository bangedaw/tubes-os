#include "game.h"

struct Player player;

#define WALK_ACCELERATION FX(0, 18)
#define TURN_MAX          44 // angle units per tick
#define STAT_MAX          100
#define CYCLES_MAX        200
#define CHARGE_FACTOR     3

static const struct {
    int damage, pellets, cost, cooldown;
    fx range;
} weapon_info[W_COUNT] = {
    [W_POKE]      = {20, 1, 0, 14, FX(1, 300)},
    [W_INTERRUPT] = {15, 1, 1, 10, FX(40, 0)},
    [W_BURST]     = {12, 5, 4, 26, FX(40, 0)},
};

void player_reset(void) {
    memset(&player, 0, sizeof(player));
    player.ram = STAT_MAX;
    player.cycles = 50;
    player.weapons = (1 << W_POKE) | (1 << W_INTERRUPT);
    player.weapon = W_INTERRUPT;
}

void player_enter_level(void) {
    player.x = (world.start_x << 16) + FX1 / 2;
    player.y = (world.start_y << 16) + FX1 / 2;
    player.angle = world.start_angle;
    player.vx = player.vy = 0;
    player.turn = 0;
    player.keys = 0;
    player.cooldown = player.hold = player.bob = 0;
    player.flash_hurt = player.flash_item = player.muzzle = 0;
}

void player_damage(int damage) {
    if (player.ram <= 0 || damage <= 0) return;
    if (game.difficulty == 0) damage = (damage + 1) / 2;
    if (game.difficulty == 2) damage = damage * 3 / 2;
    int absorbed = damage / 2 < player.cache ? damage / 2 : player.cache;
    player.cache -= absorbed;
    player.ram -= damage - absorbed;
    player.flash_hurt = 14;
    if (player.ram <= 0) {
        player.ram = 0;
        sound_play(SND_DEAD);
    } else {
        sound_play(SND_HURT);
    }
}

/* ================================== movement ================================= */

static bool blocked(fx x, fx y) {
    if (world_blocked(x, y, PLAYER_RADIUS)) return true;
    for (int i = 0; i < ACTORS_MAX; i++) {
        const struct Actor *actor = &world.actors[i];
        if (!actor_is_target(actor) && actor->type != T_LAMP) continue;
        fx reach = PLAYER_RADIUS + actor_info[actor->type].radius;
        if (fx_abs(actor->x - x) >= reach || fx_abs(actor->y - y) >= reach) continue;
        // Never lock the player in: moving away from an overlapping creature is fine
        if (fx_length(actor->x - x, actor->y - y) <= fx_length(actor->x - player.x, actor->y - player.y)) return true;
    }
    return false;
}

static void move(const struct Controls *controls) {
    // Turning speeds up while the key is held: precise taps, quick turns
    int turn = (controls->turn_right ? 1 : 0) - (controls->turn_left ? 1 : 0);
    if (turn == 0) player.turn = 0;
    else {
        player.turn += turn * 9;
        if (player.turn * turn < 0) player.turn = turn * 9;
        if (player.turn > TURN_MAX) player.turn = TURN_MAX;
        if (player.turn < -TURN_MAX) player.turn = -TURN_MAX;
    }
    player.angle = (player.angle + player.turn + controls->mouse_turn) & (ANGLE_FULL - 1);

    fx forward = (controls->forward ? WALK_ACCELERATION : 0) - (controls->back ? WALK_ACCELERATION : 0);
    fx strafe = (controls->right ? WALK_ACCELERATION : 0) - (controls->left ? WALK_ACCELERATION : 0);
    if (forward != 0 && strafe != 0) { // diagonal is not faster
        forward = forward * 7 / 10;
        strafe = strafe * 7 / 10;
    }
    fx c = fx_cos(player.angle), s = fx_sin(player.angle);
    player.vx += fx_mul(forward, c) - fx_mul(strafe, s);
    player.vy += fx_mul(forward, s) + fx_mul(strafe, c);
    player.vx -= player.vx / 6; // friction, limits the speed to about 0.1 cells per tick
    player.vy -= player.vy / 6;
    if (fx_abs(player.vx) < 60) player.vx = 0;
    if (fx_abs(player.vy) < 60) player.vy = 0;

    // One axis at a time, so that the player slides along walls
    if (!blocked(player.x + player.vx, player.y)) player.x += player.vx;
    else player.vx = 0;
    if (!blocked(player.x, player.y + player.vy)) player.y += player.vy;
    else player.vy = 0;

    fx speed = fx_length(player.vx, player.vy);
    if (speed > FX(0, 20)) player.bob += speed >> 6;

    // Tahan Posisi: standing still charges the next shot
    if (speed > FX(0, 12) || forward != 0 || strafe != 0) player.hold = 0;
    else if (player.hold < HOLD_TICKS && ++player.hold == HOLD_TICKS) sound_play(SND_CHARGED);
}

/* =================================== shooting ================================= */

static void fire_ray(int angle, fx range, int damage) {
    fx c = fx_cos(angle), s = fx_sin(angle);
    struct RayHit wall;
    world_cast(player.x, player.y, c, s, &wall);
    fx nearest = wall.dist < range ? wall.dist : range;
    struct Actor *target = NULL;
    for (int i = 0; i < ACTORS_MAX; i++) {
        struct Actor *actor = &world.actors[i];
        if (!actor_is_target(actor)) continue;
        fx dx = actor->x - player.x, dy = actor->y - player.y;
        fx ahead = fx_mul(dx, c) + fx_mul(dy, s);
        fx aside = fx_abs(fx_mul(dy, c) - fx_mul(dx, s));
        if (ahead <= 0 || ahead >= nearest || aside > actor_info[actor->type].radius + FX(0, 60)) continue;
        nearest = ahead;
        target = actor;
    }
    if (target == NULL && wall.dist > range) return;
    fx stop = nearest - FX(0, 120);
    actor_spawn(T_SPARK, player.x + fx_mul(c, stop), player.y + fx_mul(s, stop));
    if (target != NULL) actor_damage(target, damage);
}

static void fire(void) {
    int cost = weapon_info[player.weapon].cost;
    if (player.cycles < cost) {
        game_message("CYCLE HABIS");
        player.weapon = player.cycles > 0 ? W_INTERRUPT : W_POKE;
        player.cooldown = 10;
        return;
    }
    player.cycles -= cost;
    player.cooldown = weapon_info[player.weapon].cooldown;
    int damage = weapon_info[player.weapon].damage;
    if (player.hold >= HOLD_TICKS) damage *= CHARGE_FACTOR;
    player.hold = 0;

    int pellets = weapon_info[player.weapon].pellets;
    for (int i = 0; i < pellets; i++) {
        int spread = pellets > 1 ? (i - pellets / 2) * 28 + game_random(17) - 8 : 0;
        fire_ray(player.angle + spread, weapon_info[player.weapon].range, damage);
    }
    if (player.weapon == W_POKE) {
        sound_play(SND_POKE);
        return;
    }
    player.muzzle = 3;
    sound_play(player.weapon == W_BURST ? SND_BURST : SND_SHOT);
    actors_alert();
}

/* ==================================== items =================================== */

static bool gain(int *stat, int amount, int limit) {
    if (*stat >= limit) return false;
    *stat = *stat + amount > limit ? limit : *stat + amount;
    return true;
}

static bool pick_up(int type) {
    switch (type) {
        case T_RAM:     if (!gain(&player.ram, 15, STAT_MAX)) return false; game_message("RAM +15"); break;
        case T_RAM_BIG: if (!gain(&player.ram, 40, STAT_MAX)) return false; game_message("RAM +40"); break;
        case T_CACHE:   if (!gain(&player.cache, 50, STAT_MAX)) return false; game_message("CACHE +50"); break;
        case T_CYCLE:   if (!gain(&player.cycles, 25, CYCLES_MAX)) return false; game_message("CYCLE +25"); break;
        case T_BURST:
            player.weapons |= 1 << W_BURST;
            player.weapon = W_BURST;
            gain(&player.cycles, 20, CYCLES_MAX);
            game_message("DAPAT BURST! TEKAN 3");
            break;
        case T_KEY_R: player.keys |= 1; game_message("IZIN BACA (R) DIDAPAT"); break;
        case T_KEY_W: player.keys |= 2; game_message("IZIN TULIS (W) DIDAPAT"); break;
        case T_KEY_X: player.keys |= 4; game_message("IZIN EKSEKUSI (X) DIDAPAT"); break;
        default: return false;
    }
    sound_play(type >= T_KEY_R ? SND_KEY : SND_ITEM);
    player.flash_item = 6;
    return true;
}

bool player_tick(const struct Controls *controls) {
    if (player.flash_hurt > 0) player.flash_hurt--;
    if (player.flash_item > 0) player.flash_item--;
    if (player.muzzle > 0) player.muzzle--;
    if (player.cooldown > 0) player.cooldown--;
    if (player.ram <= 0) return false;

    move(controls);

    if (controls->weapon >= 1 && controls->weapon <= W_COUNT && player.cooldown == 0 &&
        (player.weapons & (1 << (controls->weapon - 1)))) player.weapon = controls->weapon - 1;
    if (controls->fire && player.cooldown == 0) fire();

    for (int i = 0; i < ACTORS_MAX; i++) {
        struct Actor *actor = &world.actors[i];
        if (actor->type < T_RAM || actor->type > T_KEY_X) continue;
        fx reach = PLAYER_RADIUS + actor_info[actor->type].radius;
        if (fx_abs(actor->x - player.x) < reach && fx_abs(actor->y - player.y) < reach && pick_up(actor->type)) {
            actor->type = T_NONE;
            world.items_taken++;
        }
    }

    if (!controls->use) return false;
    int lock = 0;
    switch (world_use(player.x, player.y, player.angle, player.keys, &lock)) {
        case USE_LOCKED:
            sound_play(SND_LOCKED);
            game_message(lock == 1 ? "PERLU IZIN BACA (R)" : lock == 2 ? "PERLU IZIN TULIS (W)" : "PERLU IZIN EKSEKUSI (X)");
            return false;
        case USE_EXIT:
            if (actors_alive(T_BLOATWARE) > 0) {
                sound_play(SND_LOCKED);
                game_message("THE BLOATWARE MASIH BERJALAN");
                return false;
            }
            return true;
        default:
            return false;
    }
}

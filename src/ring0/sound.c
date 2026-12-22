#include "game.h"

/*
 * The PC speaker plays one square wave at a time. An effect replaces a running effect of
 * the same or lower priority, and any effect hides the music, which keeps its place.
 */

bool music_on = true;

struct Effect {
    uint8_t length;     // ticks
    uint16_t from, to;  // the pitch slides between these frequencies
    uint8_t wobble;     // alternate with a pitch this many percent lower
};

static const struct Effect effects[SND_COUNT] = {
    [SND_STEP_MENU]  = {2, 660, 880, 0},     [SND_DOOR]       = {10, 90, 190, 20},
    [SND_LOCKED]     = {8, 160, 120, 30},    [SND_ITEM]       = {5, 700, 1300, 0},
    [SND_ALERT]      = {8, 240, 420, 25},    [SND_POKE]       = {4, 500, 240, 0},
    [SND_SHOT]       = {5, 1500, 260, 0},    [SND_BURST]      = {8, 1100, 110, 35},
    [SND_ENEMY_SHOT] = {7, 420, 900, 15},    [SND_ENEMY_HURT] = {5, 380, 250, 30},
    [SND_ENEMY_DEAD] = {13, 460, 70, 30},    [SND_CHARGED]    = {5, 990, 1980, 0},
    [SND_KEY]        = {14, 520, 1560, 33},  [SND_BLAST]      = {16, 210, 40, 45},
    [SND_HURT]       = {6, 200, 130, 20},    [SND_DEAD]       = {40, 400, 45, 25},
    [SND_WIN]        = {40, 330, 1320, 25},
};

static enum Sound current;
static int position;

/* Original tunes. One letter per eighth note: a-g / A-G = low / high octave, '.' = hold, ' ' = rest */
static const char *const tunes[LEVEL_COUNT + 1] = {
    "a e c e a e d . f c a c e . b . a e c e A . e . g d b d e . . . ",  // Userland: calm arpeggios
    "d d a . d d f . c c g . c c e . b b f . b b d . a a e . c . d . ",  // Jalur Bus: a steady pulse
    "e . b . e . c . e . b . d . a . f . c . f . d . e . . . b . . . ",  // Ring 0: slow and low
    "a c e A . e c . f a c f . c a . g b d G . d b . a . e . a . . . ",  // title
};
static const uint8_t tune_speed[LEVEL_COUNT + 1] = {5, 4, 7, 6}; // ticks per eighth note
static int track = -1, note_index, note_ticks, note_pitch;

void sound_play(enum Sound sound) {
    if (current != SND_NONE && sound < current) return;
    current = sound;
    position = 0;
}

void sound_music(int new_track) {
    if (new_track == track) return;
    track = new_track;
    note_index = note_ticks = note_pitch = 0;
}

static int pitch(char note) {
    static const uint16_t low[7] = {110, 123, 131, 147, 165, 175, 196}; // a b c d e f g
    if (note >= 'a' && note <= 'g') return low[note - 'a'];
    if (note >= 'A' && note <= 'G') return low[note - 'A'] * 2;
    return 0;
}

static int music_tick(void) {
    if (track < 0 || track > LEVEL_COUNT) return 0;
    if (note_ticks == 0) {
        char note = tunes[track][note_index];
        if (note != '.') note_pitch = pitch(note);
        note_index++;
        if (tunes[track][note_index] == '\0') note_index = 0;
    }
    note_ticks = (note_ticks + 1) % tune_speed[track];
    return note_pitch;
}

int sound_tick(void) {
    int music = music_tick();
    if (current == SND_NONE) return music_on ? music : 0;

    const struct Effect *effect = &effects[current];
    int frequency = effect->from + ((int) effect->to - effect->from) * position / effect->length;
    if (effect->wobble != 0 && position % 2 == 1) frequency -= frequency * effect->wobble / 100;
    if (++position >= effect->length) current = SND_NONE;
    return frequency;
}

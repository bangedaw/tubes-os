#ifndef RING0_FIXED_H
#define RING0_FIXED_H

#include <stdint.h>

/*
 * 16.16 fixed-point numbers. The kernel does not save FPU state and user programs are
 * built with -mgeneral-regs-only, so the game never uses float.
 * Unit in the world: 1.0 = one map cell.
 */
typedef int32_t fx;

#define FX1    65536
#define FX_MAX 0x7FFFFFFF
#define FX(whole, thousandths) ((fx) (((whole) * 1000 + (thousandths)) * 8192LL / 125))

static inline fx fx_mul(fx a, fx b) {
    return (fx) (((int64_t) a * b) >> 16);
}

static inline fx fx_abs(fx a) {
    return a < 0 ? -a : a;
}

/** a / b. Saturates instead of raising a CPU exception (also for b = 0). */
static inline fx fx_div(fx a, fx b) {
    uint32_t ua = a < 0 ? 0u - (uint32_t) a : (uint32_t) a;
    uint32_t ub = b < 0 ? 0u - (uint32_t) b : (uint32_t) b;
    if ((ua >> 15) >= ub) return (a ^ b) < 0 ? -FX_MAX : FX_MAX;
#if defined(__i386__)
    // gcc would call __divdi3 (libgcc, not linked) for a 64-bit division
    int32_t quotient, remainder;
    __asm__("idivl %4" : "=a"(quotient), "=d"(remainder)
                       : "0"((uint32_t) a << 16), "1"(a >> 16), "rm"(b) : "cc");
    (void) remainder;
    return quotient;
#else
    return (fx) ((int64_t) a * FX1 / b);
#endif
}

/** Distance estimate, at most 7% off: good enough for ranges and steering */
static inline fx fx_length(fx x, fx y) {
    x = fx_abs(x);
    y = fx_abs(y);
    return x > y ? x + (y >> 2) + (y >> 3) : y + (x >> 2) + (x >> 3);
}

/* Angles: 4096 = full turn, 0 = east, 1024 = south (y grows downwards on the map) */
#define ANGLE_FULL    4096
#define ANGLE_QUARTER 1024

extern const fx *sine_table; // 5120 entries from the asset pack

static inline fx fx_sin(int angle) { return sine_table[angle & (ANGLE_FULL - 1)]; }
static inline fx fx_cos(int angle) { return sine_table[(angle & (ANGLE_FULL - 1)) + ANGLE_QUARTER]; }

#endif

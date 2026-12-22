#ifndef _VIDEO_H
#define _VIDEO_H

#include <stdint.h>
#include <stdbool.h>
#include "header/stdlib/syscall.h"

/**
 * VGA graphics driver: switches between the 80x25 text console and the linear
 * 320x200 256-colour mode (13h) by programming the VGA registers directly.
 *
 * The screen has at most one owner process. The kernel gives the text console back
 * automatically when the owner exits, however it exits (see process_exit).
 */

#define VIDEO_MEMORY_OFFSET ((uint8_t*) (0xC0000000 + 0xA0000))

/** @return true while a process shows graphics (text output only goes to the shadow buffer) */
bool video_is_graphics(void);

/**
 * Enter graphics mode on behalf of a process.
 * @return false if another process already owns the screen
 */
bool video_acquire(uint32_t pid);

/** Return to the text console if pid owns the screen, otherwise do nothing */
void video_release(uint32_t pid);

/** Return to the text console no matter who owns the screen (kernel panic, shutdown) */
void video_force_text(void);

/** @return true if pid owns the screen and may draw */
bool video_owned_by(uint32_t pid);

/** Copy a full VIDEO_FRAME_SIZE frame to the screen */
void video_blit(const uint8_t *frame);

/** Load VIDEO_PALETTE_SIZE bytes: 256 x (red, green, blue), 6 bits per channel */
void video_set_palette(const uint8_t *palette);

#endif

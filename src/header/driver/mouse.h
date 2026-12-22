#ifndef _MOUSE_H
#define _MOUSE_H

#include <stdint.h>
#include <stdbool.h>
#include "header/stdlib/syscall.h"

/**
 * PS/2 mouse (second channel of the 8042 keyboard controller, IRQ 12).
 * Movement is summed up between two reads.
 */

/** Detect and enable the mouse. @return false if there is none (everything else keeps working) */
bool mouse_init(void);

/** IRQ 12 handler */
void mouse_isr(void);

/** Movement since the last call and the current buttons */
void mouse_read(struct MouseState *state);

#endif

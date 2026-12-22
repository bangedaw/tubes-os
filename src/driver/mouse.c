#include "header/driver/mouse.h"
#include "header/cpu/portio.h"
#include "header/cpu/interrupt.h"

#define PS2_DATA    0x60
#define PS2_STATUS  0x64
#define PS2_COMMAND 0x64

#define STATUS_OUTPUT_FULL 0x01 // a byte is waiting for us
#define STATUS_INPUT_FULL  0x02 // the controller is still busy with our last byte
#define STATUS_FROM_MOUSE  0x20

#define CONFIG_MOUSE_IRQ      0x02
#define CONFIG_MOUSE_DISABLED 0x20

#define MOUSE_SET_DEFAULTS 0xF6
#define MOUSE_ENABLE       0xF4
#define MOUSE_ACK          0xFA

#define PACKET_ALWAYS_SET 0x08
#define PACKET_X_NEGATIVE 0x10
#define PACKET_Y_NEGATIVE 0x20
#define PACKET_OVERFLOW   0xC0

static struct MouseState current;
static uint8_t packet[3];
static uint8_t packet_length = 0;

static bool wait_writable(void) {
    for (int i = 0; i < 100000; i++) {
        if (!(in(PS2_STATUS) & STATUS_INPUT_FULL)) return true;
    }
    return false;
}

static bool wait_readable(void) {
    for (int i = 0; i < 100000; i++) {
        if (in(PS2_STATUS) & STATUS_OUTPUT_FULL) return true;
    }
    return false;
}

static bool controller_command(uint8_t command) {
    if (!wait_writable()) return false;
    out(PS2_COMMAND, command);
    return true;
}

static bool mouse_command(uint8_t command) {
    if (!controller_command(0xD4) || !wait_writable()) return false; // next byte goes to the mouse
    out(PS2_DATA, command);
    return wait_readable() && in(PS2_DATA) == MOUSE_ACK;
}

static bool enable(void) {
    if (!controller_command(0xA8)) return false; // enable the second channel
    if (!controller_command(0x20) || !wait_readable()) return false;
    uint8_t config = in(PS2_DATA);
    config = (config | CONFIG_MOUSE_IRQ) & ~CONFIG_MOUSE_DISABLED;
    if (!controller_command(0x60) || !wait_writable()) return false;
    out(PS2_DATA, config);
    return mouse_command(MOUSE_SET_DEFAULTS) && mouse_command(MOUSE_ENABLE);
}

bool mouse_init(void) {
    // The replies must be read here, not by the keyboard interrupt handler
    __asm__ volatile("cli");
    while (in(PS2_STATUS) & STATUS_OUTPUT_FULL) (void) in(PS2_DATA);
    bool found = enable();
    if (found) {
        out(PIC2_DATA, in(PIC2_DATA) & ~(1 << (IRQ_MOUSE - 8)));
        out(PIC1_DATA, in(PIC1_DATA) & ~(1 << IRQ_CASCADE));
    }
    __asm__ volatile("sti");
    return found;
}

void mouse_isr(void) {
    uint8_t status = in(PS2_STATUS);
    if (!(status & STATUS_OUTPUT_FULL) || !(status & STATUS_FROM_MOUSE)) return;
    uint8_t data = in(PS2_DATA);

    // Bit 3 of the first byte is always 1: find the start again after a lost byte
    if (packet_length == 0 && !(data & PACKET_ALWAYS_SET)) return;
    packet[packet_length++] = data;
    if (packet_length < 3) return;
    packet_length = 0;

    current.buttons = packet[0] & 0x07;
    if (packet[0] & PACKET_OVERFLOW) return;
    current.dx += packet[1] - ((packet[0] & PACKET_X_NEGATIVE) ? 256 : 0);
    current.dy -= packet[2] - ((packet[0] & PACKET_Y_NEGATIVE) ? 256 : 0); // the mouse counts up as positive
}

void mouse_read(struct MouseState *state) {
    *state = current;
    current.dx = 0;
    current.dy = 0;
}

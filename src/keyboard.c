#include "header/driver/keyboard.h"
#include "header/cpu/portio.h"

// Peta konversi Scancode Set 1 ke ASCII (tanpa Shift)
const char keyboard_scancode_1_to_ascii_map[128] = {
    0,   27,  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
    0,   'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
    0,   '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0,
    '*', 0, ' ', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, '7', '8', '9', '-', '4', '5', '6', '+', '1', '2', '3', '0', '.'
};

// Peta konversi Scancode Set 1 ke ASCII (dengan Shift)
const char keyboard_scancode_1_to_ascii_map_shifted[128] = {
    0,   27,  '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
    0,   'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
    0,   '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0,
    '*', 0, ' ', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, '7', '8', '9', '-', '4', '5', '6', '+', '1', '2', '3', '0', '.'
};


// State global untuk driver keyboard
static struct KeyboardDriverState keyboard_state = {
    .lshift_pressed = false,
    .rshift_pressed = false,
    .ctrl_pressed = false,
    .keyboard_input_on = false,
    .buffer = {0},
    .read_index = 0,
    .write_index = 0,
};


static void keyboard_buffer_push(char c) {
    uint16_t next_write_index = (keyboard_state.write_index + 1) % KEYBOARD_BUFFER_SIZE;
    if (next_write_index != keyboard_state.read_index) {
        keyboard_state.buffer[keyboard_state.write_index] = c;
        keyboard_state.write_index = next_write_index;
    }
}

static void keyboard_handle_extended(uint8_t scancode) {
    switch (scancode) {
        case SCANCODE_CTRL_PRESSED:  keyboard_state.ctrl_pressed = true;  break; // right ctrl
        case SCANCODE_CTRL_RELEASED: keyboard_state.ctrl_pressed = false; break;
        case SCANCODE_EXT_ARROW_UP:    keyboard_buffer_push(KEY_ARROW_UP);    break;
        case SCANCODE_EXT_ARROW_DOWN:  keyboard_buffer_push(KEY_ARROW_DOWN);  break;
        case SCANCODE_EXT_ARROW_LEFT:  keyboard_buffer_push(KEY_ARROW_LEFT);  break;
        case SCANCODE_EXT_ARROW_RIGHT: keyboard_buffer_push(KEY_ARROW_RIGHT); break;
        default: break; // other extended keys (home, end, keypad enter, ...) are ignored
    }
}

void keyboard_isr(void) {
    uint8_t scancode = in(KEYBOARD_DATA_PORT);

    if (scancode == SCANCODE_EXTENDED_PREFIX) {
        keyboard_state.extended_scancode = true;
        return;
    }
    if (keyboard_state.extended_scancode) {
        // Without this, arrow keys were decoded as keypad digits ("up" printed '8')
        keyboard_state.extended_scancode = false;
        if (keyboard_state.keyboard_input_on) keyboard_handle_extended(scancode);
        return;
    }

    if (keyboard_state.keyboard_input_on) {
        switch (scancode) {
            case SCANCODE_CAPSLOCK:
                keyboard_state.capslock_on = !keyboard_state.capslock_on;
                break;
            case SCANCODE_LSHIFT_PRESSED:
                keyboard_state.lshift_pressed = true;
                break;
            case SCANCODE_LSHIFT_RELEASED:
                keyboard_state.lshift_pressed = false;
                break;
            case SCANCODE_RSHIFT_PRESSED:
                keyboard_state.rshift_pressed = true;
                break;
            case SCANCODE_RSHIFT_RELEASED:
                keyboard_state.rshift_pressed = false;
                break;
            case SCANCODE_CTRL_PRESSED:
                keyboard_state.ctrl_pressed = true;
                break;
            case SCANCODE_CTRL_RELEASED:
                keyboard_state.ctrl_pressed = false;
                break;
            default:
                // Proses hanya 'make code' (key press), abaikan 'break code' (key release)
                if (scancode < 0x80) {
                    bool shift = keyboard_state.lshift_pressed || keyboard_state.rshift_pressed;
                    char ascii = shift ? keyboard_scancode_1_to_ascii_map_shifted[scancode]
                                       : keyboard_scancode_1_to_ascii_map[scancode];
                    if (ascii == 0) break;

                    bool is_letter = (ascii >= 'a' && ascii <= 'z') || (ascii >= 'A' && ascii <= 'Z');
                    if (is_letter && keyboard_state.ctrl_pressed) {
                        ascii &= 0x1F; // Ctrl+A..Z -> 0x01..0x1A (Ctrl+C = 0x03)
                        if (ascii == KEY_CTRL_C && keyboard_state.intercept_ctrl_c) {
                            keyboard_state.ctrl_c_pending = true; // delivered as a signal
                            break;
                        }
                    } else if (is_letter && keyboard_state.capslock_on) {
                        ascii ^= 0x20; // Caps Lock inverts letter case (Shift+Caps = lower)
                    }
                    keyboard_buffer_push(ascii);
                }
                break;
        }
    }
}

void keyboard_state_activate(void) {
    keyboard_state.keyboard_input_on = true;
}

void keyboard_state_deactivate(void) {
    keyboard_state.keyboard_input_on = false;
}

bool keyboard_has_input(void) {
    return keyboard_state.read_index != keyboard_state.write_index;
}

void keyboard_set_ctrl_c_intercept(bool enable) {
    keyboard_state.intercept_ctrl_c = enable;
    if (!enable) keyboard_state.ctrl_c_pending = false;
}

bool keyboard_take_ctrl_c(void) {
    bool pending = keyboard_state.ctrl_c_pending;
    keyboard_state.ctrl_c_pending = false;
    return pending;
}

void get_keyboard_buffer(char *buf) {
    if (keyboard_state.read_index != keyboard_state.write_index) {
        *buf = keyboard_state.buffer[keyboard_state.read_index];
        keyboard_state.read_index = (keyboard_state.read_index + 1) % KEYBOARD_BUFFER_SIZE;
    } else {
        *buf = 0; // Buffer kosong
    }
}
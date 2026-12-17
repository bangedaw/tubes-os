#include "header/driver/speaker.h"
#include "header/cpu/portio.h"
#include "header/scheduler/scheduler.h"

void speaker_play_sound(uint32_t frequency) {
    uint32_t div;
    uint8_t tmp;
 
    div = 1193180 / frequency;
    
    out(0x43, 0xB6);
    out(0x42, (uint8_t) (div) );
    out(0x42, (uint8_t) (div >> 8));
 
    tmp = in(0x61);
    if (tmp != (tmp | 3)) {
        out(0x61, tmp | 3);
    }
}
 
void speaker_nosound() {
    uint8_t tmp = in(0x61) & 0xFC;
    out(0x61, tmp);
}
 
// Boot beep: runs before the timer is enabled, so it has to busy-wait
void speaker_beep() {
    speaker_play_sound(500);
    for (volatile int i = 0; i < 5000000; i++);
    speaker_nosound();
}

void speaker_tone(uint32_t frequency, uint32_t duration_ms) {
    // Frequencies below ~19 Hz overflow the 16-bit PIT divisor
    if (frequency >= 20) {
        speaker_play_sound(frequency);
    }

    // Timer based wait: accurate on any CPU speed and does not freeze other processes
    scheduler_sleep_ms(duration_ms);

    speaker_nosound();
}

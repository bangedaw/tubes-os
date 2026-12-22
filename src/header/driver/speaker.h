#ifndef _SPEAKER_H
#define _SPEAKER_H

#include <stdint.h>

/**
 * Membunyikan speaker dengan frekuensi tertentu (Hz)
 * @param frequency Frekuensi suara (contoh: 440 untuk nada A)
 */
void speaker_play_sound(uint32_t frequency);

/**
 * Mematikan speaker
 */
void speaker_nosound();

/**
 * Bunyi 'beep' pendek
 */
void speaker_beep();

/**
 * Bunyikan nada selama duration_ms milidetik (berbasis timer, butuh scheduler aktif).
 * @param pid         Proses yang membunyikan nada
 * @param frequency   Frekuensi (Hz), 0 berarti diam (rest)
 * @param duration_ms Durasi dalam milidetik
 */
void speaker_tone(uint32_t pid, uint32_t frequency, uint32_t duration_ms);

/** Ganti nada tanpa menunggu. Nada terus berbunyi sampai diganti; 0 = diam */
void speaker_set(uint32_t pid, uint32_t frequency);

/** Matikan speaker jika nadanya milik proses pid (dipanggil saat proses berakhir) */
void speaker_release(uint32_t pid);

#endif
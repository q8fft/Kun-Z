/* sound.h - the game's sound driver (16K PRG bank 5) as C.
 *
 * The driver is a small interpreter: eight tracks (0-3 music on pulse 1,
 * pulse 2, triangle and noise; 4-7 sound effects on the same channels) read
 * byte streams and write the 2A03. Its whole state is $0720-$07FF plus the
 * scratch bytes $00-$03, so the port works on a RAM image and is used twice:
 *   - on a copy of the machine's RAM, beside the ROM routine, where every RAM
 *     byte and every APU write must match (shadow verification);
 *   - on RAM of its own, as the player of content music and sounds (music.h),
 *     which the machine never sees.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct EngSound {
    uint8_t *ram;                                       /* 2 KiB image */
    uint8_t (*rd)(void *user, uint16_t addr);           /* track data, $8000 and up */
    void    (*apu)(void *user, uint16_t addr, uint8_t v);
    void    *user;
    void    (*started)(void *user, uint8_t track);      /* optional: a request started this track */
    void    (*read)(void *user, uint8_t track, uint16_t addr);  /* optional: the event at addr was read and done */
} EngSound;

/* State a player's owner looks at. */
enum {
    SND_MUSIC = 0x0720,         /* current music id; +4..7: priority held by SFX track 4-7 */
    SND_TRACK = 0x0730,         /* +track: status, 0 = silent */
    SND_FLAGS = 0x07FE,         /* 80 ready, 40 music paused, 02 music playing */
    SND_ID    = 0x07FF,         /* the id being requested */
};

void eng_sound_request(const EngSound *s);              /* 0A:8026; the id is in $07FF */
void eng_sound_update(const EngSound *s);               /* 0A:8196; once per frame */
/* Start the sound whose header is at `header`, with the rules of a request
 * (priorities, APU enable), without an entry in the id table. */
void eng_sound_start(const EngSound *s, uint16_t header);

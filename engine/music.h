/* music.h - content music and sounds, played by the game's own sound driver.
 *
 * content/music/<key>.song and content/sounds/<key>.sound are text files
 * (formats in their README.md). They are compiled into the driver's stream
 * format and played by its C port (sound.h) on state
 * of its own, so a tune has the original driver's sound and rules, can be any
 * length up to 16 KiB of stream, and never touches the machine.
 *
 * The player is given every request the game makes. Control requests (stop,
 * pause, resume) reach it as they are; a music request starts the tune bound
 * to that id, or silence; a sound request does nothing unless a content sound
 * is bound to it. So content music starts, pauses at a goal and resumes where
 * the game's music would.
 */
#pragma once
#include "sound.h"

#define ENG_TUNE_BASE 0xC000            /* where a tune's data sits for the driver */
#define ENG_TUNE_MAX  0x3F00
#define ENG_MAX_TUNES 128

typedef struct EngTune {
    char     key[32], title[96];
    bool     music;                     /* a song, else a sound */
    uint8_t  replaces[32];              /* original ids it stands in for everywhere */
    int      nreplaces;
    uint8_t *data;                      /* compiled; the header is at the start */
    unsigned size;
    char     wave[512];                 /* a recording played instead of notes, or "" (the owner plays it) */
    uint8_t  volume;                    /* its volume, percent */
    bool     loop;
    double   loop_at;                   /* seconds: where it goes on from after its end */
    uint8_t  base;                      /* a .tune: the original it changes (tune.h), built from the cartridge on first use */
    char    *changes;                   /* its [changes] lines */
    bool     built;
} EngTune;

int            eng_tunes_load_dir(const char *dir, bool music);  /* .song or .sound, and .tune; returns how many were added */
bool           eng_tune_load(const char *path, EngTune *t);      /* a .song, .sound or .tune by itself, not among the others; eng_tune_free */
void           eng_tune_free(EngTune *t);
/* A .tune's text (key, title, base, volume, replaces, then [changes]) into t, not built yet. */
bool           eng_tune_text(const char *path, const char *text, EngTune *t);
/* A .tune's program: its base from the cartridge with its changes (tune.h); NULL and why in err. */
struct Tune   *eng_tune_program(const EngTune *t, char *err, size_t n);
int            eng_tune_count(void);
const EngTune *eng_tune(int i);
const EngTune *eng_tune_by_key(const char *key, bool music);
/* The game's own tunes are there too, as `game-01` .. `game-52` (hex): their headers are read
   from the player's cartridge through `rd` (bank 0A at $8000), and their streams stay there. */
#define ENG_GAME_TUNES 0x52
void           eng_tunes_rom(uint8_t (*rd)(void *user, uint16_t addr), bool (*ready)(void));

typedef struct EngPlayer {
    uint8_t        ram[0x800];
    const EngTune *track[8];            /* whose data each track reads */
    const EngTune *loading;
    /* supplied by the owner */
    const EngTune *(*bound)(void *user, uint8_t id);                 /* tune for an original id, or NULL */
    uint8_t        (*rom)(void *user, uint16_t addr);                /* driver tables (period table) */
    void           (*apu)(void *user, uint16_t addr, uint8_t v);
    void           *user;
    void           (*started)(void *user, const EngTune *t);         /* optional: a tune with a recording begins */
    void           (*read)(void *user, uint8_t track, uint16_t addr);  /* optional: every event read (sound.h) */
} EngPlayer;

void eng_player_request(EngPlayer *p, uint8_t id, bool original_is_music);
void eng_player_sound(EngPlayer *p, const EngTune *t);      /* a content sound, by an engine event */
void eng_player_update(EngPlayer *p);
/* A content song is loaded on the music tracks (playing or paused). */
bool eng_player_has_music(const EngPlayer *p);
/* The song with a recording that sounds now, or NULL (also while paused). */
const EngTune *eng_player_recording(const EngPlayer *p);

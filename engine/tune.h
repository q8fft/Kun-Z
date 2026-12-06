/* tune.h - the game's own music and sounds as programs one can read, change and write back.
 *
 * An original tune is a small program for the sound driver: a header, and for
 * each track a stream of events (lengths, notes, commands) that jumps, calls and loops, with voice
 * records, envelopes and a drum kit beside it. tune_open() follows all of it from the header, as the
 * driver does, into items: one per event or record, named by its address in the player's cartridge
 * ("9A3C"). tune_write() lays the items out again from ENG_TUNE_BASE with every pointer fixed, so the
 * driver plays them as it plays the original (tests/tune_check.py: all 82, every APU write equal).
 *
 * A changed tune is never a copy of the original's data: a .tune file names its base (`base = game-16`)
 * and lists changes by item name (content/music/README.md, "Changing the game's own"); the data
 * comes from the player's cartridge each time the tune is built.
 *
 * Item text (what tune_json shows and a change gives):
 *   events   music: len N | note N [FLAGS]      effects: wait N | pitch N
 *            commands: setnote N, addnote N, fine N, slide N, volume N, addvolume N, accent N, gate N,
 *            gatecap N, rest, keyon, keyoff, tempo N, instrument P, loop N P, loop2 N P, jump P, call P,
 *            return, end, sweep N, pause, tie, untie, transpose N, request N, repeat N, vibrato D S P,
 *            vibratoon, vibratooff, stop N ($DE-$FF)
 *   records  voice P R0 R1 | envelope START CAP RELEASE {STEP FRAMES}... STEP 0 | drums {P NOISE B}... |
 *            header ...
 *   P: `@NAME` another item (moves with it), `#ABCD` an address as it is (the cartridge's own data).
 * Changes, one a line:  set NAME TEXT | del NAME | before NAME TEXT | after NAME TEXT | new nK TEXT
 *                       unroll NAME | own TRACK PLAY pNAME
 * Inserted events are named i1, i2 ... in the order of their lines; they go before or after any event, also another
 * inserted one or a copy. unroll writes out what a loop, a call or a repeat (`repeat N`) plays: copies named u1, u2 ...
 * where it was, so that every play is an item of its own; the driver plays the same (tests/tune_check.py --own).
 * own gives one play its own item: the PLAY-th thing track TRACK reads, counting all but loops, jumps, calls, returns
 * and repeats (in one pass and on into the next), is made an item read once in a pass, by unrolling the loops, calls
 * and repeats that play it more than once, outermost first, and is named pNAME. What a page sees as one note in a
 * repeated part can so be changed alone, and the changes after it name it.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t (*TuneRd)(void *user, uint16_t addr);
typedef struct Tune Tune;

Tune *tune_open(unsigned id, TuneRd rd, void *user, char *err, size_t n);   /* the original with this id */
bool  tune_change(Tune *t, const char *changes, char *err, size_t n);     /* the lines of a [changes] section */
bool  tune_music(const Tune *t);
/* Lay it out from ENG_TUNE_BASE into out; the header first. */
bool  tune_write(Tune *t, uint8_t *out, unsigned max, unsigned *size, char *err, size_t n);
/* After tune_write: the item that begins at this address of the output, or NULL. */
const char *tune_name_at(const Tune *t, uint16_t addr);
/* The items in their order, as a JSON array: {"id","k"(e event, v voice, n envelope, d drums, h header),
   "x" tracks that reach it (bits), "r" times it is read in one pass of every track, "t" text, "o" the original's
   text when changed}; malloc'd. */
char *tune_json(const Tune *t);
/* Things track x reads in one pass, but loops, jumps, calls, returns and repeats; -1 if it has no such track. */
int   tune_plays(const Tune *t, unsigned x);
/* Of those, in all tracks, the reads of an item read more than once in a pass; -1 if it cannot be followed. */
int   tune_shared(const Tune *t);
void  tune_close(Tune *t);

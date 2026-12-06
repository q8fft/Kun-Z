/* ai_decide.h - the AI decision roll (05:AB00) and the game's RNG (0F:FEA9).
 *
 * A CPU player asks "do I do X?" by decision type ($017E) for slot $0034; the
 * roll picks an outcome index from the class's cumulative BCD percentages.
 * This is a port of the game's routine.
 */
#pragma once
#include "content.h"
#include "eng.h"

/* Optional: the class the roll uses for `slot` (the value 05:AB3A stores in
 * $1A), given the class the original computed and the useperm byte the
 * original had in $1A at that instruction. Returns the class to use. */
typedef uint8_t (*EngClassFn)(void *user, uint8_t slot, uint8_t rom_class, uint8_t useperm);

/* 0F:FEA9: advance the RNG at $17/$18 and return the new $17 (A); X and Y
 * are preserved; N Z from A; C = the bit shifted out of $18. */
uint8_t eng_rng(const EngBus *b, EngRegs *r);

/* 05:AB00 with the machine's registers at entry; leaves RAM and registers as
 * the original's RTS does. False (nothing written) when the decision type or
 * a table read falls outside the content data. */
bool eng_ai_decide(const EngContent *c, const EngBus *b, EngRegs *r, EngClassFn class_fn, void *user);

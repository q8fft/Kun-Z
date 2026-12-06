/* contact.h - does a player touch the ball? The game's two box tests, as data.
 *
 *   09:B63E  body:   the player's body in his pose ($00C0,X) against the ball,
 *            in x and z (the caller 09:B500 has already looked at the distance)
 *   09:B674  action: a sliding, jumping or diving player's reach box against
 *            the ball, in x, y and z; poses without one have an empty box
 *
 * Both answer in the carry and leave the boxes in $19-$2C. The box of a pose
 * comes from two pointer lists, 09:B853 (4 bytes: x, z, width, height) and
 * 09:B8AD (6 bytes: x, y, z, width, depth, height); bit 7 of $00C0 mirrors x.
 * The ports read them through one window, indexed as the 6502 code does.
 */
#pragma once
#include "content.h"
#include "eng.h"

#define ENG_BODY_POSES    41        /* pointers at 09:B853, up to the first record 09:B8A5 */
#define ENG_ACTION_POSES  42        /* pointers at 09:B8AD, up to 09:B901 */
#define ENG_BOXES_AT      0xB853u
#define ENG_BOXES_END     0xB93Du

typedef struct { uint8_t byte[ENG_BOXES_END - ENG_BOXES_AT]; } EngContactBoxes;

/* Read the window; false when it is not laid out as described (another ROM). */
bool eng_contact_boxes_original(EngRomByte rom, void *user, EngContactBoxes *w);

/* Ports. False (nothing changed) for a pose or slot outside the lists. */
bool eng_contact_body(const EngContactBoxes *w, const EngBus *b, EngRegs *r);       /* 09:B63E, player $0100 */
bool eng_contact_action(const EngContactBoxes *w, const EngBus *b, EngRegs *r);     /* 09:B674, player $0034 */

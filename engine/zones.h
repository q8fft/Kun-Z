/* zones.h - pieces of a content stadium's ground that do something.
 *
 *   zone = 0180 0090 0080 0050 belt 0180 -0080   carries whoever stands on it: x y, 8.8 pixels a tick
 *   zone = 0180 0090 0080 0050 speed 160         who runs there is this fast, percent (0-300)
 *   zone = 0180 0090 0020 0018 spring 0500       throws a loose ball up, 8.8 pixels a tick
 *
 * Corner, width and height in pitch coordinates (hex), as a stone's. A zone acts on
 * players on their feet's ground and on a loose ball that touches it; a ball at
 * somebody's feet goes with him. DESIGNED: neither game has any.
 */
#pragma once
#include "eng.h"

#define ENG_MAX_ZONES 24
enum { ZONE_BELT, ZONE_SPEED, ZONE_SPRING };

typedef struct { uint8_t kind; int x, y, w, h, a, b; } EngZone;
typedef struct {
    bool on;                            /* `was` is the last tick's */
    int  was[13][2], rest[13][2];       /* places; what has not made a whole pixel yet, 1/256 */
} EngZones;

bool eng_zone_parse(const char *text, EngZone *z);
/* One logic tick of a match, after everybody has moved. True when a spring threw the ball. */
bool eng_zones_tick(const EngZone *z, int n, EngZones *s, const EngBus *b);

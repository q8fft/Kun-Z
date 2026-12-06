/* weather.h - storms over a content stadium.
 *
 *   tornado   = 25        one comes about every 25 seconds of play
 *   lightning = 15        a bolt strikes about every 15 seconds
 *   rain      = 4         1-9, to look at: what it does to the ground is in the stadium's other keys
 *
 * The first game has no weather. These follow the official sequel's:
 * a tornado starts on the screen, drifts a pixel across and two up or down per tick,
 * turns back at the touchlines, and draws in everybody and the ball within 128 pixels,
 * the more the nearer; somebody in the air, and the ball, less.
 * A bolt strikes at one of eight places of the screen. DESIGNED here: its place is
 * marked for a second first, and it fells whoever is on his feet within 32 pixels.
 */
#pragma once
#include "eng.h"

typedef struct { uint8_t tornado, lightning, rain; } EngWeather;       /* seconds between two, on average, 0: never; how heavy */

enum { STORM_NONE, STORM_TORNADO, STORM_BOLT };
enum { BOLT_WARNING = 18, BOLT_TICKS = 26, BOLT_REACH = 32, TORNADO_TICKS = 255, TORNADO_REACH = 128 };

typedef struct {
    uint8_t  kind;
    int      tick, x, y, vx, vy;            /* pitch coordinates, pixels per tick */
    int      rest[13][2];                   /* what has not made a whole pixel yet, 1/256 */
    uint32_t seed;
} EngStorm;

/* One logic tick of a match. True when a bolt strikes at (x, y). */
bool eng_storm_tick(const EngWeather *w, EngStorm *s, const EngBus *b);

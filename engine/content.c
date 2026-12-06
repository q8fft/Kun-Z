/* content.c - the original pack, decoded from the user's ROM at start. */
#include "content.h"

#include <string.h>

/* Locations in the reference ROM. */
#define AI_BANK        5          /* 8 KiB bank 5, mapped at $A000 */
#define AI_RECORDS     0xAB64     /* 29 x { ptr lo, ptr hi, size, useperm } */
#define AI_TEAM_CLASS  0xAB57     /* 13 bytes by team; byte 0 is never used */
#define AI_STREAM_LO   0xABD8     /* first decision byte */
#define AI_WINDOW_END  0xC000     /* end of the bank's window */
#define SHOT_BANK      0xD        /* 8 KiB bank $0D, mapped at $A000 */
#define BALL_ANIM_LEN  0xAA6F     /* 23 row lengths */
#define BALL_ANIM      0xAA86     /* 23 rows of 8 sprite ids */
#define GOAL_POINTS    0xAD00     /* 2 x { x lo, x hi, y lo, y hi } */
#define SHOT_SPEED     0xAB4D     /* launch speed per shot */
#define TACTIC_BANK    0xC        /* 8 KiB bank $0C, mapped at $8000 */
#define TEAM_TACTIC    0x989C     /* 13 tactic classes 0-2 */
#define ZONE_THRESHOLD 0x98C9     /* 3 classes x 2 sides x 16 bits */
#define FORMATION      0x97F4     /* 6 slots x 5 rows x 4 bytes */
#define FORMATION_POOL 0x986C
#define KICKOFF        0x98A9     /* classes 1-2, 16-byte stride, 6 words */

bool eng_content_load_original(EngContent *c, EngRomByte rom, void *user)
{
    memset(c, 0, sizeof(*c));
    for (unsigned t = 0; t < ENG_AI_TYPES; t++) {
        uint16_t a = (uint16_t)(AI_RECORDS + 4 * t);
        c->ai_type[t].ptr = (uint16_t)(rom(user, AI_BANK, a) | rom(user, AI_BANK, (uint16_t)(a + 1)) << 8);
        c->ai_type[t].size = rom(user, AI_BANK, (uint16_t)(a + 2));
        c->ai_type[t].useperm = rom(user, AI_BANK, (uint16_t)(a + 3));
        if (c->ai_type[t].ptr < AI_STREAM_LO || c->ai_type[t].ptr >= AI_WINDOW_END) return false;
    }
    for (unsigned t = 0; t < ENG_ORIG_TEAMS; t++)
        c->ai_team_class[t] = rom(user, AI_BANK, (uint16_t)(AI_TEAM_CLASS + t));
    c->ai_stream_base = AI_STREAM_LO;
    c->ai_stream_len = (uint16_t)(AI_WINDOW_END - AI_STREAM_LO);
    for (unsigned i = 0; i < c->ai_stream_len; i++)
        c->ai_stream[i] = rom(user, AI_BANK, (uint16_t)(AI_STREAM_LO + i));
    for (unsigned r = 0; r < ENG_BALL_ANIMS; r++) {
        c->ball_anim_len[r] = rom(user, SHOT_BANK, (uint16_t)(BALL_ANIM_LEN + r));
        if (c->ball_anim_len[r] == 0 || c->ball_anim_len[r] > 8) return false;
        for (unsigned i = 0; i < 8; i++)
            c->ball_anim[r][i] = rom(user, SHOT_BANK, (uint16_t)(BALL_ANIM + 8 * r + i));
    }
    for (unsigned i = 0; i < 8; i++)
        c->goal_point[i / 4][i % 4] = rom(user, SHOT_BANK, (uint16_t)(GOAL_POINTS + i));
    for (unsigned i = 0; i < ENG_ORIG_SHOTS; i++)
        c->shot_speed[i] = rom(user, SHOT_BANK, (uint16_t)(SHOT_SPEED + i));
    #define B(a) rom(user, TACTIC_BANK, (uint16_t)(a))
    for (unsigned t = 0; t < ENG_ORIG_TEAMS; t++) {
        c->team_tactic[t] = B(TEAM_TACTIC + t);
        if (c->team_tactic[t] >= ENG_TACTICS) return false;
    }
    for (unsigned k = 0; k < ENG_TACTICS; k++)
        for (unsigned s = 0; s < 2; s++)
            c->zone_threshold[k][s] = (uint16_t)(B(ZONE_THRESHOLD + 4 * k + 2 * s) | B(ZONE_THRESHOLD + 4 * k + 2 * s + 1) << 8);
    for (unsigned i = 0; i < ENG_SLOTS * ENG_ZONE_ROWS * 4; i++)
        c->formation[i / 20][i / 4 % 5][i % 4] = B(FORMATION + i);
    for (unsigned i = 0; i < ENG_POOL; i++) c->formation_pool[i] = B(FORMATION_POOL + i);
    for (unsigned k = 0; k < ENG_TACTICS - 1; k++)
        for (unsigned s = 0; s < ENG_SLOTS; s++)
            c->kickoff[k][s] = (int16_t)(B(KICKOFF + 16 * k + 2 * s) | B(KICKOFF + 16 * k + 2 * s + 1) << 8);
    for (unsigned i = 0; i < ENG_TACTIC_WINDOW; i++) c->tactic_window[i] = B(ENG_TACTIC_BASE + i);
    #undef B
    c->loaded = true;
    return true;
}

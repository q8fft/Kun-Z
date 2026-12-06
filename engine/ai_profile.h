/* ai_profile.h - AI profiles defined by content files.
 *
 * The game's CPU players ask the decision roll 05:AB00 "what do I do?" by
 * decision type. Each of the 22 original
 * character classes answers from its own table of percentages. A content
 * profile (content/ai/<key>.ai) is a new class: id ENG_CLASSES + index, given
 * to a player by `ai = <key>` in a .team file. For the decision types the
 * profile lists, the engine draws the outcome from the profile's chances;
 * every other type uses the tables of the profile's `base` class, through the
 * same port of the original walk.
 *
 * File format (`#` starts a comment):
 *   key    = hunter              file id
 *   title  = Hunter              for people
 *   base   = 0E                  original class 00-15 (hex) for the types not listed
 *   [type 04]                    decision type 00-1C (hex)
 *   chance = 10 90               DECIMAL percent per outcome 0, 1, ...; sum 100
 *
 * Draw (designed): the roll r (0-99) is drawn
 * exactly as the original does (0F:FEA9, up to three tries, else 50); the
 * outcome is the smallest i with r < chance[0] + ... + chance[i]. The number
 * of outcomes may not exceed the largest outcome the original tables can give
 * for that type (eng_ai_outcomes), so callers only see outcomes they handle.
 */
#pragma once
#include "content.h"

#define ENG_MAX_AI_PROFILES 32
#define ENG_AI_MAX_OUTCOMES 16

typedef struct {
    char    key[32], title[96];
    uint8_t cls;                                  /* ENG_CLASSES + index */
    uint8_t base;                                 /* original class 00-15 */
    bool    has[ENG_AI_TYPES];
    uint8_t n[ENG_AI_TYPES];                      /* outcomes listed */
    uint8_t chance[ENG_AI_TYPES][ENG_AI_MAX_OUTCOMES];
} EngAiProfile;

/* Load every DIR/*.ai (sorted by key). Returns the number loaded; a file
 * with an error is reported on stderr and skipped. */
int                 eng_ai_profiles_load_dir(const char *dir);
int                 eng_ai_profile_count(void);
const EngAiProfile *eng_ai_profile_by_key(const char *key);
const EngAiProfile *eng_ai_profile_by_class(uint8_t cls);   /* NULL unless a content class */

/* Number of outcomes (largest index + 1) the original tables can give for
 * type `t`, over every class and roll 0-99 (the walk of 05:AEE0 included). */
uint8_t eng_ai_outcomes(const EngContent *c, uint8_t t);

/* Check every profile against the original pack: outcome counts within
 * eng_ai_outcomes. A type that fails is dropped (falls back to `base`) with
 * a message on stderr. Returns the number of types dropped. */
int eng_ai_profiles_check(const EngContent *c);

/* The profile draw: outcome for roll r (0-99) of type t. */
uint8_t eng_ai_profile_outcome(const EngAiProfile *p, uint8_t t, uint8_t roll);

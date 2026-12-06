/* tournament.h - tournaments defined by content files.
 *
 * The game's tournament is twelve rounds of tables indexed
 * by the round $0506 in the fixed bank: opponent 0F:E845, ground 0F:E839,
 * match music 0F:E82D, extra roster members 0F:E9EB; the halftime and result
 * scenes and their scripts follow the round too (0F:EC32, script $43 + round,
 * bank-4 tables 04:8421/842D). The final is round $0B (0F:E520).
 *
 * A content tournament (content/tournaments/<key>.tournament) is any number
 * of rounds (1-64), each naming what the game's tables name, plus a rules
 * file for its matches:
 *
 *   key      = cup                 file id, played with --tournament cup
 *   title    = Fukumoto Cup        for people
 *   rules    = cup                 content/rules key for every match (optional)
 *   team     = fukumoto            registry team the player has, unless he chooses (optional)
 *   format   = league              every match is played whatever its result, and a table
 *                                  (league.h) decides; the default is `cup`
 *   lost     = rain                content scene for a league that somebody else won (optional)
 *   ending   = home                content scene in place of the game's ending (optional)
 *   [round]                        one section per round, in order
 *   scenes   = 0                   which original round's halftime and result
 *                                  scenes (0-B; default: this round's number,
 *                                  at most B); also the default of every key below
 *   opponent = fukumoto            registry team key, or an original team 01-0C (hex)
 *   stadium  = mud                 content stadium key, or an original ground 0-5
 *   music    = 13                  match music, a sound id (hex)
 *   roster   = 1                   extra lineup members 0-4
 *   before   = dawn                content scene before the match (once, not on a retry),
 *   halftime = talk                at half time, before the game's own,
 *   after    = cheers              and after winning it (not the final: `ending`)
 *
 * A round with only `scenes = N` is the original round N. The last round is
 * the final: winning it plays the ending.
 *
 * DESIGNED: the engine keeps the game's tournament
 * flow (VS intro, lineup, halves, result, retry, ending) and substitutes the
 * file's values where the game consumes its tables; scene and script readers
 * of the round see the round's `scenes` index, so their tables are never read
 * past their end. Registry and stadium keys are resolved by the caller.
 */
#pragma once
#include "eng.h"
#include "content.h"

#define ENG_TOUR_ROUNDS_MAX 64
#define ENG_TOUR_ORIGINAL   12        /* rounds of the game's tournament */
#define ENG_MAX_TOURNAMENTS 8

typedef struct {
    uint8_t opponent[ENG_TOUR_ORIGINAL], ground[ENG_TOUR_ORIGINAL], music[ENG_TOUR_ORIGINAL];
    uint8_t roster[ENG_TOUR_ORIGINAL];
} EngTourWindow;

/* The game's round tables, read from the ROM. False if they are not there. */
bool eng_tour_window_original(EngRomByte rom, void *user, EngTourWindow *w);

typedef struct {
    uint8_t scenes;                       /* 0-B */
    char    opponent_key[32];             /* registry key, or "" */
    char    stadium_key[32];              /* content stadium key, or "" */
    char    before[32], halftime[32], after[32];   /* content scenes, or "" */
    bool    has_opponent, has_ground, has_music, has_roster;
    uint8_t opponent, ground, music, roster;   /* ids; opponent/ground filled from keys by the caller */
} EngTourRound;

typedef struct EngTournament {
    char         key[32], title[96], rules_key[32], team_key[32], ending[32], lost[32];
    bool         league;
    int          nrounds;
    EngTourRound round[ENG_TOUR_ROUNDS_MAX];
} EngTournament;

int                  eng_tournaments_load_dir(const char *dir);
const EngTournament *eng_tournament_by_key(const char *key);
const EngTournament *eng_tournament_at(int i);          /* NULL past the last */

/* Fills every value a round does not give from the original round `scenes`,
 * in every loaded tournament. */
void eng_tournaments_bind(const EngTourWindow *w);

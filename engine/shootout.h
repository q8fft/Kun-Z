/* shootout.h - a shootout decides a level match: `shootout = N` of a rules file.
 *
 * DESIGNED, the game has none. The sides take turns; each
 * has N runs, then they go on in pairs until one is ahead. In a run one player starts
 * with the ball in front of the halfway line and has the keeper before him; everybody
 * else stands on the line and watches. It ends with a goal, when the keeper holds the
 * ball, when it leaves the pitch, or when the clock runs out. Goals count in the
 * match's score.
 */
#pragma once
#include "rules.h"

enum { SHOOTOUT_SECONDS = 6 };          /* the game's seconds */

void eng_shootout_begin(EngRulesState *st, const EngBus *b);
/* 0:00 in a run. True when it was the last one; else the next has been asked for. */
bool eng_shootout_time(const EngRules *r, EngRulesState *st, const EngBus *b);
/* Every frame: true when a goal has just decided the match. */
bool eng_shootout_goal(const EngRules *r, EngRulesState *st, const EngBus *b);
/* Every logic tick: sets up a run at its kickoff, and ends one that came to nothing. */
void eng_shootout_tick(EngRulesState *st, const EngBus *b);
/* Player x's turn to move: true, he only watches. */
bool eng_shootout_player(const EngRulesState *st, const EngBus *b, int x);

/* goal.h - goals of a stadium's own size.
 *
 *   05:B190  the ball at a goal: past the line between the posts, off a post, off the bar, in
 *            the net. Its mouth is y $BC-$FF and z below $40.
 *
 * `goal = WIDTH HEIGHT` (percent): the game's own routine judges the ball as it would lie at a
 * goal of the game's size, and what it did to the ball is carried back to this one. Shots aim
 * at this goal's corners. DESIGNED: neither game has them.
 */
#pragma once
#include "eng.h"

typedef struct { uint8_t width, height; } EngGoal;      /* percent; 0: the game's goals */
typedef struct { bool on; int real[3], shown[3]; } EngGoalView;         /* the ball: x, y, z */

enum { ENG_GOAL_MID = 0xDE };                           /* between the posts */

bool eng_goal_parse(const char *text, EngGoal *g);
int  eng_goal_y(const EngGoal *g, int y);               /* the game's place between the posts, on this goal */
void eng_goal_in(const EngGoal *g, const EngBus *b, EngGoalView *v);    /* as 05:B190 begins */
void eng_goal_out(const EngGoal *g, const EngBus *b, EngGoalView *v);   /* as it ends */

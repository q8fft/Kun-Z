/* goal.c - goals of a stadium's own size (goal.h). */
#include "goal.h"

#include <stdio.h>

static const struct { uint16_t lo, hi; } BALL[3] = { { 0x4F, 0x5D }, { 0x79, 0x87 }, { 0xA3, 0xB1 } };

static int  get(const EngBus *b, int i) { return (int16_t)(eng_rd(b, BALL[i].lo) | eng_rd(b, BALL[i].hi) << 8); }
static void put(const EngBus *b, int i, int v) { eng_wr(b, BALL[i].lo, (uint8_t)v); eng_wr(b, BALL[i].hi, (uint8_t)((unsigned)v >> 8)); }

static int scale(int v, int by, int from) { return (v * by + (v < 0 ? -from : from) / 2) / from; }

bool eng_goal_parse(const char *text, EngGoal *g)
{
    unsigned w, h;
    char more;
    if (sscanf(text, "%u %u %c", &w, &h, &more) != 2 || w < 50 || w > 200 || h < 50 || h > 200) return false;
    *g = (EngGoal){ (uint8_t)w, (uint8_t)h };
    return true;
}

int eng_goal_y(const EngGoal *g, int y) { return ENG_GOAL_MID + scale(y - ENG_GOAL_MID, g->width, 100); }

/* The goal line leans an eighth of the way up, so a ball moved along it keeps its distance. */
static int along(int x, int from_y, int to_y) { int d = (to_y >> 3) - (from_y >> 3); return x < 0x0200 ? x + d : x - d; }

void eng_goal_in(const EngGoal *g, const EngBus *b, EngGoalView *v)
{
    for (int i = 0; i < 3; i++) v->real[i] = get(b, i);
    v->on = v->real[0] < 0x0100 || v->real[0] >= 0x0300;
    if (!v->on) return;
    v->shown[1] = ENG_GOAL_MID + scale(v->real[1] - ENG_GOAL_MID, 100, g->width);
    if (v->shown[1] < 0) v->shown[1] = 0;
    v->shown[0] = along(v->real[0], v->real[1], v->shown[1]);
    v->shown[2] = scale(v->real[2], 100, g->height);
    for (int i = 0; i < 3; i++) put(b, i, v->shown[i]);
}

void eng_goal_out(const EngGoal *g, const EngBus *b, EngGoalView *v)
{
    if (!v->on) return;
    v->on = false;
    int now[3] = { get(b, 0), get(b, 1), get(b, 2) }, to[3] = { v->real[0], v->real[1], v->real[2] };
    if (now[1] != v->shown[1]) to[1] = eng_goal_y(g, now[1]);
    if (now[0] != v->shown[0] || now[1] != v->shown[1]) to[0] = along(now[0], now[1], to[1]);
    if (now[2] != v->shown[2]) to[2] = scale(now[2], g->height, 100);
    for (int i = 0; i < 3; i++) put(b, i, to[i]);
}

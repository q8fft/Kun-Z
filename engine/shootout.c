/* shootout.c - the shootout (shootout.h). */
#include "shootout.h"

enum { MIDDLE_X = 0x200, MIDDLE_Y = 0xE8, START = 72, WATCH = 24, TOP_Y = 0x80, GAP = 0x18,
       HOLDS = 2, CARRIED = 3, PASS = 0x94, SHOOT = 0x95, HALT = 24 };

static int  rd(const EngBus *b, int a) { return eng_rd(b, (uint16_t)a); }
static void wr(const EngBus *b, int a, int v) { eng_wr(b, (uint16_t)a, (uint8_t)v); }
static int  score(const EngBus *b, int side) { int v = rd(b, 0x050B + side); return (v >> 4) * 10 + (v & 15); }
static void clock_at(const EngBus *b, int seconds, int rest) { wr(b, 0x050F, 0); wr(b, 0x050E, seconds); wr(b, 0x050D, rest); }
static void again(const EngBus *b) { wr(b, 0xDE, rd(b, 0xDE) | 0x02); }         /* the score screen, then a kickoff */

void eng_shootout_begin(EngRulesState *st, const EngBus *b)
{
    st->in_extra = false;
    st->runs = 0;
    st->shootout = SHOOTOUT_NEXT;
    for (int i = 0; i < 2; i++) st->score[i] = (uint8_t)score(b, i);
    clock_at(b, SHOOTOUT_SECONDS, 0x20);
    again(b);
}

/* After `runs` runs: can the side behind still catch up? */
static bool decided(const EngRules *r, const EngRulesState *st, const EngBus *b)
{
    int taken[2] = { (st->runs + 1) / 2, st->runs / 2 }, all = taken[0] > r->shootout ? taken[0] : r->shootout, lead = 0;
    for (int i = 0; i < 2; i++) lead += (i ? -1 : 1) * (score(b, i) - st->score[i]);
    return lead > all - taken[1] || -lead > all - taken[0];
}

bool eng_shootout_time(const EngRules *r, EngRulesState *st, const EngBus *b)
{
    if ((rd(b, 0x0329) & 0x7F) == 4) { clock_at(b, 1, 0x20); return false; }       /* a goal is being celebrated */
    if (st->shootout != SHOOTOUT_NEXT) {
        st->runs++;
        st->shootout = SHOOTOUT_NEXT;
        if (decided(r, st, b)) return true;
        again(b);
    }
    clock_at(b, SHOOTOUT_SECONDS, 0x20);
    return false;
}

bool eng_shootout_goal(const EngRules *r, EngRulesState *st, const EngBus *b)
{
    if (st->shootout < SHOOTOUT_RUN || score(b, 0) + score(b, 1) == st->total) return false;
    st->runs++;
    st->shootout = SHOOTOUT_NEXT;
    return decided(r, st, b);
}

static void place(const EngBus *b, int x, int px, int py)
{
    wr(b, 0x43 + x, px); wr(b, 0x51 + x, px >> 8);
    wr(b, 0x6D + x, py); wr(b, 0x7B + x, py >> 8);
}

void eng_shootout_tick(EngRulesState *st, const EngBus *b)
{
    int phase = rd(b, 0x0329) & 0x7F;
    if (phase == 5 && rd(b, 0xD4)) st->second = true;
    if (!st->shootout || st->won) return;
    if (st->shootout == SHOOTOUT_NEXT) {
        if (phase || rd(b, 0xDE) & 0x02) return;
        int side = st->runs & 1, way = side ? -1 : 1, line = 0, x = side * 6 + st->runs / 2 % 5;
        st->runner = (uint8_t)x;
        for (int i = 0; i < 12; i++) {
            if (i % 6 == 5) continue;
            wr(b, 0x0348 + i, side ? 0x80 : 0);
            if (i != x) place(b, i, MIDDLE_X - way * WATCH, TOP_Y + GAP * line++);
        }
        place(b, x, MIDDLE_X + way * START, MIDDLE_Y);
        wr(b, 0x0355 + x, side ? 0xC0 : 0x40);
        for (int i = side * 6; i < side * 6 + 6; i++) {         /* a human side runs itself, whoever runs */
            int pad = rd(b, 0x0439 + i);
            if (!(pad & 0x40)) continue;
            wr(b, 0x0439 + i, 0);
            if (!(pad & 1) || st->second) wr(b, 0x0439 + x, pad);       /* nobody holds pad 2: the computer runs */
            break;
        }
        place(b, 12, MIDDLE_X + way * (START + 8), MIDDLE_Y);
        wr(b, 0x0408, CARRIED);
        wr(b, 0x032C, x);
        wr(b, 0x0329, 5);
        wr(b, 0xDD, rd(b, 0xDD) & ~0x10);
        clock_at(b, SHOOTOUT_SECONDS, 0x20);
        st->total = (uint8_t)(score(b, 0) + score(b, 1));
        st->shootout = SHOOTOUT_RUN;
        return;
    }
    int ball = rd(b, 0x0408) & 0x7F;
    bool over = (phase >= 1 && phase <= 3) || ball == HOLDS || (ball == CARRIED && rd(b, 0x032C) != st->runner);
    if (st->shootout > SHOOTOUT_RUN) { if (st->shootout < 255 && ++st->shootout == HALT) clock_at(b, 0, 1); }
    else if (over) st->shootout++;
}

bool eng_shootout_player(const EngRulesState *st, const EngBus *b, int x)
{
    if (st->shootout < SHOOTOUT_RUN || st->won) return false;
    if (x == st->runner) {              /* there is nobody to pass to */
        if (rd(b, 0x0409 + x) == PASS && !(rd(b, 0x0439 + x) & 0x40)) wr(b, 0x0409 + x, SHOOT);
        return false;
    }
    return x % 6 != 5;
}

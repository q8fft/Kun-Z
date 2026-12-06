/* ball.c - port of the ball's state machine (ball.h). */
#include "ball.h"
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const EngBallWindow *w;
    const EngBus *b;
    EngRegs *r;
    EngCallRom call;
    void *user;
} Ball;

enum { X_LO = 0x4F, X_HI = 0x5D, Y_LO = 0x79, Y_HI = 0x87, Z_SUB = 0x95, Z_LO = 0xA3, Z_HI = 0xB1,
       VZ_LO = 0x03D4, VZ_HI = 0x03E1, SPEED = 0x036E, STATE = 0x0408, TIMER = 0x0110, TICK = 0x0510,
       POSE = 0xCC, OWNER = 0x032C, PHASE = 0x0329, MODE = 0x032D, SITUATION = 0x032A };

static uint8_t rd(const Ball *m, unsigned a) { return eng_rd(m->b, (uint16_t)a); }
static void    lda(const Ball *m, uint8_t v) { m->r->a = v; eng_nz(m->r, v); }
static void    sta(const Ball *m, unsigned a) { eng_wr(m->b, (uint16_t)a, m->r->a); }
static void    put(const Ball *m, unsigned a, uint8_t v) { lda(m, v); sta(m, a); }
static void    ldx(const Ball *m, uint8_t v) { m->r->x = v; eng_nz(m->r, v); }
static void    ldy(const Ball *m, uint8_t v) { m->r->y = v; eng_nz(m->r, v); }
static void    carry(const Ball *m, bool on) { eng_set(m->r, ENG_C, on); }
static void    adc(const Ball *m, uint8_t v) { m->r->a = eng_adc(m->r, m->r->a, v); }
static void    sbc(const Ball *m, uint8_t v) { m->r->a = eng_sbc(m->r, m->r->a, v); }
static void    cmp(const Ball *m, uint8_t a, uint8_t v) { eng_cmp(m->r, a, v); }
static void    and_(const Ball *m, uint8_t v) { lda(m, m->r->a & v); }
static void    lsr(const Ball *m) { carry(m, m->r->a & 1); lda(m, m->r->a >> 1); }
static void    sound(const Ball *m, uint8_t id) { lda(m, id); m->call(m->user, 0xFA70, m->r); }
static uint8_t dec(const Ball *m, unsigned a)
{
    uint8_t v = (uint8_t)(rd(m, a) - 1);
    eng_wr(m->b, (uint16_t)a, v);
    eng_nz(m->r, v);
    return v;
}

/* A48A: the state's first tick. True when it was that. */
static bool begin(const Ball *m)
{
    lda(m, rd(m, STATE));
    if (m->r->a & 0x80) return false;
    lda(m, m->r->a | 0x80); sta(m, STATE);
    put(m, 0x033A, 0); sta(m, 0x0347);
    return true;
}

/* A838: the ball's frame (A & 3) and which way it turns, from its velocity. */
static void frame(const Ball *m)
{
    and_(m, 0x03); sta(m, POSE);
    lda(m, rd(m, STATE)); and_(m, 0x7F);
    cmp(m, m->r->a, 0x09);
    if (m->r->a == 0x09) lda(m, 0x04);
    lda(m, rd(m, 0x03AD)); and_(m, 0x80); lda(m, m->r->a ^ 0x80); lda(m, m->r->a | rd(m, POSE)); sta(m, POSE);
}
static void frame_fast(const Ball *m) { lda(m, rd(m, TICK)); frame(m); }
static void frame_slow(const Ball *m) { lda(m, rd(m, TICK)); lsr(m); frame(m); }

/* A4BC / A4B6: a dead ball tells the players which restart this is. */
static void restart(const Ball *m)
{
    lda(m, rd(m, PHASE)); and_(m, 0x7F);
    if (m->r->a) {
        cmp(m, m->r->a, 0x04);
        if (m->r->a < 4) { sta(m, SITUATION); return; }
    }
    put(m, POSE, 0);
}

/* A556: the ball at its holder X, offset by row Y of the table and its side. */
static void hold(const Ball *m)
{
    uint8_t x = m->r->x;
    lda(m, rd(m, 0x6D + x)); carry(m, false); adc(m, rd(m, 0x29)); sta(m, Y_LO);
    lda(m, rd(m, 0x7B + x)); adc(m, rd(m, 0x2A)); sta(m, Y_HI);
    lda(m, rd(m, 0x19)); carry(m, false); adc(m, rd(m, 0x97 + x)); sta(m, Z_LO);
    lda(m, 0); adc(m, rd(m, 0xA5 + x)); sta(m, Z_HI);
    lda(m, rd(m, 0x0348 + x));
    if (m->r->a & 0x80) ldy(m, (uint8_t)(m->r->y + 2));
    const uint8_t *at = m->w->carry + m->r->y;
    lda(m, rd(m, 0x43 + x)); carry(m, false); adc(m, at[0]); sta(m, X_LO);
    lda(m, rd(m, 0x51 + x)); adc(m, at[1]); sta(m, X_HI);
}

static void placed(const Ball *m)                               /* A472 */
{
    if (begin(m)) { put(m, MODE, 0); restart(m); }
    put(m, POSE, 0x80);
}

static void free_ball(const Ball *m)                            /* A49B */
{
    if (!begin(m)) { put(m, POSE, 0); return; }
    put(m, MODE, 1);
    lda(m, rd(m, PHASE)); and_(m, 0x7F); cmp(m, m->r->a, 0x05);
    if (m->r->a != 5) { restart(m); return; }
    put(m, SITUATION, 6);
    put(m, POSE, 0);
}

static void kept(const Ball *m)                                 /* A4CB */
{
    if (begin(m)) put(m, MODE, 6);
    put(m, 0x29, 0xFF); sta(m, 0x2A);
    ldx(m, rd(m, OWNER));
    /* the keeper's pose: its height in the hands and its row of the table */
    static const struct { uint8_t pose, up, row; } AT[] = { { 0x06, 0x00, 0x04 }, { 0x1B, 0x1D, 0x08 }, { 0x1D, 0x1D, 0x0C }, { 0x20, 0x02, 0x10 } };
    lda(m, rd(m, 0xC0 + m->r->x)); and_(m, 0x7F);
    uint8_t pose = m->r->a, up = 0x00, row = 0x14;
    if (pose == 0x1F || pose < 0x04) { up = 0x08; row = 0x00; }
    for (unsigned i = 0; i < sizeof AT / sizeof *AT; i++)
        if (pose == AT[i].pose) { up = AT[i].up; row = AT[i].row; }
    if (pose == 0x20) { put(m, 0x29, 0x01); put(m, 0x2A, 0x00); }
    put(m, 0x19, up); ldy(m, row);
    hold(m);
    lda(m, 0); lda(m, m->r->a ^ rd(m, 0x0348 + m->r->x)); lda(m, m->r->a ^ 0x80); sta(m, POSE);
}

static void carried(const Ball *m)                              /* A5A7 */
{
    if (begin(m)) {
        put(m, MODE, 5);
        lda(m, rd(m, PHASE)); and_(m, 0x7F); cmp(m, m->r->a, 0x05);
        if (m->r->a == 5) sta(m, SITUATION);
        else lda(m, rd(m, STATE));
    }
    put(m, 0x29, 0xFF); sta(m, 0x2A);
    put(m, 0x19, 0);
    ldx(m, rd(m, OWNER));
    uint8_t x = m->r->x;
    uint8_t state = rd(m, 0x03FC + x) & 0x7F;
    ldy(m, state == 2 ? 0x18 : state == 4 ? 0x1C : 0x14);
    hold(m);
    ldy(m, state);                                              /* PLA; TAY */
    if (state == 2 || state == 4) {                             /* walking, running: it goes ahead and comes back */
        lda(m, rd(m, TICK)); and_(m, 0x07);
        put(m, 0x29, m->r->a); put(m, 0x2A, 0);
        uint8_t ahead = rd(m, 0x29);
        carry(m, ahead & 1); eng_wr(m->b, 0x29, (uint8_t)(ahead >> 1));
        unsigned d = ahead >> 1;
        lda(m, rd(m, 0x0348 + x));
        if (m->r->a & 0x80) { d = (0x10000u - d) & 0xFFFF; eng_wr(m->b, 0x29, (uint8_t)d); eng_wr(m->b, 0x2A, (uint8_t)(d >> 8)); }
        lda(m, rd(m, X_LO)); carry(m, false); adc(m, (uint8_t)d); sta(m, X_LO);
        lda(m, rd(m, X_HI)); adc(m, (uint8_t)(d >> 8)); sta(m, X_HI);
        lda(m, rd(m, POSE)); and_(m, 0x7F); sta(m, 0x19);
        lda(m, rd(m, TICK)); and_(m, 0x03);
        cmp(m, m->r->y, 0x02);
        if (state == 2) { lda(m, rd(m, TICK)); and_(m, 0x06); lsr(m); }
        lda(m, m->r->a ^ rd(m, 0x0348 + x)); sta(m, POSE);
        and_(m, 0x7F);
        if (!m->r->a) {
            cmp(m, 0, rd(m, 0x19));
            if (rd(m, 0x19)) sound(m, 0x25);                    /* a touch */
        }
    }
    ldy(m, rd(m, OWNER));
    lda(m, rd(m, 0x03FC + m->r->y)); and_(m, 0x7F); cmp(m, m->r->a, 0x0C);
    if (m->r->a == 0x0C) put(m, STATE, 1);
}

static void rolling(const Ball *m)                              /* A655 */
{
    if (begin(m)) { put(m, MODE, 2); put(m, SITUATION, 6); }
    eng_directed_run(m->b, m->r);
    lda(m, rd(m, TIMER));
    if (!m->r->a || !dec(m, TIMER)) {
        ldy(m, rd(m, 0x0507));
        lda(m, rd(m, SPEED)); carry(m, true); sbc(m, m->w->ground->ball_decay[m->r->y]);
        if (!(m->r->p & ENG_C)) lda(m, 0);
        sta(m, SPEED);
    }
    lda(m, rd(m, SPEED)); cmp(m, m->r->a, 0x10);
    if (m->r->a >= 0x10) { frame_fast(m); return; }
    frame_slow(m);
    lda(m, rd(m, SPEED));
    if (!m->r->a) put(m, STATE, 1);
}

static void bouncing(const Ball *m)                             /* A6A7 */
{
    if (begin(m)) put(m, MODE, 2);
    eng_free_flight(NULL, m->b, m->r);
    lda(m, rd(m, Z_HI));
    if (m->r->a & 0x80) {
        put(m, Z_SUB, 0); sta(m, Z_LO); sta(m, Z_HI);
        put(m, 0x19, 0);
        eng_ground_friction(m->w->ground, m->b, m->r, false);
        eng_ground_friction(m->w->ground, m->b, m->r, true);
        eng_ground_bounce(m->w->ground, m->b, m->r);
        lda(m, rd(m, VZ_LO)); lda(m, m->r->a | rd(m, VZ_HI));
        if (m->r->a) sound(m, 0x2F);
    }
    lda(m, rd(m, VZ_LO)); lda(m, m->r->a | rd(m, VZ_HI));
    if (m->r->a) frame_fast(m);
    else {
        put(m, 0x19, 0x0C);
        eng_ground_friction(m->w->ground, m->b, m->r, false);
        eng_ground_friction(m->w->ground, m->b, m->r, true);
        frame_slow(m);
    }
    static const uint16_t V[6] = { 0x03A0, 0x03AD, 0x03BA, 0x03C7, VZ_LO, VZ_HI };
    uint8_t any = 0;
    for (int i = 0; i < 6; i++) any |= rd(m, V[i]);
    lda(m, any);
    if (!any) put(m, STATE, 1);
}

static void passed(const Ball *m)                               /* A7FF */
{
    if (begin(m)) { put(m, MODE, 3); put(m, SITUATION, 7); }
    eng_free_flight(NULL, m->b, m->r);
    bool down = !dec(m, TIMER);
    if (!down) {
        lda(m, rd(m, Z_HI));
        down = (m->r->a & 0x80) != 0;
        if (!down) { lda(m, m->r->a | rd(m, Z_LO)); lda(m, m->r->a | rd(m, Z_SUB)); down = !m->r->a; }
    }
    if (down) {
        put(m, Z_SUB, 0); sta(m, Z_LO); sta(m, Z_HI);
        put(m, STATE, 5);
        sound(m, 0x2F);
    }
    frame_fast(m);
}

static void thrown(const Ball *m)                               /* A856 */
{
    if (begin(m)) {
        put(m, MODE, 2); put(m, SITUATION, 5);
        ldx(m, rd(m, OWNER)); ldy(m, 0);
        uint8_t x = m->r->x;
        lda(m, rd(m, 0x0348 + x));
        if (m->r->a & 0x80) ldy(m, 2);
        const uint8_t *at = m->w->toss + m->r->y;
        lda(m, rd(m, 0x43 + x)); carry(m, false); adc(m, at[0]); sta(m, 0x50);
        lda(m, rd(m, 0x51 + x)); adc(m, at[1]); sta(m, 0x5E);
        put(m, 0x35 + x, 0);
        lda(m, rd(m, 0x6D + x)); carry(m, true); sbc(m, 1); sta(m, 0x7A); sta(m, Y_LO);
        lda(m, rd(m, 0x7B + x)); sbc(m, 0); sta(m, 0x88); sta(m, Y_HI);
        put(m, 0x6C, 0); sta(m, 0x96); sta(m, 0xA4); sta(m, 0xB2);
        put(m, SPEED, 0x20);
        m->call(m->user, 0xB680, m->r);
        put(m, TIMER, rd(m, 0x0109));
    }
    eng_free_flight(NULL, m->b, m->r);
    dec(m, TIMER);
    lda(m, rd(m, Z_HI));
    if (m->r->a & 0x80) {
        put(m, Z_LO, 0); sta(m, Z_HI);
        put(m, STATE, 3);
        lda(m, rd(m, PHASE)); and_(m, 0x7F); cmp(m, m->r->a, 0x05);
        bool held = m->r->a == 5;
        if (held) {
            ldy(m, rd(m, OWNER));
            lda(m, rd(m, 0x03FC + m->r->y)); and_(m, 0x7F); cmp(m, m->r->a, 0x1C);
            held = m->r->a == 0x1C;
        }
        if (!held) put(m, STATE, 1);
    }
    frame_slow(m);
}

bool eng_ball_window_original(EngRomByte rom, void *user, const EngGroundWindow *ground, EngBallWindow *w)
{
    w->ground = ground;
    for (unsigned i = 0; i < sizeof w->carry; i++) w->carry[i] = rom(user, 0x0D, (uint16_t)(0xA587 + i));
    for (unsigned i = 0; i < sizeof w->toss; i++) w->toss[i] = rom(user, 0x0D, (uint16_t)(0xA8E9 + i));
    return rom(user, 0x0D, 0xA44C) == 0xAD && rom(user, 0x0D, 0xA556) == 0xB5;
}

bool eng_ball_turn(const EngBallWindow *w, const EngBus *b, EngRegs *r, EngCallRom call, void *user)
{
    static void (*const TURN[8])(const Ball *) = { placed, free_ball, kept, carried, rolling, bouncing, passed, thrown };
    static const uint16_t ENTRY[8] = { 0xA472, 0xA49B, 0xA4CB, 0xA5A7, 0xA655, 0xA6A7, 0xA7FF, 0xA856 };
    const Ball m = { w, b, r, call, user };
    uint8_t state = rd(&m, STATE) & 0x7F;
    if (state > 7 || rd(&m, OWNER) >= 12 || rd(&m, 0x0507) >= ENG_GROUNDS || rd(&m, 0x34) != 12) return false;
    lda(&m, rd(&m, STATE));
    carry(&m, (m.r->a & 0x80) != 0);                            /* ASL */
    lda(&m, (uint8_t)(m.r->a << 1)); ldy(&m, m.r->a);
    put(&m, 0x29, (uint8_t)ENTRY[state]); put(&m, 0x2A, (uint8_t)(ENTRY[state] >> 8));
    TURN[state](&m);
    return true;
}

/* ---- content balls --------------------------------------------------------------- */

static EngBall s_ball[ENG_MAX_BALLS];
static int     s_count;
static bool    s_ok;

const EngBall *eng_ball_at(int i) { return i >= 0 && i < s_count ? &s_ball[i] : NULL; }
const EngBall *eng_ball_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++) if (!strcmp(s_ball[i].key, key)) return &s_ball[i];
    return NULL;
}

static bool percent(const char *v, uint16_t *out)
{
    char *end;
    long n = strtol(v, &end, 10);
    if (end == v || *end || n < 10 || n > 1000) return false;
    *out = (uint16_t)n;
    return true;
}

static bool load_file(const char *path, EngBall *o)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    *o = (EngBall){ .weight = 100, .bounce = 100, .roll = 100 };
    char line[256];
    int lineno = 0;
    bool ok = true;
    while (ok && fgets(line, sizeof line, f)) {
        lineno++;
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *t = eng_trim(line), *eq = strchr(t, '=');
        if (!*t) continue;
        if (!eq) { ok = false; break; }
        *eq = 0;
        char *k = eng_trim(t), *v = eng_trim(eq + 1);
        if (!strcmp(k, "key")) ok = *v && snprintf(o->key, sizeof o->key, "%s", v) < (int)sizeof o->key;
        else if (!strcmp(k, "title")) ok = snprintf(o->title, sizeof o->title, "%s", v) < (int)sizeof o->title;
        else if (!strcmp(k, "weight")) ok = percent(v, &o->weight);
        else if (!strcmp(k, "bounce")) ok = percent(v, &o->bounce);
        else if (!strcmp(k, "roll")) ok = percent(v, &o->roll);
        else if (!strcmp(k, "drawing")) {
            const char *slash = strrchr(path, '/');
            ok = *v && snprintf(o->drawing, sizeof o->drawing, "%.*s%s", slash ? (int)(slash - path) + 1 : 0, path, v) < (int)sizeof o->drawing;
        }
        else ok = false;
    }
    fclose(f);
    if (!ok) fprintf(stderr, "balls: %s line %d: not understood\n", path, lineno);
    else if (!o->key[0] || eng_ball_by_key(o->key)) { fprintf(stderr, "balls: %s: needs a key of its own\n", path); ok = false; }
    return ok;
}

static void add(const char *path)
{
    if (s_count >= ENG_MAX_BALLS) { fprintf(stderr, "balls: more than %d\n", ENG_MAX_BALLS); s_ok = false; }
    else if (load_file(path, &s_ball[s_count])) s_count++;
    else s_ok = false;
}

int eng_balls_load_dir(const char *dir)
{
    s_ok = true;
    eng_each_file(dir, ".ball", add);
    return s_ok ? s_count : -1;
}

static void scale(uint8_t *word, unsigned percent)              /* what a touch of the ground costs it */
{
    unsigned v = (word[0] | (unsigned)word[1] << 8) * 100 / percent;
    v = v < 1 ? 1 : v > 0x7FFF ? 0x7FFF : v;
    word[0] = (uint8_t)v; word[1] = (uint8_t)(v >> 8);
}

void eng_ball_on(const EngBall *o, EngStadium *s)
{
    for (int g = 0; g < ENG_GROUNDS; g++) {
        unsigned d = s->window.ball_decay[g] * 100u / o->roll;
        s->window.ball_decay[g] = (uint8_t)(d < 1 ? 1 : d > 255 ? 255 : d);
        scale(&s->window.bounce[2 * g], o->bounce);
    }
    for (int i = 0; i < 2 * ENG_GROUNDS; i++) scale(&s->window.friction[2 * i], o->roll);
    if (o->weight == 100) return;
    if (!s->has_air) s->air = (EngAir){ .gravity = 0x0100 };
    s->has_air = true;
    s->air.gravity = (uint16_t)(s->air.gravity * o->weight / 100);
    s->air.wind_x = (int16_t)(s->air.wind_x * 100 / o->weight);
    s->air.wind_y = (int16_t)(s->air.wind_y * 100 / o->weight);
}

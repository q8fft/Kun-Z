/* shots.c - content special shots: loader and per-tick interpreter (shots.h).
 *
 * RAM fields (ball = object slot 12):
 *   x sub/lo/hi $41/$4F/$5D   y $6B/$79/$87   z $95/$A3/$B1
 *   vx hi $03AD   vz lo/hi $03D4/$03E1   g lo/hi $03EE/$03FB
 *   direction $0361   speed $036E   sprite $CC   sprite step $0347
 *   counter $0190   phase $0191   ticks since launch $0110   owner $032C
 *   slot 13 (aim point) x lo/hi $50/$5E, y lo/hi $7A/$88
 */
#include "shots.h"
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#define strtok_r strtok_s
#endif

static EngShot s_shot[ENG_MAX_SHOTS];
static int     s_count;

int            eng_shot_count(void) { return s_count; }
const EngShot *eng_shot(int i) { return i >= 0 && i < s_count ? &s_shot[i] : NULL; }
const EngShot *eng_shot_by_id(uint8_t id)
{
    int i = id - ENG_SHOT_FIRST_ID;
    return id >= ENG_SHOT_FIRST_ID && i < s_count ? &s_shot[i] : NULL;
}
const EngShot *eng_shot_by_key(const char *key)
{
    for (int i = 0; i < s_count; i++)
        if (!strcmp(s_shot[i].key, key)) return &s_shot[i];
    return NULL;
}

/* ---- loader -------------------------------------------------------------------- */

static bool hexval(const char *s, long lo, long hi, long *out)
{
    char *end;
    long v = strtol(s, &end, 16);
    if (end == s || *eng_trim(end) || v < lo || v > hi) return false;
    *out = v;
    return true;
}

static int field_of(const char *w)
{
    return !strcmp(w, "x") ? F_X : !strcmp(w, "y") ? F_Y : !strcmp(w, "z") ? F_Z : -1;
}

/* Parse one `key = value` of a phase; false on error. */
static bool phase_key(EngShotPhase *p, const char *k, char *v)
{
    char w[10][24] = { "" };
    int n = sscanf(v, "%23s %23s %23s %23s %23s %23s %23s %23s %23s %23s", w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9]);
    long a, b;
    if (!strcmp(k, "sprite")) return hexval(v, 0, ENG_BALL_ANIMS - 1, &a) && (p->sprite = (int16_t)a, true);
    if (!strcmp(k, "dir")) return !strcmp(v, "forward") && (p->forward = true);
    if (!strcmp(k, "flip")) return hexval(v, 0, 7, &a) && (p->flip = (int8_t)a, true);
    if (!strcmp(k, "move")) {
        if (!strcmp(v, "yes")) p->move = true;
        else if (!strcmp(v, "no")) p->move = false;
        else return false;
        return true;
    }
    if (!strcmp(k, "count")) {
        p->count_step = !strcmp(v, "up") ? 1 : !strcmp(v, "down") ? -1 : !strcmp(v, "keep") ? 0 : 2;
        return p->count_step != 2;
    }
    if (!strcmp(k, "start")) {
        for (int i = 0; i + 1 < n; i += 2) {
            if (!strcmp(w[i], "vz") && hexval(w[i + 1], -0x8000, 0x7FFF, &a)) p->start_vz = true, p->vz = (int16_t)a;
            else if (!strcmp(w[i], "g") && hexval(w[i + 1], -0x8000, 0x7FFF, &a)) p->start_g = true, p->g = (int16_t)a;
            else if (!strcmp(w[i], "vx") && hexval(w[i + 1], -0x7FFF, 0x7FFF, &a)) p->start_vx = true, p->vx = (int16_t)a;
            else if (!strcmp(w[i], "vy") && hexval(w[i + 1], -0x7FFF, 0x7FFF, &a)) p->start_vy = true, p->vy = (int16_t)a;
            else if (!strcmp(w[i], "vy_in") && hexval(w[i + 1], -0x7FFF, 0x7FFF, &a)) p->start_vy = p->vy_in = true, p->vy = (int16_t)a;
            else if (!strcmp(w[i], "count") && hexval(w[i + 1], 0, 0xFF, &a)) p->start_count = true, p->count0 = (uint8_t)a;
            else return false;
        }
        return n >= 2 && n % 2 == 0;
    }
    if (!strcmp(k, "wave") || !strcmp(k, "add") || !strcmp(k, "fall") || !strcmp(k, "fly") || !strcmp(k, "bend")) {
        if (p->nops >= ENG_SHOT_OPS) return false;
        EngShotOp *op = &p->op[p->nops];
        if (!strcmp(k, "fall") || !strcmp(k, "fly")) {
            if (strcmp(v, "yes")) return false;
            op->kind = k[1] == 'a' ? OP_FALL : OP_FLY;
        } else if (!strcmp(k, "wave")) {
            int f = field_of(w[0]);
            if (n != 3 || (f != F_Y && f != F_Z) || !hexval(w[1], 0, 7, &a) || !hexval(w[2], 0, 0x7F, &b)) return false;
            op->kind = OP_WAVE, op->field = (uint8_t)f, op->shift = (uint8_t)a, op->value = (int16_t)b;
        } else {
            int f = field_of(w[0]);
            if (n != 2 || f < 0 || !hexval(w[1], -0x8000, 0x7FFF, &a)) return false;
            if (k[0] == 'b' && f == F_Z) return false;
            op->kind = k[0] == 'b' ? OP_BEND : OP_ADD, op->field = (uint8_t)f, op->value = (int16_t)a;
        }
        p->nops++;
        return true;
    }
    if (!strcmp(k, "until")) {
        if (!strcmp(w[0], "never") && n == 1) p->until = UNTIL_NEVER;
        else if (!strcmp(w[0], "count") && n == 2 && hexval(w[1], 0, 0xFF, &a)) p->until = UNTIL_COUNT, p->until_value = (uint8_t)a;
        else if (!strcmp(w[0], "z_above") && n == 2 && hexval(w[1], 0, 0xFF, &a)) p->until = UNTIL_Z_ABOVE, p->until_value = (uint8_t)a;
        else if (!strcmp(w[0], "z_ground") && n == 1) p->until = UNTIL_Z_GROUND;
        else if (!strcmp(w[0], "end_zone") && n == 1) p->until = UNTIL_END_ZONE;
        else return false;
        return true;
    }
    if (!strcmp(k, "then")) {
        char *save, *t = strtok_r(v, " \t", &save);
        while (t) {
            if (!strcmp(t, "aim_goal")) p->then |= THEN_AIM, p->then_aim = ENG_SHOT_AIM_GOAL;
            else if (!strcmp(t, "hold")) p->then |= THEN_HOLD;
            else if (!strcmp(t, "move")) p->then |= THEN_MOVE;
            else {
                char *arg = strtok_r(NULL, " \t", &save);
                if (!arg) return false;
                if (!strcmp(t, "phase") && hexval(arg, 1, ENG_SHOT_PHASES, &a)) p->then |= THEN_PHASE, p->then_phase = (uint8_t)a;
                else if (!strcmp(t, "aim")) {
                    static const char *const AIM[] = { "goal", "mate", "foe", "keeper" };
                    int k = 0;
                    while (k < 4 && strcmp(arg, AIM[k])) k++;
                    if (k == 4) return false;
                    p->then |= THEN_AIM, p->then_aim = (uint8_t)k;
                }
                else if (!strcmp(t, "speed") && hexval(arg, -0x80, 0x7F, &a)) p->then |= THEN_SPEED, p->then_speed = (int8_t)a;
                else if (!strcmp(t, "dir") && hexval(arg, 0, 0xFF, &a)) p->then |= THEN_DIR, p->then_dir = (uint8_t)a;
                else if (!strcmp(t, "sound") && hexval(arg, 1, 0x7F, &a)) p->then |= THEN_SOUND, p->then_sound = (uint8_t)a;
                else if (!strcmp(t, "count") && hexval(arg, 0, 0xFF, &a)) p->then |= THEN_COUNT, p->then_count = (uint8_t)a;
                else return false;
            }
            t = strtok_r(NULL, " \t", &save);
        }
        return p->then != 0;
    }
    return false;
}

/* [hit] and [keeper] keys (shots.h). */
static bool hit_key(EngShotHit *h, int sec, const char *k, const char *v)
{
    long a;
    if (sec == 1 && !strcmp(k, "player")) {
        h->player = !strcmp(v, "knock") ? ENG_HIT_KNOCK : !strcmp(v, "through") ? ENG_HIT_THROUGH : 0xFF;
        return h->player != 0xFF;
    }
    if (sec == 1 && !strcmp(k, "ball")) {
        h->ball = !strcmp(v, "continue") ? ENG_BALL_CONTINUE : !strcmp(v, "stop") ? ENG_BALL_STOP : 0xFF;
        return h->ball != 0xFF;
    }
    if (sec == 1 && !strcmp(k, "launch")) return hexval(v, 0, ENG_HIT_MAX_SCALE, &a) && (h->launch = (uint8_t)a, true);
    if (sec == 1 && !strcmp(k, "push")) return hexval(v, 0, ENG_HIT_MAX_SCALE, &a) && (h->push = (uint8_t)a, true);
    if (sec == 2 && !strcmp(k, "save")) {
        h->save = !strcmp(v, "roll") ? ENG_SAVE_ROLL : !strcmp(v, "always") ? ENG_SAVE_ALWAYS
                  : !strcmp(v, "never") ? ENG_SAVE_NEVER : 0xFF;
        return h->save != 0xFF;
    }
    return false;
}

static bool load_file(const char *path, EngShot *s)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    memset(s, 0, sizeof(*s));
    s->speed = 0x38;
    for (int i = 0; i < ENG_SHOT_PHASES; i++) s->phase[i].sprite = -1, s->phase[i].flip = -1, s->phase[i].move = true;
    s->hit.launch = 4, s->hit.push = 1;                     /* the game's (0D:A243) */
    char line[256];
    int phase = -1, sec = 0, lineno = 0;                    /* sec: 1 [hit], 2 [keeper] */
    bool ok = true;
    while (ok && fgets(line, sizeof(line), f)) {
        lineno++;
        char *h = strchr(line, '#');
        if (h) *h = 0;
        char *t = eng_trim(line);
        if (!*t) continue;
        int n;
        if (sscanf(t, "[phase %d]", &n) == 1) {
            if (n < 1 || n > ENG_SHOT_PHASES) { ok = false; break; }
            phase = n - 1, sec = 0;
            s->phase[phase].used = true;
            continue;
        }
        if (!strcmp(t, "[hit]") || !strcmp(t, "[keeper]")) { sec = t[1] == 'h' ? 1 : 2; phase = -1; continue; }
        char *eq = strchr(t, '=');
        if (!eq) { ok = false; break; }
        *eq = 0;
        char *k = eng_trim(t), *v = eng_trim(eq + 1);
        long a;
        if (!strcmp(k, "sound") && phase < 0 && sec < 2 && strlen(v) < sizeof s->sound)
            snprintf(sec ? s->hit_sound : s->sound, sizeof s->sound, "%s", v);
        else if (sec) ok = hit_key(&s->hit, sec, k, v);
        else if (phase >= 0) ok = phase_key(&s->phase[phase], k, v);
        else if (!strcmp(k, "key")) {
            ok = strlen(v) < sizeof(s->key);
            if (ok) snprintf(s->key, sizeof(s->key), "%s", v);
        }
        else if (!strcmp(k, "title")) snprintf(s->title, sizeof(s->title), "%s", v);
        else if (!strcmp(k, "speed")) ok = hexval(v, 0, 0xFF, &a) && (s->speed = (uint8_t)a, s->has_speed = true);
        else if (!strcmp(k, "base")) ok = hexval(v, 0x80, 0x80 + ENG_ORIG_SHOTS - 1, &a) && (s->base = (uint8_t)a, true);
        else if (!strcmp(k, "sprite")) ok = hexval(v, 0, ENG_BALL_ANIMS - 1, &a) && (s->sprite = (uint8_t)a, s->has_sprite = true);
        else ok = false;
    }
    fclose(f);
    if (!ok) fprintf(stderr, "shots: %s line %d: not understood\n", path, lineno);
    else if (!s->key[0] || !s->phase[0].used) { fprintf(stderr, "shots: %s: needs a key and [phase 1]\n", path); ok = false; }
    for (int i = 0; ok && i < ENG_SHOT_PHASES; i++)
        if ((s->phase[i].then & THEN_PHASE) && !s->phase[s->phase[i].then_phase - 1].used) {
            fprintf(stderr, "shots: %s: phase %d goes to an undefined phase\n", path, i + 1);
            ok = false;
        }
    return ok;
}

static int by_key(const void *a, const void *b) { return strcmp(((const EngShot *)a)->key, ((const EngShot *)b)->key); }

static void add(const char *path)
{
    if (s_count < ENG_MAX_SHOTS && load_file(path, &s_shot[s_count])) s_count++;
}

int eng_shots_load_dir(const char *dir)
{
    int first = s_count;                    /* ids given to an earlier pack's shots stay */
    eng_each_file(dir, ".shot", add);
    qsort(s_shot + first, (size_t)(s_count - first), sizeof(EngShot), by_key);
    for (int i = first; i < s_count; i++) {
        s_shot[i].id = (uint8_t)(ENG_SHOT_FIRST_ID + i);
        if (eng_shot_by_key(s_shot[i].key) != &s_shot[i])
            fprintf(stderr, "shots: duplicate key %s\n", s_shot[i].key);
    }
    return s_count;
}

const EngShot *eng_shot_put(const char *path)
{
    EngShot s;
    if (!load_file(path, &s)) return NULL;
    int i = 0;
    while (i < s_count && strcmp(s_shot[i].key, s.key)) i++;
    if (i == ENG_MAX_SHOTS) return NULL;
    s.id = (uint8_t)(ENG_SHOT_FIRST_ID + i);
    s_shot[i] = s;
    if (i == s_count) s_count++;
    return &s_shot[i];
}

/* ---- interpreter ----------------------------------------------------------------- */

static const uint16_t FIELD_SUB[3] = { 0x41, 0x6B, 0x95 };   /* x, y, z: sub, lo = +$0E, hi = +$1C */

/* 24-bit field += signed 16-bit velocity in 1/256 px (sign-extended hi). */
static void add24(const EngBus *b, int field, int16_t v)
{
    uint16_t a = FIELD_SUB[field];
    uint32_t cur = (uint32_t)eng_rd(b, a) | (uint32_t)eng_rd(b, (uint16_t)(a + 0x0E)) << 8
                   | (uint32_t)eng_rd(b, (uint16_t)(a + 0x1C)) << 16;
    cur = (cur + (uint32_t)(int32_t)v) & 0xFFFFFFu;
    eng_wr(b, a, (uint8_t)cur);
    eng_wr(b, (uint16_t)(a + 0x0E), (uint8_t)(cur >> 8));
    eng_wr(b, (uint16_t)(a + 0x1C), (uint8_t)(cur >> 16));
}

/* 16-bit pixel field (lo, hi) += d, as the original wave handlers. */
static void add16px(const EngBus *b, int field, int d)
{
    uint16_t a = (uint16_t)(FIELD_SUB[field] + 0x0E);
    unsigned cur = eng_rd(b, a) | eng_rd(b, (uint16_t)(a + 0x0E)) << 8;
    cur = (cur + (unsigned)d) & 0xFFFFu;
    eng_wr(b, a, (uint8_t)cur);
    eng_wr(b, (uint16_t)(a + 0x0E), (uint8_t)(cur >> 8));
}

static int16_t rd16(const EngBus *b, uint16_t lo, uint16_t hi) { return (int16_t)(eng_rd(b, lo) | eng_rd(b, hi) << 8); }
static void wr16(const EngBus *b, uint16_t lo, uint16_t hi, int16_t v)
{
    eng_wr(b, lo, (uint8_t)v);
    eng_wr(b, hi, (uint8_t)((uint16_t)v >> 8));
}

/* ---- what the ball does to the players it touches ------------------------------- */

bool eng_shot_hit_is_game(const EngShot *s)
{
    const EngShotHit *h = &s->hit;
    return h->player == ENG_HIT_KNOCK && h->ball == ENG_BALL_CONTINUE && h->save == ENG_SAVE_ROLL
           && h->launch == 4 && h->push == 1;
}

static int16_t scale16(int16_t v, int n)
{
    long r = (long)v * n;
    return (int16_t)(r > 0x7FFF ? 0x7FFF : r < -0x8000 ? -0x8000 : r);
}

void eng_shot_knock(const EngShot *s, const EngBus *b, uint8_t x)
{
    eng_wr(b, (uint16_t)(0x0445 + x), (uint8_t)(eng_rd(b, (uint16_t)(0x0445 + x)) & ~0x10));
    wr16(b, (uint16_t)(0x0394 + x), (uint16_t)(0x03A1 + x), scale16(rd16(b, (uint16_t)(0x0394 + x), (uint16_t)(0x03A1 + x)), s->hit.push));
    wr16(b, (uint16_t)(0x03C8 + x), (uint16_t)(0x03D5 + x), scale16(rd16(b, (uint16_t)(0x03C8 + x), (uint16_t)(0x03D5 + x)), s->hit.launch));
}

uint8_t eng_shot_keeper(const EngShot *s, uint8_t rolled)
{
    return s->hit.save == ENG_SAVE_ALWAYS ? 0 : s->hit.save == ENG_SAVE_NEVER ? 1 : rolled;
}

/* Side 2 attacks towards x = 0: forward is the other way round. */
static bool leftwards(const EngBus *b) { return eng_rd(b, 0x032C) >= 6; }

uint8_t eng_shot_target(uint8_t kind, const EngBus *b)
{
    if (kind == ENG_SHOT_AIM_GOAL) return 12;
    uint8_t last = eng_rd(b, 0x032C), mine = last >= 6 ? 6 : 0, theirs = (uint8_t)(6 - mine);
    if (kind == ENG_SHOT_AIM_KEEPER) return (uint8_t)(theirs + 5);
    uint8_t from = kind == ENG_SHOT_AIM_MATE ? mine : theirs, best = 12;
    long bx = eng_rd(b, 0x4F) | eng_rd(b, 0x5D) << 8, by = eng_rd(b, 0x79) | eng_rd(b, 0x87) << 8, near = 0;
    for (uint8_t x = from; x < from + 5; x++) {                  /* the field players; +5 is the keeper */
        if (x == last) continue;
        long dx = (eng_rd(b, (uint16_t)(0x43 + x)) | eng_rd(b, (uint16_t)(0x51 + x)) << 8) - bx;
        long dy = (eng_rd(b, (uint16_t)(0x6D + x)) | eng_rd(b, (uint16_t)(0x7B + x)) << 8) - by;
        if (best == 12 || dx * dx + dy * dy < near) best = x, near = dx * dx + dy * dy;
    }
    return best;
}

static void enter(const EngShotPhase *p, const EngBus *b)
{
    if (p->start_vx) wr16(b, 0x03A0, 0x03AD, (int16_t)(leftwards(b) ? -p->vx : p->vx));
    if (p->start_vy) {
        bool far_side = (eng_rd(b, 0x79) | eng_rd(b, 0x87) << 8) >= 0xE8;       /* the centre spot's y */
        wr16(b, 0x03BA, 0x03C7, (int16_t)(p->vy_in && far_side ? -p->vy : p->vy));
    }
    if (p->start_vz) wr16(b, 0x03D4, 0x03E1, p->vz);
    if (p->start_g) wr16(b, 0x03EE, 0x03FB, p->g);
    if (p->start_count) eng_wr(b, 0x0190, p->count0);
}

void eng_shot_launch(const EngShot *s, const EngContent *c, const EngBus *b)
{
    eng_wr(b, 0x036E, s->base && !s->has_speed ? c->shot_speed[s->base & 0x7F] : s->speed);
}

bool eng_shot_tick(const EngShot *s, const EngContent *c, const EngBus *b, const EngShotHost *host)
{
    uint8_t pi = eng_rd(b, 0x0191);
    if (pi >= ENG_SHOT_PHASES || !s->phase[pi].used) pi = 0;
    const EngShotPhase *p = &s->phase[pi];
    if (pi == 0 && eng_rd(b, 0x0110) == 1) enter(p, b);          /* first tick after release */

    if (p->forward) eng_wr(b, 0x0361, leftwards(b) ? 0xC0 : 0x40);
    uint8_t cnt = eng_rd(b, 0x0190);
    for (int i = 0; i < p->nops; i++) {
        const EngShotOp *op = &p->op[i];
        if (op->kind == OP_WAVE) add16px(b, op->field, ((cnt >> op->shift) & 1) ? -op->value : op->value);
        else if (op->kind == OP_ADD) add24(b, op->field, op->value);
        else if (op->kind == OP_FLY) {
            add24(b, F_Y, rd16(b, 0x03BA, 0x03C7));
            add24(b, F_X, rd16(b, 0x03A0, 0x03AD));
        } else if (op->kind == OP_BEND) {
            uint16_t lo = op->field == F_X ? 0x03A0 : 0x03BA, hi = op->field == F_X ? 0x03AD : 0x03C7;
            int v = op->field == F_X && leftwards(b) ? -op->value : op->value;
            wr16(b, lo, hi, (int16_t)(rd16(b, lo, hi) + v));
        } else {                                                 /* fall: z += vz; vz -= g */
            int16_t vz = rd16(b, 0x03D4, 0x03E1), g = rd16(b, 0x03EE, 0x03FB);
            add24(b, F_Z, vz);
            wr16(b, 0x03D4, 0x03E1, (int16_t)(vz - g));
        }
    }
    cnt = (uint8_t)(cnt + p->count_step);
    eng_wr(b, 0x0190, cnt);

    bool done;
    switch (p->until) {
    case UNTIL_COUNT:    done = p->count_step < 0 ? cnt == p->until_value : cnt >= p->until_value; break;
    case UNTIL_Z_ABOVE:  done = eng_rd(b, 0xB1) == 0 && eng_rd(b, 0xA3) >= p->until_value; break;
    case UNTIL_Z_GROUND: done = (eng_rd(b, 0xB1) & 0x80) != 0;
                         if (done) { eng_wr(b, 0xA3, 0); eng_wr(b, 0xB1, 0); }
                         break;
    case UNTIL_END_ZONE: done = eng_rd(b, 0x5D) == 0 || eng_rd(b, 0x5D) == 3; break;
    default:             done = false;
    }
    bool hold = !p->move;
    if (!done) return hold;

    if (p->then & THEN_COUNT) eng_wr(b, 0x0190, p->then_count);
    if (p->then & THEN_DIR) eng_wr(b, 0x0361, p->then_dir);
    if (p->then & THEN_AIM) {
        uint8_t to = eng_shot_target(p->then_aim, b);
        if (to == 12) {                                          /* as 0D:ACCC: aim slot 13 at the goal */
            int side = leftwards(b);
            eng_wr(b, 0x50, c->goal_point[side][0]);
            eng_wr(b, 0x5E, c->goal_point[side][1]);
            eng_wr(b, 0x7A, c->goal_point[side][2]);
            eng_wr(b, 0x88, c->goal_point[side][3]);
        } else {                                                 /* slot 13 = where that player stands */
            eng_wr(b, 0x50, eng_rd(b, (uint16_t)(0x43 + to)));
            eng_wr(b, 0x5E, eng_rd(b, (uint16_t)(0x51 + to)));
            eng_wr(b, 0x7A, eng_rd(b, (uint16_t)(0x6D + to)));
            eng_wr(b, 0x88, eng_rd(b, (uint16_t)(0x7B + to)));
        }
        eng_wr(b, 0x0361, host->aim(host->user));
        if (host->aimed) host->aimed(host->user, p->then_aim, to);
    }
    if (p->then & THEN_SPEED) eng_wr(b, 0x036E, (uint8_t)(eng_rd(b, 0x036E) + p->then_speed));
    if (p->then & THEN_PHASE) {
        eng_wr(b, 0x0191, (uint8_t)(p->then_phase - 1));
        enter(&s->phase[p->then_phase - 1], b);
    }
    if (p->then & THEN_SOUND) host->sound(host->user, p->then_sound);
    if (p->then & THEN_HOLD) hold = true;
    if (p->then & THEN_MOVE) hold = false;
    return hold;
}

void eng_shot_sprite(const EngShot *s, const EngContent *c, const EngBus *b)
{
    uint8_t pi = eng_rd(b, 0x0191);
    int row = pi < ENG_SHOT_PHASES && s->phase[pi].used && s->phase[pi].sprite >= 0 ? s->phase[pi].sprite
              : s->base && !s->has_sprite ? s->base & 0x7F : s->sprite;
    eng_wr(b, 0x19, (uint8_t)row);
    uint8_t step = (uint8_t)(eng_rd(b, 0x0347) + 1);
    if (step >= c->ball_anim_len[row]) step = 0;
    eng_wr(b, 0x0347, step);
    uint8_t spr = c->ball_anim[row][step & 7];
    if (eng_rd(b, 0x03AD) & 0x80) spr ^= 0x80;                   /* flip when vx < 0 */
    const EngShotPhase *p = &s->phase[pi < ENG_SHOT_PHASES ? pi : 0];
    if (p->flip >= 0 && !((uint8_t)(eng_rd(b, 0x0190) - p->count_step) >> p->flip & 1)) spr ^= 0x80;
    eng_wr(b, 0xCC, spr);
}

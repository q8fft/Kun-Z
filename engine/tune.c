/* tune.c - the game's own tunes as programs: read from the cartridge, changed, written back (tune.h). */
#include "tune.h"
#include "music.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EVENT, VOICE, ENVELOPE, DRUMS, HEADER };
static const char KIND[] = "evndh";
#define MAXB 256
#define MAXR 64
#define LOW  0x8000                     /* the sound bank, as the driver sees it */
#define HIGH 0xC000

typedef struct {
    char     name[8];                   /* "9A3C"; "i3" inserted; "n1" new; "u4" a copy (unroll); "p2" a name a play was given (own) */
    uint16_t addr;                      /* in the cartridge; 0 for the others */
    int      anchor;                    /* what it was put before or after (side 'b' or 'a'), or -1 */
    char     side;
    uint8_t  kind, tracks;              /* tracks that reach an event (bit x); a voice: bit 0 = a music pulse uses its envelope */
    uint16_t n;
    uint8_t  b[MAXB];
    uint8_t  nref, ref_at[MAXR];        /* pointer fields: offset in b */
    int      ref[MAXR];                 /* the item they lead to, or -1: the address in b as it is */
    uint64_t order;                     /* the original's order when opened: cartridge address << 32 */
    bool     gone;
    int      orig;                      /* index of the unchanged copy kept in Tune.orig_text, or -1 */
    uint16_t at;                        /* where tune_write put it */
} Item;

struct Tune {
    TuneRd   rd;
    void    *user;
    bool     music;
    Item    *it;
    int      n, cap;
    int      own[HIGH - LOW];           /* item + 1 owning each byte of the bank */
    char   **orig;                      /* the original text of changed items */
    int      norig, inserted, fresh, copies;
    int     *seq, nseq, *pos;           /* the items in the order they are written (gone ones too); pos: each item's place in seq */
    char    *err;
    size_t   errn;
    bool     failed;
};

static bool fail(Tune *t, const char *fmt, ...)
{
    if (t->failed) return false;
    va_list ap;
    va_start(ap, fmt);
    if (t->err && t->errn) vsnprintf(t->err, t->errn, fmt, ap);
    va_end(ap);
    t->failed = true;
    return false;
}

static uint8_t rd(const Tune *t, uint16_t a) { return t->rd(t->user, a); }
static uint16_t rd16(const Tune *t, uint16_t a) { return (uint16_t)(rd(t, a) | rd(t, (uint16_t)(a + 1)) << 8); }
static bool inside(uint16_t a, unsigned n) { return a >= LOW && a + n <= HIGH; }

static int add(Tune *t, uint8_t kind)
{
    if (t->n == t->cap) {
        int cap = t->cap ? 2 * t->cap : 256;
        Item *more = realloc(t->it, (size_t)cap * sizeof *more);
        if (!more) return fail(t, "out of memory"), -1;
        t->it = more, t->cap = cap;
    }
    Item *i = &t->it[t->n];
    memset(i, 0, sizeof *i);
    i->kind = kind;
    i->orig = -1;
    i->anchor = -1;
    return t->n++;
}

static int item_named(const Tune *t, const char *name)
{
    for (int i = 0; i < t->n; i++) if (!strcmp(t->it[i].name, name)) return i;
    return -1;
}

static void ref(Item *i, uint8_t at, int to) { i->ref_at[i->nref] = at; i->ref[i->nref++] = to; }

/* ---- events -------------------------------------------------------------------------------- */

/* Commands $C0-$DD: name, bytes after the op (the pointer last), whether the last two are a pointer, signed. */
static const struct { const char *name; uint8_t args; bool ptr, sign; } CMD[0x1E] = {
    { "setnote", 1 }, { "addnote", 1, false, true }, { "fine", 1 }, { "slide", 1, false, true }, { "volume", 1 },
    { "addvolume", 1, false, true }, { "accent", 1 }, { "gate", 1 }, { "gatecap", 1 }, { "rest", 0 }, { "keyon", 0 },
    { "keyoff", 0 }, { "tempo", 1 }, { "instrument", 2, true }, { "loop", 3, true }, { "loop2", 3, true }, { "jump", 2, true },
    { "call", 2, true }, { "return", 0 }, { "end", 0 }, { "sweep", 1 }, { "pause", 0 }, { "tie", 0 }, { "untie", 0 },
    { "transpose", 1, false, true }, { "request", 1 }, { "repeat", 1 }, { "vibrato", 3 }, { "vibratoon", 0 }, { "vibratooff", 0 },
};

static bool is_music_track(uint8_t tracks) { return (tracks & 0x0F) != 0; }
static bool ends(uint8_t op) { return op == 0xD0 || op == 0xD2 || op == 0xD3 || op >= 0xDE; }       /* nothing after it runs */
static unsigned event_size(uint8_t op, bool music)
{
    if (op < 0x40) return 1;
    if (op < 0xC0) return music && op >= 0x80 ? 2 : 1;
    return op >= 0xDE ? 1 : 1u + CMD[op - 0xC0].args;
}

static bool claim(Tune *t, int i, uint16_t a, unsigned n)
{
    if (!inside(a, n)) return fail(t, "%04X: outside the sound bank", a);
    for (unsigned k = 0; k < n; k++) {
        int *o = &t->own[a + k - LOW];
        if (*o && *o != i + 1) return fail(t, "%04X: two things share its bytes", a + k);
        *o = i + 1;
    }
    return true;
}

static int at_addr(const Tune *t, uint16_t a) { int o = a >= LOW && a < HIGH ? t->own[a - LOW] - 1 : -1; return o >= 0 && t->it[o].addr == a ? o : -1; }

/* Follow a track from a: every event it can reach, as the driver reads them. */
static void walk(Tune *t, uint16_t start, uint8_t x)
{
    uint16_t todo[1024];
    int ntodo = 0;
    todo[ntodo++] = start;
    while (ntodo && !t->failed) {
        uint16_t a = todo[--ntodo];
        int i = at_addr(t, a);
        bool music = x < 4;
        if (i >= 0) {
            Item *e = &t->it[i];
            if (e->kind != EVENT) { fail(t, "%04X: an event and a record at once", a); return; }
            if (is_music_track(e->tracks) != music) { fail(t, "%04X: read by a music track and an effect track", a); return; }
            if (e->tracks & 1 << x) continue;
            e->tracks |= (uint8_t)(1 << x);
            continue;                                   /* its followers already have the other track's bit: add it there too */
        }
        if (!inside(a, 1)) { fail(t, "%04X: a track leaves the sound bank", a); return; }
        uint8_t op = rd(t, a);
        unsigned n = event_size(op, music);
        if ((i = add(t, EVENT)) < 0 || !claim(t, i, a, n)) return;
        Item *e = &t->it[i];
        snprintf(e->name, sizeof e->name, "%04X", a);
        e->addr = a, e->n = (uint16_t)n, e->tracks = (uint8_t)(1 << x);
        for (unsigned k = 0; k < n; k++) e->b[k] = rd(t, (uint16_t)(a + k));
        bool jumps = op >= 0xC0 && op < 0xDE && CMD[op - 0xC0].ptr && op != 0xCD;
        if (op >= 0xC0 && op < 0xDE && CMD[op - 0xC0].ptr) ref(e, (uint8_t)(n - 2), -1);   /* resolved below */
        if (ntodo + 2 > 1024) { fail(t, "%04X: too many branches", a); return; }
        if (jumps) todo[ntodo++] = rd16(t, (uint16_t)(a + n - 2));
        if (!ends(op)) todo[ntodo++] = (uint16_t)(a + n);
    }
}

/* A track bit that reaches an event reaches what follows it: walk again with the bits known. */
static void spread(Tune *t)
{
    for (bool more = true; more && !t->failed;) {
        more = false;
        for (int i = 0; i < t->n; i++) {
            Item *e = &t->it[i];
            if (e->kind != EVENT) continue;
            uint8_t op = e->b[0];
            uint16_t next[2];
            int nn = 0;
            if (!ends(op)) next[nn++] = (uint16_t)(e->addr + e->n);
            if (op >= 0xCE && op <= 0xD1) next[nn++] = (uint16_t)(e->b[e->n - 2] | e->b[e->n - 1] << 8);
            for (int k = 0; k < nn; k++) {
                int j = at_addr(t, next[k]);
                if (j >= 0 && (t->it[j].tracks | e->tracks) != t->it[j].tracks) { t->it[j].tracks |= e->tracks; more = true; }
            }
        }
    }
}

/* ---- records -------------------------------------------------------------------------------- */

static int envelope_at(Tune *t, uint16_t a)
{
    int i = at_addr(t, a);
    if (i >= 0) return t->it[i].kind == ENVELOPE ? i : (fail(t, "%04X: an envelope and something else", a), -1);
    unsigned n = 3;
    while (n + 2 <= MAXB && inside(a, n + 2) && rd(t, (uint16_t)(a + n + 1))) n += 2;
    n += 2;
    if (n > MAXB) return fail(t, "%04X: an envelope without an end", a), -1;
    if ((i = add(t, ENVELOPE)) < 0 || !claim(t, i, a, n)) return -1;
    Item *e = &t->it[i];
    snprintf(e->name, sizeof e->name, "%04X", a);
    e->addr = a, e->n = (uint16_t)n;
    for (unsigned k = 0; k < n; k++) e->b[k] = rd(t, (uint16_t)(a + k));
    return i;
}

static int voice_at(Tune *t, uint16_t a, bool envelope)
{
    int i = at_addr(t, a);
    if (i < 0) {
        if ((i = add(t, VOICE)) < 0 || !claim(t, i, a, 4)) return -1;
        Item *v = &t->it[i];
        snprintf(v->name, sizeof v->name, "%04X", a);
        v->addr = a, v->n = 4;
        for (int k = 0; k < 4; k++) v->b[k] = rd(t, (uint16_t)(a + k));
        ref(v, 0, -1);
    } else if (t->it[i].kind != VOICE) return fail(t, "%04X: a voice and something else", a), -1;
    if (envelope && !(t->it[i].tracks & 1)) {
        uint16_t e = (uint16_t)(t->it[i].b[0] | t->it[i].b[1] << 8);
        t->it[i].tracks |= 1;
        if (inside(e, 5)) { int k = envelope_at(t, e); t->it[i].ref[0] = k; }
    }
    return i;
}

static int drums_at(Tune *t, uint16_t a, unsigned count)
{
    int i = at_addr(t, a);
    if (i >= 0) return t->it[i].kind == DRUMS && t->it[i].n >= 4 * count ? i : (fail(t, "%04X: a drum kit and something else", a), -1);
    if (count > MAXR) return fail(t, "%04X: more than %d drums", a, MAXR), -1;
    if ((i = add(t, DRUMS)) < 0 || !claim(t, i, a, 4 * count)) return -1;
    snprintf(t->it[i].name, sizeof t->it[i].name, "%04X", a);
    t->it[i].addr = a, t->it[i].n = (uint16_t)(4 * count);
    for (unsigned k = 0; k < 4 * count; k++) t->it[i].b[k] = rd(t, (uint16_t)(a + k));
    for (unsigned d = 0; d < count && !t->failed; d++) {
        uint16_t e = (uint16_t)(t->it[i].b[4 * d] | t->it[i].b[4 * d + 1] << 8);
        int k = inside(e, 5) ? envelope_at(t, e) : -1;
        ref(&t->it[i], (uint8_t)(4 * d), k);
    }
    return i;
}

/* What an instrument command leads to depends on the tracks that read it. */
static void resolve(Tune *t)
{
    unsigned drums = 0;                                 /* the noise track's highest drum + 1 */
    for (int i = 0; i < t->n; i++) {
        Item *e = &t->it[i];
        if (e->kind != EVENT || !(e->tracks & 8) || e->b[0] < 0x40 || e->b[0] >= 0xC0) continue;
        for (int j = 0; j < t->n; j++) {                /* every transposition the track meets */
            Item *d = &t->it[j];
            unsigned shift = d->kind == EVENT && (d->tracks & 8) && d->b[0] == 0xD8 ? d->b[1] : 0;
            if (j && !shift) continue;
            unsigned n = ((e->b[0] & 0x3F) + shift) & 0x3F;
            if (n + 1 > drums) drums = n + 1;
        }
    }
    int count = t->n;
    for (int i = 0; i < count && !t->failed; i++) {
        Item *e = &t->it[i];
        if (e->kind != EVENT || !e->nref) continue;
        uint16_t a = (uint16_t)(e->b[e->n - 2] | e->b[e->n - 1] << 8);
        uint8_t op = e->b[0], x = e->tracks;
        int to = -1;
        if (op != 0xCD) to = at_addr(t, a);             /* a jump, a call, a loop: an event */
        else if (x & 3) { if ((x & ~3) & 0x0F) fail(t, "%04X: an instrument for a pulse and another track", e->addr); to = voice_at(t, a, true); }
        else if (x & 8) { if (x & 0xF7) fail(t, "%04X: a drum kit for another track too", e->addr); to = drums && inside(a, 4 * drums) ? drums_at(t, a, drums) : -1; }
        else if (x & 0xB0) { if (inside(a, 4)) to = voice_at(t, a, false); }      /* effects on pulses and noise; the triangle has none */
        t->it[i].ref[0] = to;
    }
}

/* ---- text ------------------------------------------------------------------------------------ */

typedef struct { char *s; size_t n, cap; } Buf;
static void out(Buf *b, const char *fmt, ...)
{
    va_list ap;
    for (;;) {
        va_start(ap, fmt);
        int k = vsnprintf(b->s ? b->s + b->n : NULL, b->s ? b->cap - b->n : 0, fmt, ap);
        va_end(ap);
        if (k < 0) return;
        if (b->s && b->n + (size_t)k < b->cap) { b->n += (size_t)k; return; }
        size_t cap = b->cap ? 2 * b->cap + (size_t)k : 4096 + (size_t)k;
        char *more = realloc(b->s, cap);
        if (!more) return;
        b->s = more, b->cap = cap;
    }
}

static void ptr_text(const Tune *t, const Item *i, int r, Buf *b)
{
    if (i->ref[r] >= 0) out(b, " @%s", t->it[i->ref[r]].name);
    else out(b, " #%04X", i->b[i->ref_at[r]] | i->b[i->ref_at[r] + 1] << 8);
}

static void text_of(const Tune *t, const Item *i, Buf *b)
{
    const uint8_t *v = i->b;
    switch (i->kind) {
    case EVENT: {
        bool music = is_music_track(i->tracks);
        uint8_t op = v[0];
        if (op < 0x40) { out(b, "%s %u", music ? "len" : "wait", op); return; }
        if (op < 0xC0) {
            if (!music) out(b, "pitch %u", op - 0x40);
            else if (op < 0x80) out(b, "note %u", op & 0x3F);
            else out(b, "note %u %u", op & 0x3F, v[1]);
            return;
        }
        if (op >= 0xDE) { out(b, "stop %u", op); return; }
        const char *name = CMD[op - 0xC0].name;
        unsigned args = CMD[op - 0xC0].args - (CMD[op - 0xC0].ptr ? 2 : 0);
        out(b, "%s", name);
        for (unsigned k = 0; k < args; k++) out(b, CMD[op - 0xC0].sign ? " %d" : " %u", CMD[op - 0xC0].sign ? (int)(int8_t)v[1 + k] : v[1 + k]);
        if (CMD[op - 0xC0].ptr) ptr_text(t, i, 0, b);
        return;
    }
    case VOICE:
        out(b, "voice");
        ptr_text(t, i, 0, b);
        out(b, " %u %u", v[2], v[3]);
        return;
    case ENVELOPE:
        out(b, "envelope %u %u %d", v[0], v[1], (int8_t)v[2]);
        for (unsigned k = 3; k + 1 < i->n; k += 2) out(b, " %d %u", (int8_t)v[k], v[k + 1]);
        return;
    case DRUMS:
        out(b, "drums");
        for (int r = 0; r < i->nref; r++) { ptr_text(t, i, r, b); out(b, " %u %u", v[4 * r + 2], v[4 * r + 3]); }
        return;
    case HEADER: {
        out(b, "header %u", v[0]);
        int r = 0;
        for (unsigned k = 1; k < i->n - 1; k++) {
            if (r < i->nref && i->ref_at[r] == k) { ptr_text(t, i, r++, b); k++; }
            else out(b, " %u", v[k]);
        }
        out(b, " %u", v[i->n - 1]);
        return;
    }
    }
}

/* Read a word: a number (may be negative) or a pointer. */
static const char *word(const char *p, char *w, size_t n)
{
    while (*p == ' ' || *p == '\t') p++;
    size_t k = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') { if (k + 1 < n) w[k++] = *p; p++; }
    w[k] = 0;
    return p;
}
static bool number(const char *w, int lo, int hi, uint8_t *v)
{
    char *end;
    long x = strtol(w, &end, 10);
    if (!*w || *end || x < lo || x > hi) return false;
    *v = (uint8_t)x;
    return true;
}
/* A pointer: `@name` an item, `#ABCD` an address as it is. An item that is not here yet stays the address. */
static bool pointer(Tune *t, Item *i, uint8_t at, const char *w)
{
    unsigned a = 0;
    char *end;
    if (w[0] == '@') {
        int k = item_named(t, w + 1);
        if (k >= 0 && !t->it[k].gone) { i->b[at] = 0, i->b[at + 1] = 0; ref(i, at, k); return true; }
        a = (unsigned)strtoul(w + 1, &end, 16);
        if (strlen(w + 1) != 4 || *end) return false;
    } else if (w[0] == '#') {
        a = (unsigned)strtoul(w + 1, &end, 16);
        if (strlen(w + 1) != 4 || *end) return false;
    } else return false;
    i->b[at] = (uint8_t)a, i->b[at + 1] = (uint8_t)(a >> 8);
    ref(i, at, -1);
    return true;
}

/* Text into item i (its kind and tracks stay; its bytes and pointers are new). */
static bool parse(Tune *t, Item *i, const char *p)
{
    char w[32], name[32];
    uint8_t v;
    p = word(p, name, sizeof name);
    i->n = 0, i->nref = 0;
    bool music = is_music_track(i->tracks);
#define NUM(lo, hi) (p = word(p, w, sizeof w), number(w, lo, hi, &v))
#define PTR(at) (p = word(p, w, sizeof w), pointer(t, i, (uint8_t)(at), w))
    if (i->kind == EVENT) {
        if (!strcmp(name, music ? "len" : "wait")) { if (!NUM(0, 63)) return false; i->b[i->n++] = v; }
        else if (music && !strcmp(name, "note")) {
            if (!NUM(0, 63)) return false;
            uint8_t note = v;
            p = word(p, w, sizeof w);
            if (!*w) i->b[i->n++] = (uint8_t)(0x40 + note);
            else if (number(w, 0, 255, &v)) { i->b[i->n++] = (uint8_t)(0x80 + note); i->b[i->n++] = v; }
            else return false;
        } else if (!music && !strcmp(name, "pitch")) { if (!NUM(0, 127)) return false; i->b[i->n++] = (uint8_t)(0x40 + v); }
        else if (!strcmp(name, "stop")) { if (!NUM(0xDE, 0xFF)) return false; i->b[i->n++] = v; }
        else {
            int op = 0;
            while (op < 0x1E && strcmp(CMD[op].name, name)) op++;
            if (op == 0x1E) return false;
            i->b[i->n++] = (uint8_t)(0xC0 + op);
            unsigned args = CMD[op].args - (CMD[op].ptr ? 2 : 0);
            for (unsigned k = 0; k < args; k++) {
                if (!NUM(CMD[op].sign ? -128 : 0, CMD[op].sign ? 127 : 255)) return false;
                i->b[i->n++] = v;
            }
            if (CMD[op].ptr) { if (!PTR(i->n)) return false; i->n += 2; }
        }
    } else if (i->kind == VOICE) {
        if (strcmp(name, "voice") || !PTR(0)) return false;
        i->n = 2;
        for (int k = 0; k < 2; k++) { if (!NUM(0, 255)) return false; i->b[i->n++] = v; }
    } else if (i->kind == ENVELOPE) {
        if (strcmp(name, "envelope")) return false;
        for (int k = 0; k < 3; k++) { if (!NUM(k == 2 ? -128 : 0, k == 2 ? 127 : 255)) return false; i->b[i->n++] = v; }
        for (;;) {
            if (i->n + 2 > MAXB || !NUM(-128, 127)) return false;
            i->b[i->n++] = v;
            if (!NUM(0, 255)) return false;
            i->b[i->n++] = v;
            if (!v) break;
        }
    } else if (i->kind == DRUMS) {
        if (strcmp(name, "drums")) return false;
        for (;;) {
            p = word(p, w, sizeof w);
            if (!*w) break;
            if (i->n + 4 > MAXB || !pointer(t, i, (uint8_t)i->n, w)) return false;
            i->n += 2;
            for (int k = 0; k < 2; k++) { if (!NUM(0, 255)) return false; i->b[i->n++] = v; }
        }
        if (!i->n) return false;
    } else return false;
    p = word(p, w, sizeof w);
    return !*w;                                         /* nothing more on the line */
#undef NUM
#undef PTR
}

/* What a pointer of item i may lead to: events jump to events, an instrument to a voice or a drum kit. */
static bool fits(const Tune *t, const Item *i)
{
    for (int r = 0; r < i->nref; r++) {
        if (i->ref[r] < 0) continue;
        uint8_t to = t->it[i->ref[r]].kind;
        bool ok = i->kind == VOICE || i->kind == DRUMS ? to == ENVELOPE
                : i->b[0] == 0xCD ? to == VOICE || to == DRUMS : to == EVENT;
        if (!ok) return false;
    }
    return true;
}

/* ---- the order they are written in ----------------------------------------------------------------
 * seq lists every item in the order tune_write lays them out: the original's by address, an event put before or after
 * another beside it, copies where what they copy was. A pointer to an event leads to the first of what stands at its
 * place (land): the things put before it, itself, or what follows it if it is taken away. */

static bool renumber(Tune *t)
{
    int *p = realloc(t->pos, (size_t)(t->n ? t->n : 1) * sizeof *p);
    if (!p) return fail(t, "out of memory");
    t->pos = p;
    for (int i = 0; i < t->n; i++) p[i] = -1;
    for (int k = 0; k < t->nseq; k++) p[t->seq[k]] = k;
    return true;
}

static bool seq_put(Tune *t, int at, const int *items, int m)
{
    int *more = realloc(t->seq, (size_t)(t->nseq + m) * sizeof *more);
    if (!more) return fail(t, "out of memory");
    t->seq = more;
    memmove(more + at + m, more + at, (size_t)(t->nseq - at) * sizeof *more);
    memcpy(more + at, items, (size_t)m * sizeof *more);
    t->nseq += m;
    return renumber(t);
}

static bool belongs(const Tune *t, int j, int i) { for (; j >= 0; j = t->it[j].anchor) if (j == i) return true; return false; }

static int next_live(const Tune *t, int p)
{
    for (p++; p < t->nseq && t->it[t->seq[p]].gone; p++) {}
    return p < t->nseq ? p : -1;
}

static int land(const Tune *t, int i)
{
    int p = i >= 0 && i < t->n ? t->pos[i] : -1;
    if (p < 0) return -1;
    while (p > 0 && belongs(t, t->seq[p - 1], i)) p--;
    while (p < t->nseq && t->it[t->seq[p]].gone) p++;
    return p < t->nseq ? p : -1;
}

static int by_order(const void *a, const void *b);

/* ---- reading it as the driver does (engine/sound.c), from the items as they are laid out ---------- */

static bool control(uint8_t op) { return op == 0xCE || op == 0xCF || op == 0xD0 || op == 0xD1 || op == 0xD2 || op == 0xDA; }

typedef struct { int item, call, repeat, writer; uint8_t cin; } Read;   /* the call it is read under, the repeat it is read for, or -1;
                                                                       a loop's: its counter before, and the loop that set it last */
typedef struct { Read *r; int n, cap, back; } Reads;     /* back: in one pass, the read the track then begins again from; -1: it ends */

static bool keep_read(Reads *o, Read r)
{
    if (o->n == o->cap) {
        int cap = o->cap ? 2 * o->cap : 1024;
        Read *more = realloc(o->r, (size_t)cap * sizeof *more);
        if (!more) return false;
        o->r = more, o->cap = cap;
    }
    o->r[o->n++] = r;
    return true;
}

static int header_track(const Tune *t, unsigned x)          /* the item track x begins at, or -1 */
{
    const Item *h = &t->it[0];
    for (int r = 0; r < h->nref; r++) if ((h->b[h->ref_at[r] - 1] & 7) == x) return h->ref[r];
    return -1;
}

/* Track x's reads. first: up to where a jump comes back to what was read (one pass); otherwise on, up to max reads.
   False if the track does something the driver's data never does (a repeated command, a pointer outside the items). */
typedef struct { int p, ret, call, rep_item; uint8_t c1, c2, rep, repeating; } State;
static uint64_t state_hash(const State *q)
{
    uint64_t h = 1469598103934665603ull;
    const uint8_t *b = (const uint8_t *)q;
    for (size_t i = 0; i < sizeof *q; i++) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

static bool trace(const Tune *t, unsigned x, bool first, int max, Reads *o, int want, int more)
{
    o->n = 0, o->back = -1;
    int plays = 0;                                      /* want: on reaching that many plays, `more` reads more */
    int start = header_track(t, x), writer[2] = { -1, -1 };
    State q;
    memset(&q, 0, sizeof q);                            /* all of it is compared, padding too */
    q.p = start >= 0 ? land(t, start) : -1, q.ret = -1, q.call = -1, q.rep_item = -1;
    bool ok = true;
    /* one pass ends where the driver's state of this track (place, counters, return, repeat) comes again */
    size_t cap = 0;
    State *seen = NULL;
    int *seen_at = NULL;
    while (q.p >= 0 && o->n < max) {
        if (first && (size_t)o->n * 2 >= cap) {          /* the table of states grows, and the states seen go in again */
            size_t more = cap ? 2 * cap : 512;
            State *s2 = malloc(more * sizeof *s2);
            int *a2 = malloc(more * sizeof *a2);
            if (!s2 || !a2) { free(s2), free(a2); ok = false; break; }
            for (size_t i = 0; i < more; i++) a2[i] = -1;
            for (size_t i = 0; i < cap; i++) {
                if (seen_at[i] < 0) continue;
                size_t h = (size_t)(state_hash(&seen[i]) & (more - 1));
                while (a2[h] >= 0) h = (h + 1) & (more - 1);
                s2[h] = seen[i], a2[h] = seen_at[i];
            }
            free(seen), free(seen_at);
            seen = s2, seen_at = a2, cap = more;
        }
        if (first) {
            size_t h = (size_t)(state_hash(&q) & (cap - 1));
            while (seen_at[h] >= 0 && memcmp(&seen[h], &q, sizeof q)) h = (h + 1) & (cap - 1);
            if (seen_at[h] >= 0) { o->back = seen_at[h]; break; }
            seen[h] = q, seen_at[h] = o->n;
        }
        int p = q.p;
        const Item *e = &t->it[t->seq[p]];
        if (e->kind != EVENT) { ok = false; break; }
        uint8_t op = e->b[0];
        Read r = { t->seq[p], q.call, q.repeating ? q.rep_item : -1, -1, 0 };
        if (op == 0xCE || op == 0xCF) r.cin = op == 0xCE ? q.c1 : q.c2, r.writer = writer[op & 1];
        if (!keep_read(o, r)) { ok = false; break; }
        if (want && !control(op) && ++plays == want && o->n + more < max) max = o->n + more;
        int to = e->nref && e->ref[0] >= 0 ? land(t, e->ref[0]) : -1;
        if (q.repeating && (control(op) || ends(op))) { ok = false; break; }
        if (op == 0xCE || op == 0xCF) {
            uint8_t *c = op == 0xCE ? &q.c1 : &q.c2;
            writer[op & 1] = t->seq[p];
            if (!*c) *c = e->b[1];
            if (--*c) { if (to < 0) { ok = false; break; } q.p = to; }
            else q.p = next_live(t, p);
        } else if (op == 0xD0) {
            if (to < 0) { ok = false; break; }
            q.p = to;
        } else if (op == 0xD1) {
            if (to < 0) { ok = false; break; }
            q.ret = next_live(t, p), q.call = t->seq[p], q.p = to;
        } else if (op == 0xD2) {
            if (q.call < 0) { ok = false; break; }
            q.p = q.ret, q.call = -1;
        } else if (op == 0xDA) {
            q.rep = e->b[1], q.repeating = 1, q.rep_item = t->seq[p], q.p = next_live(t, p);
        } else if (ends(op)) break;
        else if (q.repeating && --q.rep) {}             /* the same event again */
        else q.repeating = 0, q.rep_item = -1, q.p = next_live(t, p);
    }
    free(seen), free(seen_at);
    return ok;
}

#define PASS_MAX 200000
/* How many times each item is read in one pass of every track (reads[n], zeroed by the caller). */
static bool count_reads(const Tune *t, int *reads)
{
    Reads o = { 0 };
    bool ok = true;
    for (unsigned x = 0; x < 8 && ok; x++) {
        if (header_track(t, x) < 0) continue;
        ok = trace(t, x, true, PASS_MAX, &o, 0, 0);
        for (int k = 0; ok && k < o.n; k++) reads[o.r[k].item]++;
    }
    free(o.r);
    return ok;
}

int tune_plays(const Tune *t, unsigned x)
{
    Reads o = { 0 };
    int n = -1;
    if (header_track(t, x) >= 0 && trace(t, x, true, PASS_MAX, &o, 0, 0)) { n = 0; for (int k = 0; k < o.n; k++) n += !control(t->it[o.r[k].item].b[0]); }
    free(o.r);
    return n;
}

int tune_shared(const Tune *t)
{
    int *reads = calloc((size_t)t->n, sizeof *reads), shared = 0;
    if (!reads || !count_reads(t, reads)) { free(reads); return -1; }
    for (int i = 0; i < t->n; i++) if (reads[i] > 1 && t->it[i].kind == EVENT && !control(t->it[i].b[0])) shared += reads[i];
    free(reads);
    return shared;
}

static bool clean_loop(const Tune *t, int k);

/* What a loop, a call, a jump or a track's start plays, from p: its items in order (in[item] = place + 1). A loop's ends at
   the loop k, a call's at its return; a jump's and a start's at the first thing that ends the read (it too). */
static int body_of(const Tune *t, int p, int k, uint8_t op, int *body, int *in)
{
    int m = 0;
    for (;; p = next_live(t, p)) {
        int j = p >= 0 ? t->seq[p] : -1;
        if (j < 0 || t->it[j].kind != EVENT || m >= 4096) return -1;
        uint8_t o = t->it[j].b[0];
        if ((op == 0xCE || op == 0xCF) && j == k) break;
        if (op == 0xD1 && o == 0xD2) break;
        if (op == 0xD1 && o == 0xD1) return -1;         /* one level of calls */
        bool last = op == 0xD0 || op == 0;              /* a jump's or a start's: up to an end, a jump or a return */
        if (!last && (o == 0xD0 || o == 0xD2 || ends(o))) return -1;
        in[j] = ++m, body[m - 1] = j;
        if (last && ends(o)) break;
    }
    if (m && t->it[body[m - 1]].b[0] == 0xDA) return -1;
    for (int b = 0; b < m; b++) {                       /* a loop inside goes back inside */
        const Item *e = &t->it[body[b]];
        if ((e->b[0] == 0xCE || e->b[0] == 0xCF) && (e->ref[0] < 0 || land(t, e->ref[0]) < 0 || !in[t->seq[land(t, e->ref[0])]])) return -1;
    }
    return m;
}

/* times copies of body, put at seq place `at`; pointers into the body lead into the same copy. First copy's index, or -1. */
static int copy_body(Tune *t, const int *body, int m, const int *in, int times, int at, int anchor, char side)
{
    int first = t->n, *made = malloc((size_t)(times * m + 1) * sizeof *made);
    if (!made) return fail(t, "out of memory"), -1;
    for (int c = 0; c < times; c++)
        for (int b = 0; b < m; b++) {
            int j = add(t, EVENT);
            if (j < 0) { free(made); return -1; }
            Item *e = &t->it[j];
            const Item *from = &t->it[body[b]];
            memcpy(e->b, from->b, from->n), e->n = from->n, e->tracks = from->tracks, e->nref = from->nref;
            memcpy(e->ref_at, from->ref_at, sizeof e->ref_at), memcpy(e->ref, from->ref, sizeof e->ref);
            snprintf(e->name, sizeof e->name, "u%d", ++t->copies);
            e->anchor = anchor, e->side = side;
            for (int r = 0; r < e->nref; r++) {
                int to = e->ref[r], p = to >= 0 && to < first && t->it[to].kind == EVENT ? land(t, to) : -1;
                if (p >= 0 && in[t->seq[p]]) e->ref[r] = first + c * m + in[t->seq[p]] - 1;
            }
            made[c * m + b] = j;
        }
    bool ok = seq_put(t, at, made, times * m);
    free(made);
    return ok ? first : -1;
}

/* unroll: a loop, a call, a repeat or a jump becomes what it plays, written out: copies u1, u2 ... where it was. */
static bool unroll(Tune *t, int k, int lineno, bool quiet)
{
    const Item *s = &t->it[k];
    uint8_t op = s->b[0];
    if (s->kind != EVENT || s->gone || (op != 0xCE && op != 0xCF && op != 0xD1 && op != 0xDA && op != 0xD0))
        return fail(t, "line %d: only a loop, a call, a repeat or a jump is unrolled", lineno);
    int *body = malloc(4096 * sizeof *body), *in = calloc((size_t)t->n, sizeof *in), m = -1, times = 1, at = t->pos[k], anchor = k;
    char side = 'b';
    if (body && in && op == 0xDA) {
        int p = next_live(t, at), j = p >= 0 ? t->seq[p] : -1;
        if (j >= 0 && t->it[j].kind == EVENT && !control(t->it[j].b[0]) && !ends(t->it[j].b[0]) && s->b[1] >= 1)
            m = 1, body[0] = j, in[j] = 1, times = s->b[1] - 1, at = p + 1, anchor = j, side = 'a';
    } else if (body && in && s->nref && s->ref[0] >= 0 && (op == 0xD1 || op == 0xD0 || s->b[1] >= 1) && ((op != 0xCE && op != 0xCF) || clean_loop(t, k))) {
        if (op == 0xCE || op == 0xCF) times = s->b[1] - 1;
        m = body_of(t, land(t, s->ref[0]), k, op, body, in);
    }
    bool ok = m >= 0 && copy_body(t, body, m, in, times, at, anchor, side) >= 0;
    free(body), free(in);
    if (!ok) return t->failed || quiet ? false : fail(t, "line %d: %s cannot be unrolled", lineno, t->it[k].name);
    t->it[k].gone = true;
    return true;
}

/* A loop is written out only when its counter is its own: every time it reads a counter that is not 0, it set it itself.
   (Two loops on one counter, as the noise track of tune 04 has, run another number of times each time.) */
static bool clean_loop(const Tune *t, int k)
{
    Reads o = { 0 };
    bool ok = true;
    for (unsigned x = 0; x < 8 && ok; x++) {
        if (header_track(t, x) < 0) continue;
        ok = trace(t, x, true, PASS_MAX, &o, 0, 0);
        for (int i = 0; ok && i < o.n; i++) if (o.r[i].item == k && o.r[i].cin && o.r[i].writer != k) ok = false;
    }
    free(o.r);
    return ok;
}

/* Track x written out: a copy of every thing it reads in one pass, in order, but loops, jumps, calls, returns and
   repeats, then a jump back to where the pass begins again (or its end). The driver reads the same. */
static bool flatten(Tune *t, unsigned x, int lineno)
{
    Reads o = { 0 };
    Item *h = &t->it[0];
    int r = 0;
    while (r < h->nref && (h->b[h->ref_at[r] - 1] & 7) != x) r++;
    if (r == h->nref || !trace(t, x, true, PASS_MAX, &o, 0, 0) || !o.n) { free(o.r); return fail(t, "line %d: track %u cannot be written out", lineno, x); }
    int *made = malloc((size_t)(o.n + 1) * sizeof *made), m = 0, first = -1, back = -1;
    bool ok = made != NULL;
    for (int i = 0; ok && i < o.n; i++) {
        int from = o.r[i].item;
        uint8_t op = t->it[from].b[0];
        if (control(op) && !(o.back < 0 && i == o.n - 1)) continue;
        int j = add(t, EVENT);
        if (j < 0) { ok = false; break; }
        Item *e = &t->it[j];
        const Item *f = &t->it[from];
        memcpy(e->b, f->b, f->n), e->n = f->n, e->tracks = (uint8_t)(1 << x), e->nref = f->nref;
        memcpy(e->ref_at, f->ref_at, sizeof e->ref_at), memcpy(e->ref, f->ref, sizeof e->ref);
        snprintf(e->name, sizeof e->name, "u%d", ++t->copies);
        if (first < 0) first = j;
        if (back < 0 && o.back >= 0 && i >= o.back) back = j;
        made[m++] = j;
    }
    if (ok && o.back >= 0) {                            /* and round again */
        int j = back >= 0 ? add(t, EVENT) : -1;
        ok = j >= 0;
        if (ok) {
            Item *e = &t->it[j];
            e->b[0] = 0xD0, e->n = 3, e->tracks = (uint8_t)(1 << x);
            snprintf(e->name, sizeof e->name, "u%d", ++t->copies);
            ref(e, 1, back);
            made[m++] = j;
        }
    }
    ok = ok && first >= 0 && seq_put(t, t->nseq, made, m);
    if (ok) t->it[0].ref[r] = first;
    free(made), free(o.r);
    return ok || t->failed ? ok : fail(t, "line %d: track %u cannot be written out", lineno, x);
}

/* What makes read k of r (item I) be read again: its call, its repeat, or a loop of its own counter around it; -1 none. */
static int cause(const Tune *t, const Reads *r, int k, int I)
{
    if (r->r[k].call >= 0) return r->r[k].call;
    if (r->r[k].repeat >= 0) return r->r[k].repeat;
    for (int j = k + 1; j + 1 < r->n; j++) {           /* a loop around it: the first after it that goes back over it */
        const Item *L = &t->it[r->r[j].item];
        if ((L->b[0] != 0xCE && L->b[0] != 0xCF) || L->ref[0] < 0) continue;
        int back = land(t, L->ref[0]);
        if (t->pos[r->r[j + 1].item] == back && back <= t->pos[I] && t->pos[I] < t->pos[r->r[j].item])
            return clean_loop(t, r->r[j].item) ? r->r[j].item : -1;
    }
    return -1;
}

/* own X R NAME: the R-th play on track X (counting all but loops, jumps, calls, returns and repeats; past the first pass
   it is the same play of the part that comes again) is made an item read once in a pass, by unrolling what plays it more
   than once, and is given the name NAME. */
static bool own(Tune *t, unsigned x, int R, const char *name, int lineno)
{
    if (header_track(t, x) < 0 || R < 1) return fail(t, "line %d: no track %u or no play %d", lineno, x, R);
    if (name[0] != 'p' || !name[1] || strlen(name) >= sizeof t->it[0].name || item_named(t, name) >= 0) return fail(t, "line %d: %s is taken", lineno, name);
    Reads o = { 0 }, all = { 0 };
    bool ok = false, flat = false;
    for (int round = 0; round < 64 && !t->failed; round++) {
        if (!trace(t, x, true, PASS_MAX, &o, 0, 0) || !trace(t, x, false, PASS_MAX, &all, R, 0)) break;
        int s = -1;
        for (int k = 0, n = 0; k < all.n && s < 0; k++) if (!control(t->it[all.r[k].item].b[0]) && ++n == R) s = k;
        if (s < 0) { fail(t, "line %d: track %u has no play %d", lineno, x, R); break; }
        if (s >= o.n) {                                 /* a later pass: the same read of the part that comes again */
            if (o.back < 0 || o.back >= o.n) { fail(t, "line %d: play %d of track %u is past its end", lineno, R, x); break; }
            s = o.back + (s - o.n) % (o.n - o.back);
        }
        int I = o.r[s].item, *reads = calloc((size_t)t->n, sizeof *reads);
        if (!reads || !count_reads(t, reads)) { free(reads); break; }
        int times = reads[I];
        free(reads);
        if (times <= 1) { snprintf(t->it[I].name, sizeof t->it[I].name, "%s", name); ok = true; break; }
        int S = flat ? -1 : cause(t, &o, s, I);
        if (S >= 0 && !unroll(t, S, lineno, true)) { if (t->failed) break; S = -1; }
        if (S < 0) {                                    /* no loop, call or repeat of its own: the track written out */
            if (flat || !flatten(t, x, lineno)) { if (!t->failed) fail(t, "line %d: play %d of track %u cannot be made its own", lineno, R, x); break; }
            flat = true;
        }
    }
    if (!ok && !t->failed) fail(t, "line %d: play %d of track %u could not be made its own", lineno, R, x);
    free(o.r), free(all.r);
    return ok;
}

/* ---- opening ---------------------------------------------------------------------------------- */

Tune *tune_open(unsigned id, TuneRd rdf, void *user, char *err, size_t n)
{
    Tune *t = calloc(1, sizeof *t);
    if (!t) { if (n) snprintf(err, n, "out of memory"); return NULL; }
    t->rd = rdf, t->user = user, t->err = err, t->errn = n;
    if (n) err[0] = 0;
    uint16_t h = id >= 1 && id <= ENG_GAME_TUNES ? rd16(t, (uint16_t)(0x8A00 + 2 * (id - 1))) : 0;
    int i = inside(h, 5) ? add(t, HEADER) : (fail(t, "no tune %02X in this cartridge", id), -1);
    if (i >= 0) {
        Item *e = &t->it[i];
        snprintf(e->name, sizeof e->name, "head");
        e->addr = h;
        unsigned k = 0;
        e->b[k++] = rd(t, h);
        if (rd(t, (uint16_t)(h + 1)) & 0x80) { e->b[k++] = rd(t, (uint16_t)(h + 1)); e->b[k++] = rd(t, (uint16_t)(h + 2)); }
        while (k + 3 < 40) {
            uint8_t x = rd(t, (uint16_t)(h + k));
            e->b[k++] = x;
            if (x & 0x80) break;
            e->b[k] = rd(t, (uint16_t)(h + k)), e->b[k + 1] = rd(t, (uint16_t)(h + k + 1));
            ref(e, (uint8_t)k, -1);
            k += 2;
        }
        e->n = (uint16_t)k;
        t->music = e->b[0] == 0xFF;
        if (!(e->b[k - 1] & 0x80)) fail(t, "%04X: a header without an end", h);
        claim(t, i, h, k);
        for (int r = 0; r < e->nref && !t->failed; r++) {
            uint8_t x = t->it[i].b[t->it[i].ref_at[r] - 1];
            if (t->music != (x < 4)) fail(t, "%04X: track %u in a %s", h, x, t->music ? "song" : "sound");
            walk(t, (uint16_t)(t->it[i].b[t->it[i].ref_at[r]] | t->it[i].b[t->it[i].ref_at[r] + 1] << 8), x & 7);
        }
        spread(t);
        for (int r = 0; r < t->it[0].nref; r++) {
            Item *hd = &t->it[0];
            hd->ref[r] = at_addr(t, (uint16_t)(hd->b[hd->ref_at[r]] | hd->b[hd->ref_at[r] + 1] << 8));
        }
        if (!t->failed) resolve(t);
        for (int k2 = 0; k2 < t->n; k2++) {             /* pointers now name items: their bytes are filled when written */
            Item *e2 = &t->it[k2];
            e2->order = e2->kind == HEADER ? 0 : (uint64_t)e2->addr << 32 | 0x80000000u;
        }
        Item **list = t->failed ? NULL : malloc((size_t)t->n * sizeof *list);
        if (list) {
            for (int k2 = 0; k2 < t->n; k2++) list[k2] = &t->it[k2];
            qsort(list, (size_t)t->n, sizeof *list, by_order);
            int *order = malloc((size_t)t->n * sizeof *order);
            for (int k2 = 0; order && k2 < t->n; k2++) order[k2] = (int)(list[k2] - t->it);
            if (!order || !seq_put(t, 0, order, t->n)) fail(t, "out of memory");
            free(order);
            free(list);
        } else if (!t->failed) fail(t, "out of memory");
    }
    if (t->failed) { tune_close(t); return NULL; }
    return t;
}

bool tune_music(const Tune *t) { return t->music; }

void tune_close(Tune *t)
{
    if (!t) return;
    for (int i = 0; i < t->norig; i++) free(t->orig[i]);
    free(t->orig);
    free(t->it);
    free(t->seq);
    free(t->pos);
    free(t);
}

/* ---- changing ---------------------------------------------------------------------------------- */

static void keep_original(Tune *t, Item *i)
{
    if (i->orig >= 0 || !i->addr) return;
    Buf b = { 0 };
    text_of(t, i, &b);
    char **more = realloc(t->orig, (size_t)(t->norig + 1) * sizeof *more);
    if (!more) { free(b.s); return; }
    t->orig = more;
    t->orig[t->norig] = b.s;
    i->orig = t->norig++;
}

static bool change(Tune *t, const char *line, int lineno)
{
    char verb[16], name[16];
    const char *p = word(line, verb, sizeof verb);
    if (!verb[0] || verb[0] == '#') return true;
    p = word(p, name, sizeof name);
    int k = item_named(t, name);
    if (!strcmp(verb, "new")) {
        if (k >= 0 || name[0] != 'n') return fail(t, "line %d: %s is taken", lineno, name);
        char kind[16];
        word(p, kind, sizeof kind);
        uint8_t kd = !strcmp(kind, "voice") ? VOICE : !strcmp(kind, "envelope") ? ENVELOPE : !strcmp(kind, "drums") ? DRUMS : EVENT;
        if (kd == EVENT) return fail(t, "line %d: only voices, envelopes and drum kits are new by themselves", lineno);
        int i = add(t, kd);
        if (i < 0) return false;
        snprintf(t->it[i].name, sizeof t->it[i].name, "%s", name);
        t->it[i].tracks = kd == VOICE ? 1 : 0;
        if (!seq_put(t, t->nseq, &i, 1)) return false;
        return (parse(t, &t->it[i], p) && fits(t, &t->it[i])) || fail(t, "line %d: cannot read '%s'", lineno, p);
    }
    if (!strcmp(verb, "own")) {
        char r[16], alias[16];
        p = word(word(p, r, sizeof r), alias, sizeof alias);
        uint8_t x;
        int R = atoi(r);
        if (!number(name, 0, 7, &x) || R < 1 || !alias[0]) return fail(t, "line %d: own TRACK PLAY NAME", lineno);
        return own(t, x, R, alias, lineno);
    }
    if (k < 0 || t->it[k].gone) return fail(t, "line %d: no %s", lineno, name);
    Item *i = &t->it[k];
    if (i->kind == HEADER) return fail(t, "line %d: the header is not changed", lineno);
    bool ended = i->kind == EVENT && ends(i->b[0]);
    if (!strcmp(verb, "set")) {
        keep_original(t, &t->it[k]);
        i = &t->it[k];
        Item copy = *i;
        if (!parse(t, i, p) || !fits(t, i)) { *i = copy; return fail(t, "line %d: cannot read '%s'", lineno, p); }
        if (i->kind == EVENT && ended != ends(i->b[0])) { *i = copy; return fail(t, "line %d: an end stays an end", lineno); }
        return true;
    }
    if (!strcmp(verb, "del")) {
        if (i->kind != EVENT || ended) return fail(t, "line %d: only events that something follows are taken away", lineno);
        i->gone = true;
        return true;
    }
    if (!strcmp(verb, "unroll")) return unroll(t, k, lineno, false);
    if (!strcmp(verb, "before") || !strcmp(verb, "after")) {
        if (i->kind != EVENT) return fail(t, "line %d: events go before or after events", lineno);
        if (!strcmp(verb, "after") && ended) return fail(t, "line %d: nothing plays after %s", lineno, name);
        int j = add(t, EVENT);
        if (j < 0) return false;
        i = &t->it[k];
        Item *e = &t->it[j];
        snprintf(e->name, sizeof e->name, "i%d", ++t->inserted);
        e->tracks = i->tracks;
        e->anchor = k, e->side = verb[0];
        if (!parse(t, e, p) || !fits(t, e)) return fail(t, "line %d: cannot read '%s'", lineno, p);
        if (ends(e->b[0])) return fail(t, "line %d: an end is not put in", lineno);
        int at = t->pos[k];                             /* before: just before it; after: after it and what was put after it */
        if (verb[0] == 'a') for (at++; at < t->nseq && belongs(t, t->seq[at], k); at++) {}
        return seq_put(t, at, &j, 1);
    }
    return fail(t, "line %d: '%s' is not a change", lineno, verb);
}

bool tune_change(Tune *t, const char *changes, char *err, size_t n)
{
    t->err = err, t->errn = n;
    if (n) err[0] = 0;
    int lineno = 0;
    for (const char *p = changes; p && *p && !t->failed;) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[1024];
        if (len >= sizeof line) return fail(t, "line %d is too long", lineno + 1);
        memcpy(line, p, len);
        line[len] = 0;
        change(t, line, ++lineno);
        p = e ? e + 1 : NULL;
    }
    return !t->failed;
}

/* ---- writing ------------------------------------------------------------------------------------ */

static int by_order(const void *a, const void *b)
{
    uint64_t x = (*(Item *const *)a)->order, y = (*(Item *const *)b)->order;
    return x < y ? -1 : x > y;
}

bool tune_write(Tune *t, uint8_t *dst, unsigned max, unsigned *size, char *err, size_t n)
{
    t->err = err, t->errn = n, t->failed = false;
    if (n) err[0] = 0;
    unsigned at = 0;
    for (int k = 0; k < t->nseq; k++) { Item *e = &t->it[t->seq[k]]; if (!e->gone) { e->at = (uint16_t)(ENG_TUNE_BASE + at); at += e->n; } }
    if (at > max) return fail(t, "%u bytes: longer than %u", at, max);
    for (int k = 0; k < t->nseq; k++) {
        Item *e = &t->it[t->seq[k]];
        if (e->gone) continue;
        memcpy(dst + (e->at - ENG_TUNE_BASE), e->b, e->n);
        for (int r = 0; r < e->nref; r++) {
            if (e->ref[r] < 0) continue;
            const Item *to = &t->it[e->ref[r]];
            uint16_t a = to->at;
            if (to->kind == EVENT) {                    /* the first of what stands at its place */
                int p = land(t, e->ref[r]);
                if (p < 0) return fail(t, "%s leads past the end", e->name);
                a = t->it[t->seq[p]].at;
            }
            dst[e->at - ENG_TUNE_BASE + e->ref_at[r]] = (uint8_t)a;
            dst[e->at - ENG_TUNE_BASE + e->ref_at[r] + 1] = (uint8_t)(a >> 8);
        }
    }
    *size = at;
    return true;
}

const char *tune_name_at(const Tune *t, uint16_t addr)
{
    for (int i = 0; i < t->n; i++) if (!t->it[i].gone && t->it[i].at == addr && t->it[i].n) return t->it[i].name;
    return NULL;
}

/* ---- JSON ------------------------------------------------------------------------------------ */

static void json_str(Buf *b, const char *s)
{
    out(b, "\"");
    for (; *s; s++) out(b, *s == '"' || *s == '\\' ? "\\%c" : "%c", *s);
    out(b, "\"");
}

char *tune_json(const Tune *t)
{
    int *reads = calloc((size_t)(t->n ? t->n : 1), sizeof *reads);
    if (!reads) return NULL;
    count_reads(t, reads);
    Buf b = { 0 };
    out(&b, "[");
    for (int k = 0, m = 0; k < t->nseq; k++) {
        const Item *i = &t->it[t->seq[k]];
        if (i->gone) continue;
        Buf x = { 0 };
        text_of(t, i, &x);
        out(&b, "%s{\"id\":\"%s\",\"k\":\"%c\",\"x\":%u,\"r\":%d,\"t\":", m++ ? ",\n" : "", i->name, KIND[i->kind], i->tracks, reads[t->seq[k]]);
        json_str(&b, x.s ? x.s : "");
        if (i->orig >= 0 && x.s && strcmp(x.s, t->orig[i->orig])) { out(&b, ",\"o\":"); json_str(&b, t->orig[i->orig]); }
        out(&b, "}");
        free(x.s);
    }
    out(&b, "]");
    free(reads);
    return b.s;
}

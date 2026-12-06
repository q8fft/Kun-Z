/* sound.c - port of the sound driver 0A:8026-0A:88F7 (sound.h).
 * Comments give the address each part comes from. */
#include "sound.h"

#include <string.h>

/* Per-track state: +x with x = track 0-7 unless noted. */
enum {
    PENDING = 0x0728,           /* APU work: 80 key-off 40 r0+r1 20 frequency 10 key-on 08 volume 04 r1 */
    CURRENT = 0x0738,           /* track being processed */
    TEMPO = 0x0739, TEMPO2 = 0x073A, TEMPO_SUM = 0x073B,
    PTR_LO = 0x073C, PTR_HI = 0x0744, WAIT = 0x074C, NOTE = 0x0754, FINE = 0x075C, VOLUME = 0x0764,
    LOOP1 = 0x076C, LOOP2 = 0x0774, RET_LO = 0x077C, RET_HI = 0x0784, REPEAT = 0x078C,
    /* music tracks only */
    LENGTH = 0x0794, GATE = 0x0798, GATE_LEFT = 0x079C, GATE_CAP = 0x07A0, GATE_RATIO = 0x07A4,
    ACCENT = 0x07A8, TRANSPOSE = 0x07AC,
    /* envelopes: pulse 1, pulse 2, noise */
    ENV_LEVEL = 0x07B0, ENV_LO = 0x07B3, ENV_HI = 0x07B6, ENV_STATE = 0x07B9, ENV_LEFT = 0x07BC,
    /* vibrato: pulse 1, pulse 2, triangle */
    VIB = 0x07BF, VIB_SPEED = 0x07C2, VIB_DELAY = 0x07C5, VIB_WAIT = 0x07C8, VIB_DEPTH = 0x07CB,
    SHADOW = 0x07CE,            /* + 4 * track + register */
    DRUMS_LO = 0x07EE, DRUMS_HI = 0x07EF,
    STUB = 0x07F0,              /* STA $40xx; RTS */
    REPEAT_DELAY = 0x0722, REPEAT_ID = 0x0723, SAVED = 0x0721,
};
/* Track status bits ($0730). */
enum { T_ON = 0x01, T_REPEAT = 0x02, T_ACCENT = 0x04, T_TIE = 0x08, T_VIBRATO = 0x10, T_SOUNDING = 0x80 };
/* Pending work bits ($0728). */
enum { W_KEYOFF = 0x80, W_REGS = 0x40, W_FREQ = 0x20, W_KEYON = 0x10, W_VOLUME = 0x08, W_SWEEP = 0x04 };

#define R(a) (s->ram[(uint16_t)(a) & 0x7FF])

static void apu(const EngSound *s, uint16_t addr, uint8_t v) { s->apu(s->user, addr, v); }

static uint8_t mem(const EngSound *s, uint16_t a)       /* (zp),Y reads can reach zero page */
{
    return a < 0x2000 ? R(a) : s->rd(s->user, a);
}
static uint8_t at(const EngSound *s, uint8_t y) { return mem(s, (uint16_t)((R(0) | R(1) << 8) + y)); }
static uint8_t at2(const EngSound *s, uint8_t y) { return mem(s, (uint16_t)((R(2) | R(3) << 8) + y)); }

static void mul(const EngSound *s) { R(2) = (uint8_t)((R(2) * R(3)) >> 8); }        /* 88DD */

static void advance(const EngSound *s, uint8_t *y)      /* 88D0 */
{
    unsigned p = R(0) + *y;
    R(0) = (uint8_t)p;
    if (p > 0xFF) R(1)++;
    *y = 0;
}

/* 8834: write register `reg` (4 * track + n) of track x: the shadow always,
 * the APU unless an effect owns the music track's channel. */
static void set_reg(const EngSound *s, uint8_t x, uint8_t reg, uint8_t v)
{
    R(SHADOW + reg) = v;
    if (x >= 4) R(STUB + 1) = reg & 0x0F;
    else if (R(SND_TRACK + 4 + x)) return;
    else R(STUB + 1) = reg;
    apu(s, (uint16_t)(R(STUB + 1) | R(STUB + 2) << 8), v);
}
static void rewrite(const EngSound *s, uint8_t x, uint8_t reg) { set_reg(s, x, reg, R(SHADOW + reg)); }

static void env_state(const EngSound *s, uint8_t x, uint8_t state)      /* 86B8 */
{
    R(2) = x;
    R(ENV_STATE + (x == 3 ? 2 : x)) = state;
}

/* ---- requests ---------------------------------------------------------------- */

static void stop_all(const EngSound *s)                 /* 8179 */
{
    apu(s, 0x4015, 0x00);
    memset(&R(0x0720), 0, 0xE0);
    R(STUB) = 0x8D;
    R(STUB + 2) = 0x40;
    R(STUB + 3) = 0x60;
}

static bool end_track(const EngSound *s, uint8_t x, uint8_t *y)         /* 8503 */
{
    R(PENDING + x) = W_KEYOFF;
    R(SND_TRACK + x) = 0;
    if (x < 4) {
        if (!(R(SND_TRACK) | R(SND_TRACK + 1) | R(SND_TRACK + 2) | R(SND_TRACK + 3))) R(SND_FLAGS) &= 0xFD;
        return true;
    }
    uint8_t c = x & 3;
    if (!(R(SND_FLAGS) & 0x40) && R(SND_TRACK + c)) {   /* give the channel back to the music */
        for (int i = 0; i < 4; i++) rewrite(s, c, (uint8_t)(4 * c + i));
        *y = (uint8_t)(4 * c + 3);                      /* the original leaves Y here */
        R(PENDING + x) = 0;
    }
    R(SND_MUSIC + x) = 0;
    return true;
}

/* 80B6: the header $00/$01 points at. Returns false when priorities refuse it. */
static bool start_header(const EngSound *s)
{
    uint8_t y = 0, v = at(s, 0);
    if (v & 0x80) {                                     /* 80EB: music */
        if (R(SND_ID) == R(SND_MUSIC)) return true;
        R(SND_MUSIC) = R(SND_ID);
        R(TEMPO_SUM) = R(TEMPO) = R(TEMPO2) = 0xFF;
        R(SND_FLAGS) = (uint8_t)((R(SND_FLAGS) | 0x02) & 0xBF);
    } else {                                            /* 80BC: an effect takes all its channels or none */
        R(2) = v;
        y = 1;
        v = at(s, y);
        if (v & 0x80) {
            R(REPEAT_DELAY) = at(s, ++y);
            R(REPEAT_ID) = R(SND_ID);
            R(SND_FLAGS) |= 0x20;
            v = at(s, ++y);
        }
        while (!(v & 0x80)) {
            if (R(2) < R(SND_MUSIC + v)) return false;
            y = (uint8_t)(y + 2);
            if (!y) return false;                       /* the index wrapped: not a header */
            v = at(s, ++y);
        }
    }
    y = 1;                                              /* 810E */
    if (at(s, y) & 0x80) y += 2;
    for (;;) {
        uint8_t x = at(s, y);
        if (x & 0x80) break;
        if (x >= 4) R(SND_MUSIC + x) = R(2);
        if (x < 4 || R(2) == 0) {
            if (x < 3) { R(VIB_SPEED + x) = 0x1E; R(VIB_DEPTH + x) = 0x96; }
            R(GATE_RATIO + x) = 0xF0;
            R(TRANSPOSE + x) = 0;
        }
        R(PTR_LO + x) = at(s, ++y);
        R(PTR_HI + x) = at(s, ++y);
        R(LOOP1 + x) = R(LOOP2 + x) = R(FINE + x) = 0;
        R(WAIT + x) = 1;
        R(PENDING + x) = W_KEYOFF;
        R(SND_TRACK + x) = T_ON;
        if (s->started) s->started(s->user, x);
        if (!++y) break;
    }
    return true;
}

static void finish(const EngSound *s, bool enable)      /* 8167 / 816C */
{
    if (enable) apu(s, 0x4015, 0x0F);
    R(SND_FLAGS) |= 0x80;
}

static void start_id(const EngSound *s, uint8_t id)     /* 80A8 */
{
    uint8_t i = (uint8_t)((id - 1) * 2);
    R(0) = mem(s, (uint16_t)(0x8A00 + i));
    R(1) = mem(s, (uint16_t)(0x8A01 + i));
    finish(s, start_header(s));
}

void eng_sound_request(const EngSound *s)
{
    R(SND_FLAGS) &= 0x7F;
    uint8_t id = R(SND_ID), saved;
    if (id && id < 0x80) { start_id(s, id); return; }
    switch (id) {
    case 0xFB:                                          /* cancel auto-repeat */
        R(SND_FLAGS) &= 0xDF;
        finish(s, false);
        return;
    case 0xFC:                                          /* stop, remember the saved music */
        saved = R(SAVED);
        stop_all(s);
        R(SAVED) = saved;
        break;
    case 0xFD:                                          /* pause */
        R(SND_FLAGS) |= 0x40;
        /* fall through */
    case 0xFE:
        R(SAVED) = R(SND_MUSIC);
        apu(s, 0x4015, 0x00);
        finish(s, false);
        return;
    case 0xFF:                                          /* resume */
        R(SND_FLAGS) &= 0xBF;
        if (R(SAVED) && R(SAVED) != R(SND_MUSIC)) { start_id(s, R(SAVED)); return; }
        for (uint8_t x = 7; x > 3; x--) {
            uint8_t y = 0;
            R(CURRENT) = x;
            end_track(s, x, &y);
        }
        break;
    default:
        stop_all(s);
    }
    finish(s, true);
}

void eng_sound_start(const EngSound *s, uint16_t header)
{
    R(SND_FLAGS) &= 0x7F;
    R(0) = (uint8_t)header;
    R(1) = (uint8_t)(header >> 8);
    finish(s, start_header(s));
}

/* ---- streams ------------------------------------------------------------------- */

static void work(const EngSound *s, uint8_t x, uint8_t bits) { R(PENDING + x) |= bits; }

/* 827F: gate length = max(1, length * ratio / 256). */
static void set_gate(const EngSound *s, uint8_t x, uint8_t length)
{
    R(2) = length;
    R(3) = R(GATE_RATIO + x);
    mul(s);
    R(GATE + x) = R(2) ? R(2) : 1;
}

static void restart_vibrato(const EngSound *s, uint8_t x)               /* 88AE */
{
    R(VIB_WAIT + x) = R(VIB_DELAY + x);
    R(VIB + x) = 0;
    if (R(VIB_SPEED + x) & 0x80) {
        R(VIB_SPEED + x) = (uint8_t)-R(VIB_SPEED + x);
        work(s, x, W_FREQ);
    }
}

static void jump(const EngSound *s, uint8_t *y)         /* 84CB */
{
    uint8_t lo = at(s, *y), hi = at(s, (uint8_t)(*y + 1));
    R(1) = hi;
    R(0) = lo;
    *y = 0;
}

static void loop(const EngSound *s, uint16_t counter, uint8_t *y)       /* 84A5 / 84B8: count, address */
{
    if (!R(counter)) R(counter) = at(s, *y);
    (*y)++;
    if (--R(counter)) jump(s, y);
    else *y += 2;
}

static void instrument(const EngSound *s, uint8_t x, uint8_t *y)        /* 8406 */
{
    if (x == 3) {                                       /* the noise track's drum kit */
        R(DRUMS_LO) = at(s, (*y)++);
        R(DRUMS_HI) = at(s, (*y)++);
        R(SHADOW + 12) |= 0x30;
        return;
    }
    if ((x & 3) == 2) { *y += 2; return; }              /* the triangle has none */
    R(2) = at(s, (*y)++);
    R(3) = at(s, (*y)++);
    if (x < 4) {
        R(ENV_LO + x) = at2(s, 0);
        R(ENV_HI + x) = at2(s, 1);
    }
    R(SHADOW + 4 * x) = at2(s, 2) | 0x30;
    R(SHADOW + 4 * x + 1) = at2(s, 3);
    work(s, x, W_REGS);
}

/* 8317: command byte $C0-$DD; y is past it. True ends the read. */
static bool command(const EngSound *s, uint8_t x, uint8_t op, uint8_t *y)
{
    unsigned sum;
    uint8_t v;
    R(2) = mem(s, (uint16_t)(0x832C + (op & 0x3F)));    /* the dispatch leaves its handler's address */
    R(3) = mem(s, (uint16_t)(0x834A + (op & 0x3F)));
    switch (op) {
    case 0xC0: case 0xC1:                               /* note = n, note += n */
        v = at(s, (*y)++);
        R(NOTE + x) = (uint8_t)(op == 0xC0 ? v : v + R(NOTE + x));
        work(s, x, W_FREQ);
        return false;
    case 0xC2:                                          /* fine pitch = n */
        R(FINE + x) = at(s, (*y)++);
        work(s, x, W_FREQ);
        return false;
    case 0xC3:                                          /* slide: fine pitch += n, carried into the note */
        v = at(s, (*y)++);
        sum = (unsigned)v + R(FINE + x);
        if (v & 0x80) { if (sum <= 0xFF) R(NOTE + x)--; }
        else if (sum > 0xFF) R(NOTE + x)++;
        R(FINE + x) = (uint8_t)sum;
        work(s, x, W_FREQ);
        return false;
    case 0xC4: case 0xC5:                               /* volume = n, volume += n */
        v = at(s, (*y)++);
        R(VOLUME + x) = (uint8_t)(op == 0xC4 ? v : v + R(VOLUME + x));
        work(s, x, W_VOLUME);
        return false;
    case 0xC6: R(ACCENT + x) = at(s, (*y)++); return false;
    case 0xC7:
        R(GATE_RATIO + x) = at(s, (*y)++);
        set_gate(s, x, R(LENGTH + x));
        return false;
    case 0xC8: R(GATE_CAP + x) = at(s, (*y)++); return false;
    case 0xC9:                                          /* rest */
        R(WAIT + x) = R(LENGTH + x);
        work(s, x, W_KEYOFF);
        return true;
    case 0xCA: work(s, x, W_KEYON); return false;
    case 0xCB: work(s, x, W_KEYOFF); return false;
    case 0xCC: R(TEMPO) = R(TEMPO2) = at(s, (*y)++); return false;
    case 0xCD: instrument(s, x, y); return false;
    case 0xCE: loop(s, (uint16_t)(LOOP1 + x), y); return false;
    case 0xCF: loop(s, (uint16_t)(LOOP2 + x), y); return false;
    case 0xD0: jump(s, y); return false;
    case 0xD1: {                                        /* call */
        uint8_t lo = at(s, *y), hi = at(s, (uint8_t)(*y + 1));
        *y += 2;
        advance(s, y);
        R(RET_LO + x) = R(0);
        R(RET_HI + x) = R(1);
        R(1) = hi;
        R(0) = lo;
        return false;
    }
    case 0xD2:                                          /* return */
        R(0) = R(RET_LO + x);
        R(1) = R(RET_HI + x);
        *y = 0;
        return false;
    case 0xD3: return end_track(s, x, y);
    case 0xD4:                                          /* sweep register */
        R(SHADOW + 4 * x + 1) = at(s, (*y)++);
        work(s, x, W_SWEEP);
        return false;
    case 0xD5:
        apu(s, 0x4015, 0x00);
        R(SND_FLAGS) |= 0x40;
        return false;
    case 0xD6: R(SND_TRACK + x) |= T_TIE; work(s, x, W_KEYOFF); return false;
    case 0xD7: R(SND_TRACK + x) &= (uint8_t)~T_TIE; work(s, x, W_KEYOFF); return false;
    case 0xD8: R(TRANSPOSE + x) = at(s, (*y)++); return false;
    case 0xD9:                                          /* request from a track; not used by any data */
        R(SND_ID) = at(s, *y);
        eng_sound_request(s);
        (*y)++;
        return false;
    case 0xDA:
        R(REPEAT + x) = at(s, (*y)++);
        R(SND_TRACK + x) |= T_REPEAT;
        return false;
    case 0xDB:
        R(VIB_DELAY + x) = at(s, (*y)++);
        R(VIB_SPEED + x) = at(s, (*y)++);
        R(VIB_DEPTH + x) = at(s, (*y)++);
        R(SND_TRACK + x) |= T_VIBRATO;
        return false;
    case 0xDC: R(SND_TRACK + x) |= T_VIBRATO; return false;
    case 0xDD: R(SND_TRACK + x) &= (uint8_t)~T_VIBRATO; return false;
    default: return end_track(s, x, y);                 /* $DE-$FF: no such command in the original */
    }
}

/* 8263: one byte of the stream. True ends the read (the track now waits). */
static bool event(const EngSound *s, uint8_t x, uint8_t *y)
{
    uint8_t v = at(s, *y);
    if (v >= 0xC0) { (*y)++; return command(s, x, v, y); }
    if (v < 0x40) {
        (*y)++;
        if (x >= 4) { R(WAIT + x) = v; return true; }
        R(LENGTH + x) = v;
        set_gate(s, x, v);
        return false;
    }
    if (x >= 4) {                                       /* 829B */
        R(NOTE + x) = v;
        work(s, x, W_FREQ);
        (*y)++;
        return false;
    }
    R(NOTE + x) = (uint8_t)(v + R(TRANSPOSE + x)) & 0x3F;                    /* 82A9: a note */
    R(GATE_LEFT + x) = R(SND_TRACK + x) & T_TIE ? 0xFF : R(GATE + x);
    R(WAIT + x) = R(LENGTH + x);
    if (v & 0x80) {                                     /* flags: 40 capped gate, 80 no key-off, 20 accent */
        uint8_t f = at(s, ++*y);
        R(2) = f;
        if (f & 0x40) R(GATE_LEFT + x) = R(LENGTH + x) < R(GATE_CAP + x) ? R(LENGTH + x) : R(GATE_CAP + x);
        if (f & 0x80) R(GATE_LEFT + x) = 0xFF;
        if (f & 0x20) R(SND_TRACK + x) |= T_ACCENT;
    }
    if (x < 3 && !(R(SND_TRACK + x) & T_SOUNDING)) restart_vibrato(s, x);
    work(s, x, W_FREQ | W_KEYON);
    (*y)++;
    return true;
}

static bool next_event(const EngSound *s, uint8_t x, uint8_t *y)        /* 8245 */
{
    uint16_t at = (uint16_t)((R(0) | R(1) << 8) + *y);
    if (!(R(SND_TRACK + x) & T_REPEAT)) {
        bool end = event(s, x, y);
        if (s->read) s->read(s->user, x, at);
        return end;
    }
    uint8_t y0 = *y;
    bool end = event(s, x, y);
    if (s->read) s->read(s->user, x, at);
    if (--R(REPEAT + x)) *y = y0;
    else R(SND_TRACK + x) &= (uint8_t)~T_REPEAT;
    return end;
}

static void read_track(const EngSound *s, uint8_t x)    /* 8226 */
{
    uint8_t y = 0;
    R(0) = R(PTR_LO + x);
    R(1) = R(PTR_HI + x);
    for (int n = 0; !next_event(s, x, &y); n++)
        if (n > 4096) { end_track(s, x, &y); break; }   /* a stream that never waits: the original would hang */
    advance(s, &y);
    R(PTR_LO + x) = R(0);
    R(PTR_HI + x) = R(1);
}

static void effect_tick(const EngSound *s, uint8_t x)   /* 8205 */
{
    if (--R(WAIT + x) == 0) read_track(s, x);
}

static void music_tick(const EngSound *s, uint8_t x)    /* 820B */
{
    if (--R(GATE_LEFT + x) == 0) work(s, x, W_KEYOFF);
    if (--R(WAIT + x)) return;
    R(SND_TRACK + x) &= (uint8_t)~T_ACCENT;
    read_track(s, x);
}

/* ---- the APU side ------------------------------------------------------------------ */

static void key_off(const EngSound *s, uint8_t x)       /* 86D0 */
{
    uint8_t r = (uint8_t)(4 * x);
    R(SND_TRACK + x) &= 0x7F;
    if ((x & 3) == 2) set_reg(s, x, r, 0x80);
    else if (x < 4) env_state(s, x, 2);
    else set_reg(s, x, r, R(SHADOW + r) & 0xF0);
}

static void effect_volume(const EngSound *s, uint8_t x) /* 876B */
{
    uint8_t r = (uint8_t)(4 * x), v = (uint8_t)(((R(VOLUME + x) >> 3) & 0x0F) | 0x30);
    R(SHADOW + r) &= 0xF0;
    set_reg(s, x, r, v | R(SHADOW + r));
}

static void key_on(const EngSound *s, uint8_t x)        /* 8712 */
{
    uint8_t r = (uint8_t)(4 * x);
    if (R(SND_TRACK + x) & T_SOUNDING) return;
    R(SND_TRACK + x) |= T_SOUNDING;
    rewrite(s, x, r + 2);
    rewrite(s, x, r + 3);
    if ((x & 3) == 2) set_reg(s, x, r, 0x81);
    else if (x >= 4) effect_volume(s, x);
    else env_state(s, x, 1);
}

static void frequency(const EngSound *s, uint8_t x)     /* 8789 */
{
    uint8_t r = (uint8_t)(4 * x), n;
    if ((x & 3) == 3) {
        if (x != 3) { set_reg(s, x, r + 2, R(NOTE + x)); return; }
        R(2) = R(DRUMS_LO);                             /* a drum: envelope and noise period */
        R(3) = R(DRUMS_HI);
        n = (uint8_t)(R(NOTE + x) << 2);
        R(ENV_LO + 2) = at2(s, n);
        R(ENV_HI + 2) = at2(s, (uint8_t)(n + 1));
        set_reg(s, x, r + 2, at2(s, (uint8_t)(n + 2)));
        return;
    }
    if (x >= 4) {
        R(2) = R(FINE + x);
        n = R(NOTE + x);
    } else {                                            /* vibrato is a signed fraction of a semitone */
        uint8_t v = R(VIB + x);
        unsigned sum = (unsigned)v + R(FINE + x);
        R(2) = (uint8_t)sum;
        n = (uint8_t)(R(NOTE + x) + (sum > 0xFF) - (v & 0x80 ? 1 : 0));
    }
    n &= 0x3F;
    R(0) = mem(s, (uint16_t)(0x88F8 + n));              /* period table */
    R(1) = mem(s, (uint16_t)(0x8939 + n));
    if (R(2)) {
        R(3) = (uint8_t)(R(0) - mem(s, (uint16_t)(0x88F9 + n)));
        mul(s);
        if (R(0) < R(2)) R(1)--;
        R(0) -= R(2);
    }
    set_reg(s, x, r + 2, R(0));
    /* The high byte restarts the pulse: only when it changes or the sweep is on. */
    if ((R(SHADOW + r + 1) & 0x80) || R(1) != R(SHADOW + r + 3)) set_reg(s, x, r + 3, R(1));
}

static void apu_work(const EngSound *s, uint8_t x)      /* 85A6 */
{
    uint8_t r = (uint8_t)(4 * x), w = R(PENDING + x);
    if (w & W_KEYOFF) key_off(s, x);
    if (w & W_REGS) { rewrite(s, x, r); rewrite(s, x, r + 1); }
    if (w & W_FREQ) frequency(s, x);
    if ((w & W_VOLUME) && (x & 3) != 2 && x >= 4 && (R(SND_TRACK + x) & T_SOUNDING)) effect_volume(s, x);
    if (w & W_SWEEP) rewrite(s, x, r + 1);
    if (w & W_KEYON) key_on(s, x);
    R(PENDING + x) = 0;
}

static void env_pair(const EngSound *s, uint8_t i, uint8_t y)           /* 8664: {step, frames} at y */
{
    R(ENV_STATE + i) = y;
    R(ENV_LEFT + i) = at(s, (uint8_t)(y + 1));
    if (R(ENV_LEFT + i)) return;
    if (at(s, y)) R(ENV_STATE + i) |= 0x80;             /* keep stepping to the end */
    else R(ENV_STATE + i) = 0;                          /* hold */
}

static void envelope(const EngSound *s, uint8_t x)      /* 85E8 */
{
    if (x == 2) return;
    uint8_t i = x == 3 ? 2 : x, st = R(ENV_STATE + i);
    if (!st) return;
    R(0) = R(ENV_LO + i);
    R(1) = R(ENV_HI + i);
    if (st & 0x80) {                                    /* 863E: stepping until the level clamps */
        uint8_t y = st & 0x7F, v = at(s, y);
        unsigned sum = (unsigned)v + R(ENV_LEVEL + i) + (x == 3);       /* the noise track adds a stray carry */
        if ((v & 0x80) ? sum > 0xFF : sum <= 0xFF) {
            R(ENV_LEVEL + i) = (uint8_t)sum;
            if (!(v & 0x80)) env_pair(s, i, y);
        } else {
            R(ENV_LEVEL + i) = v & 0x80 ? 0x00 : 0xFF;
            R(ENV_STATE + i) = 0;
        }
    } else if (st == 2) {                               /* key-off: cap the level, then release */
        uint8_t v = at(s, 1);
        if (v < R(ENV_LEVEL + i)) R(ENV_LEVEL + i) = v;
        R(ENV_STATE + i) = 0x82;
    } else if (st == 1) {                               /* key-on: start level, first pair */
        R(ENV_LEVEL + i) = at(s, 0);
        env_pair(s, i, 3);
    } else {
        R(ENV_LEVEL + i) += at(s, st);
        if (--R(ENV_LEFT + i) == 0) env_pair(s, i, (uint8_t)(st + 2));
    }
    /* 8682: volume = level x (track volume + accent + 1), top four bits */
    R(0) = i;
    R(3) = (uint8_t)((R(SND_TRACK + x) & T_ACCENT ? R(ACCENT + x) : 0) + R(VOLUME + x) + 1);
    R(2) = R(ENV_LEVEL + i);
    mul(s);
    R(2) >>= 3;
    set_reg(s, x, (uint8_t)(4 * x), (R(SHADOW + 4 * x) & 0xF0) | R(2));
}

static void vibrato(const EngSound *s, uint8_t x)       /* 8852: a triangle wave of depth/2 */
{
    if (x == 3 || !(R(SND_TRACK + x) & T_VIBRATO)) return;
    if (!(--R(VIB_WAIT + x) & 0x80)) return;
    R(VIB_WAIT + x) = 0;
    R(3) = R(VIB_DEPTH + x) >> 1;
    R(2) = (uint8_t)(R(3) + R(VIB + x));
    uint8_t speed = R(VIB_SPEED + x), v = (uint8_t)(speed + R(2));
    bool turn = speed & 0x80 ? speed + R(2) <= 0xFF : v >= R(VIB_DEPTH + x);
    if (turn) {
        R(VIB_SPEED + x) = (uint8_t)-speed;
        v = speed & 0x80 ? 0 : R(VIB_DEPTH + x);
    }
    R(VIB + x) = (uint8_t)(v - R(3));
    work(s, x, W_FREQ);
}

void eng_sound_update(const EngSound *s)
{
    if (!(R(SND_FLAGS) & 0x80)) return;                 /* a request is in progress */
    if ((R(SND_FLAGS) & 0x60) == 0x20 && --R(REPEAT_DELAY) == 0) {
        R(SND_ID) = R(REPEAT_ID);
        eng_sound_request(s);
    }
    for (uint8_t x = 7; x > 3; x--) {
        R(CURRENT) = x;
        if (R(SND_TRACK + x)) effect_tick(s, x);
        if (R(PENDING + x)) apu_work(s, x);
    }
    if (R(SND_FLAGS) & 0x40) return;                    /* music paused */
    for (int x = 3; x >= 0; x--) {
        R(CURRENT) = (uint8_t)x;
        vibrato(s, (uint8_t)x);
        apu_work(s, (uint8_t)x);
        envelope(s, (uint8_t)x);
    }
    unsigned sum = (unsigned)R(TEMPO) + R(TEMPO_SUM);
    R(TEMPO_SUM) = (uint8_t)sum;
    if (sum <= 0xFF) return;
    for (int x = 3; x >= 0; x--)
        if (R(SND_TRACK + x)) {
            R(CURRENT) = (uint8_t)x;
            music_tick(s, (uint8_t)x);
        }
}

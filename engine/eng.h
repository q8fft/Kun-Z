/* eng.h - the native engine's view of the machine.
 *
 * engine/ holds C ports of the game's routines and the content database that
 * drives them. Engine code
 * never calls the nesrecomp runtime: it reads and writes game RAM through an
 * EngBus and reads game data from EngContent (content.h), so the same code
 * runs on the live machine, on a copy of RAM (shadow verification) or in a
 * unit test.
 *
 * A port of a 6502 routine reproduces its effect exactly: every RAM byte it
 * leaves (except the dead stack below S) and A, X, Y and the flags N V Z C.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct EngBus {
    uint8_t (*rd)(void *user, uint16_t addr);           /* CPU RAM $0000-$07FF */
    void    (*wr)(void *user, uint16_t addr, uint8_t v);
    void    *user;
} EngBus;

static inline uint8_t eng_rd(const EngBus *b, uint16_t a) { return b->rd(b->user, a); }
static inline void    eng_wr(const EngBus *b, uint16_t a, uint8_t v) { b->wr(b->user, a, v); }

/* Registers; p is the 6502 status byte (N V - B D I Z C). */
typedef struct { uint8_t a, x, y, s, p; } EngRegs;
enum { ENG_C = 0x01, ENG_Z = 0x02, ENG_I = 0x04, ENG_D = 0x08, ENG_V = 0x40, ENG_N = 0x80 };

static inline void eng_set(EngRegs *r, uint8_t flag, bool on)
{
    r->p = (uint8_t)(on ? (r->p | flag) : (r->p & ~flag));
}
static inline void eng_nz(EngRegs *r, uint8_t v)
{
    eng_set(r, ENG_Z, v == 0);
    eng_set(r, ENG_N, (v & 0x80) != 0);
}
/* ADC (binary; the game never sets D) on A with the carry in r->p. */
static inline uint8_t eng_adc(EngRegs *r, uint8_t a, uint8_t m)
{
    unsigned sum = (unsigned)a + m + (r->p & ENG_C);
    uint8_t res = (uint8_t)sum;
    eng_set(r, ENG_C, sum > 0xFF);
    eng_set(r, ENG_V, (~(a ^ m) & (a ^ res) & 0x80) != 0);
    eng_nz(r, res);
    return res;
}
static inline uint8_t eng_sbc(EngRegs *r, uint8_t a, uint8_t m) { return eng_adc(r, a, (uint8_t)~m); }
static inline void eng_cmp(EngRegs *r, uint8_t a, uint8_t m)
{
    eng_set(r, ENG_C, a >= m);
    eng_nz(r, (uint8_t)(a - m));
}

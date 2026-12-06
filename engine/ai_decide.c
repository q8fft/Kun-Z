/* ai_decide.c - port of the AI decision roll 05:AB00 / 05:AE7F / 05:AEE0 and
 * the RNG 0F:FEA9.
 *
 * Every RAM byte the original writes is written here with the same value
 * ($04 $17 $18 $19-$1E $29 $2A $017E), and the registers and flags at the
 * final RTS are the original's. The stack bytes the original pushes below S
 * are dead after it returns and are not reproduced.
 */
#include "ai_decide.h"
#include "ai_profile.h"

uint8_t eng_rng(const EngBus *b, EngRegs *r)
{
    uint8_t r17 = eng_rd(b, 0x17), r18 = eng_rd(b, 0x18);
    eng_wr(b, 0x04, r17 & 0x02);                               /* AND #2; STA $04 */
    unsigned c = ((r17 ^ r18) & 0x02) ? 1u : 0u;               /* EOR; SEC if different */
    uint8_t n17 = (uint8_t)((r17 >> 1) | (c << 7));            /* ROR $17 */
    c = r17 & 1u;
    uint8_t n18 = (uint8_t)((r18 >> 1) | (c << 7));            /* ROR $18 */
    eng_wr(b, 0x17, n17);
    eng_wr(b, 0x18, n18);
    eng_set(r, ENG_C, r18 & 1u);
    r->a = n17;
    eng_nz(r, n17);                                            /* LDA $17 */
    return n17;
}

/* 05:AEE0: A + ($29),Y in BCD; $99 and C=1 on overflow. Leaves $1D/$1E. */
static bool bcd_add(const EngBus *b, EngRegs *r, uint8_t m)
{
    uint8_t lo = (uint8_t)((r->a & 0x0F) + (m & 0x0F));       /* ADC $1D, C clear */
    uint8_t hi = r->a & 0xF0;
    if (lo >= 10) { lo = (uint8_t)(lo - 10); hi = (uint8_t)(hi + 0x10); }
    eng_wr(b, 0x1D, lo);
    eng_wr(b, 0x1E, hi);
    eng_set(r, ENG_C, false);                                   /* CLC */
    uint8_t h = eng_adc(r, m & 0xF0, hi);                       /* ADC $1E: sets V */
    if (r->p & ENG_C) { r->a = 0x99; eng_nz(r, 0x99); return true; }
    r->a = (uint8_t)(h | lo);                                   /* ORA $1D */
    eng_cmp(r, r->a, 0xA0);
    if (r->p & ENG_C) { r->a = 0x99; eng_nz(r, 0x99); return true; }
    return false;                                               /* RTS with the CMP's flags */
}

bool eng_ai_decide(const EngContent *c, const EngBus *b, EngRegs *r, EngClassFn class_fn, void *user)
{
    uint8_t t = eng_rd(b, 0x017E);
    if (t >= ENG_AI_TYPES || !c->loaded) return false;
    uint16_t ptr = c->ai_type[t].ptr;
    uint8_t size = c->ai_type[t].size, useperm = c->ai_type[t].useperm;

    /* Check every table byte the walk can need before writing anything: the
     * walk reads at most 256 bytes from the class's start. */
    uint8_t x = eng_rd(b, 0x34), y = x >= 6 ? 1 : 0;
    uint8_t team = eng_rd(b, (uint16_t)(0x0508 + y));
    uint8_t cls;
    EngRegs fl = *r;                                            /* flags of the class path */
    if (team == 0) {
        cls = eng_rd(b, (uint16_t)(0x0451 + x));                /* X stays $0034 */
        eng_nz(&fl, cls);
    } else {
        x = useperm;                                            /* LDX $1A */
        uint8_t a = team;
        if (x) {
            if (team >= ENG_ORIG_TEAMS) return false;
            y = team;                                           /* TAY */
            a = c->ai_team_class[team];
        }
        eng_set(&fl, ENG_C, false);
        cls = eng_adc(&fl, a, 9);                               /* CLC; ADC #9 */
    }
    if (class_fn) cls = class_fn(user, eng_rd(b, 0x34), cls, useperm);   /* 05:AB3A */
    /* A content profile (ai_profile.h): its own chances for the types it
     * lists, the tables of its base class for the others. */
    const EngAiProfile *prof = NULL;
    if (cls >= ENG_CLASSES) {
        prof = eng_ai_profile_by_class(cls);
        if (!prof) return false;
        cls = prof->base;
        if (!prof->has[t]) prof = NULL;
    }
    uint16_t start = (uint16_t)(ptr + (unsigned)size * cls);
    uint8_t probe;
    if (!eng_ai_stream_byte(c, start, &probe) || !eng_ai_stream_byte(c, (uint16_t)(start + 255), &probe))
        return false;

    eng_wr(b, 0x19, size);
    eng_wr(b, 0x1A, 0);                                         /* counted down to 0 */
    eng_wr(b, 0x29, (uint8_t)start);
    eng_wr(b, 0x2A, (uint8_t)(start >> 8));
    r->p = fl.p;
    r->x = x;
    uint8_t saved_y = y;                                        /* 05:AE7F: TYA; PHA */

    uint8_t roll = 0x32;                                        /* three tries, then 50 */
    for (int tries = 0; tries < 3; tries++) {
        uint8_t v = eng_rng(b, r);
        eng_set(r, ENG_C, v & 1u);                              /* CLC; LSR A */
        v >>= 1;
        eng_cmp(r, v, 0x64);
        if (v < 0x64) { roll = v; break; }
    }
    eng_wr(b, 0x1A, roll);

    /* Binary to BCD by restoring division (divisors $A0 $50 $28 $14 $0A). */
    uint8_t div = 0xA0, q = 0, a = roll;
    for (int i = 0; i < 5; i++) {
        if (a >= div) { a = (uint8_t)(a - div); q++; }
        div >>= 1;
        q = (uint8_t)(q << 1);
    }
    q = (uint8_t)(q << 3);
    uint8_t bcd = (uint8_t)(a | q);
    eng_wr(b, 0x1B, div);
    eng_wr(b, 0x1C, q);
    eng_wr(b, 0x19, bcd);

    /* Walk the cumulative percentages until they reach the roll. */
    r->a = 0;
    uint8_t idx = 0;
    if (prof) {                                                 /* DESIGNED */
        idx = eng_ai_profile_outcome(prof, t, roll);
        eng_wr(b, 0x1B, idx);
        r->y = saved_y;
        r->a = idx;
        eng_wr(b, 0x017E, idx);
        eng_nz(r, idx);
        return true;
    }
    for (;;) {
        uint8_t m;
        eng_ai_stream_byte(c, (uint16_t)(start + idx), &m);
        if (bcd_add(b, r, m)) break;                            /* BCS */
        eng_cmp(r, r->a, 0x00);
        if (r->a != 0) {
            eng_cmp(r, r->a, bcd);
            if (r->p & ENG_C) break;                            /* CMP $19; BCS */
        }
        idx++;                                                  /* INY */
    }
    eng_wr(b, 0x1B, idx);                                       /* STY $1B */
    r->y = saved_y;                                             /* PLA; TAY */
    r->a = idx;                                                 /* LDA $1B */
    eng_wr(b, 0x017E, idx);
    eng_nz(r, idx);                                             /* 05:AB54 LDA $017E; RTS */
    return true;
}

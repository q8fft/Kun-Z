/* contact.c - ports of the player/ball box tests (contact.h), instruction by
 * instruction: every byte of scratch and every flag is the routine's own. */
#include "contact.h"

static uint8_t rd(const EngBus *b, unsigned a) { return eng_rd(b, (uint16_t)a); }
static void    sta(const EngBus *b, const EngRegs *r, unsigned a) { eng_wr(b, (uint16_t)a, r->a); }
static void    lda(EngRegs *r, uint8_t v) { r->a = v; eng_nz(r, v); }
static void    clc(EngRegs *r) { eng_set(r, ENG_C, false); }
static void    sec(EngRegs *r) { eng_set(r, ENG_C, true); }
static void    adc(EngRegs *r, uint8_t v) { r->a = eng_adc(r, r->a, v); }
static void    sbc(EngRegs *r, uint8_t v) { r->a = eng_sbc(r, r->a, v); }
static void    ldy(EngRegs *r, uint8_t v) { r->y = v; eng_nz(r, v); }
static bool    minus(const EngRegs *r) { return (r->p & ENG_N) != 0; }

static uint8_t at(const EngContactBoxes *w, unsigned a)
{
    return a >= ENG_BOXES_AT && a < ENG_BOXES_END ? w->byte[a - ENG_BOXES_AT] : 0;
}
/* LDA ($29),Y with Y = y */
static uint8_t rec(const EngContactBoxes *w, const EngBus *b, unsigned y)
{
    return at(w, (rd(b, 0x29) | (unsigned)rd(b, 0x2A) << 8) + y);
}

bool eng_contact_boxes_original(EngRomByte rom, void *user, EngContactBoxes *w)
{
    for (unsigned a = ENG_BOXES_AT; a < ENG_BOXES_END; a++)
        w->byte[a - ENG_BOXES_AT] = rom(user, 0x9, (uint16_t)a);
    for (unsigned i = 0; i < ENG_BODY_POSES + ENG_ACTION_POSES; i++) {
        bool body = i < ENG_BODY_POSES;
        unsigned p = body ? ENG_BOXES_AT + 2 * i : 0xB8ADu + 2 * (i - ENG_BODY_POSES);
        unsigned q = at(w, p) | (unsigned)at(w, p + 1) << 8;
        if (body ? q < 0xB8A5 || q + 4 > 0xB8AD : q < 0xB901 || q + 6 > ENG_BOXES_END) return false;
    }
    return true;
}

/* The pose's record: LDX slot; LDA $C0,X; AND #$7F; ASL; TAY; ($29) = list[Y]. */
static bool point(const EngContactBoxes *w, const EngBus *b, EngRegs *r, uint8_t slot, unsigned list, unsigned poses)
{
    uint8_t pose = slot < 13 ? rd(b, 0xC0u + slot) & 0x7F : 0xFF;
    if (pose >= poses) return false;
    r->x = slot;
    r->y = (uint8_t)(pose << 1);
    clc(r);                                             /* ASL of a value below $80 */
    lda(r, at(w, list + r->y)); sta(b, r, 0x29);
    lda(r, at(w, list + r->y + 1u)); sta(b, r, 0x2A);
    return true;
}

/* 09:B74E: the body's low corner (x $1C/$1D, z $20/$21), width $19, height $1B. */
static void body_box(const EngContactBoxes *w, const EngBus *b, EngRegs *r)
{
    unsigned x = r->x;
    lda(r, rd(b, 0x51 + x)); sta(b, r, 0x1D);
    uint8_t low = rd(b, 0x43 + x);
    bool right = (rd(b, 0xC0 + x) & 0x80) != 0;
    if (!right) {                                       /* mirrored: measured from the other edge */
        lda(r, low); sec(r); sbc(r, rec(w, b, 2)); low = r->a;
        lda(r, rd(b, 0x1D)); sbc(r, 0); sta(b, r, 0x1D);
    }
    lda(r, low); sta(b, r, 0x1C);
    lda(r, rec(w, b, 0));
    if (!right) { lda(r, r->a ^ 0xFF); clc(r); adc(r, 1); }
    lda(r, r->a);
    clc(r);
    uint8_t p = r->p;                                   /* PHP: the offset's sign */
    adc(r, rd(b, 0x1C)); sta(b, r, 0x1C);
    lda(r, rd(b, 0x1D)); adc(r, 0);
    r->p = p;
    if (minus(r)) { clc(r); adc(r, 0xFF); }
    sta(b, r, 0x1D);
    lda(r, rec(w, b, 1));
    clc(r);
    p = r->p;
    adc(r, rd(b, 0x97 + x)); sta(b, r, 0x20);
    lda(r, rd(b, 0xA5 + x)); adc(r, 0);
    r->p = p;
    if (minus(r)) { clc(r); adc(r, 0xFF); }
    sta(b, r, 0x21);
    lda(r, rec(w, b, 2)); sta(b, r, 0x19);
    ldy(r, 3);
    lda(r, rec(w, b, 3)); sta(b, r, 0x1B);
}

/* A ball coordinate: ($hi:$lo) + add, stored at `to`. */
static void ball_edge(const EngBus *b, EngRegs *r, unsigned lo, unsigned hi, int add, unsigned to)
{
    lda(r, rd(b, lo));
    if (add < 0) { sec(r); sbc(r, (uint8_t)-add); } else { clc(r); adc(r, (uint8_t)add); }
    sta(b, r, to);
    lda(r, rd(b, hi));
    if (add < 0) sbc(r, 0); else adc(r, 0);
    sta(b, r, to + 1);
}

/* 09:B7B2 / 09:B800: do the boxes overlap on every axis? On each, the distance
 * of the low corners must be below the width of the box that starts first.
 * `a`, `bx`: corners (two bytes per axis); `size`: widths, the second box's
 * first, the first box's `second` bytes later; `d`: scratch. Carry = yes. */
static void overlap(const EngBus *b, EngRegs *r, unsigned a, unsigned bx, unsigned size, uint8_t second,
                    unsigned d, unsigned axes)
{
    r->y = 0; r->x = 0;
    for (;;) {
        lda(r, rd(b, a + r->x)); sec(r); sbc(r, rd(b, bx + r->x)); sta(b, r, d);
        lda(r, rd(b, a + 1 + r->x)); sbc(r, rd(b, bx + 1 + r->x)); sta(b, r, d + 1);
        if (minus(r)) {
            lda(r, r->y); clc(r); adc(r, second); ldy(r, r->a);
            lda(r, rd(b, d)); lda(r, r->a ^ 0xFF); clc(r); adc(r, 1); sta(b, r, d);
            uint8_t p = r->p;                           /* PHP: the carry of the negation */
            lda(r, rd(b, d + 1)); lda(r, r->a ^ 0xFF); sta(b, r, d + 1);
            r->p = p;
            lda(r, rd(b, d + 1)); adc(r, 0); sta(b, r, d + 1);
        }
        lda(r, rd(b, d)); sec(r); sbc(r, rd(b, size + r->y)); sta(b, r, d);
        lda(r, rd(b, d + 1)); sbc(r, 0);
        if (!minus(r)) { clc(r); return; }
        r->x = (uint8_t)(r->x + 2);
        lda(r, r->y);
        if (axes == 2) {
            lda(r, r->a & 1); clc(r); adc(r, 1); ldy(r, r->a);
            lda(r, r->a & 1);
            if (r->a == 0) { sec(r); return; }
        } else {
            eng_cmp(r, r->a, second);
            if (r->p & ENG_C) { sec(r); sbc(r, second); }
            clc(r); adc(r, 1); ldy(r, r->a);
            eng_cmp(r, r->a, 3);
            if (r->p & ENG_C) { sec(r); return; }
        }
    }
}

bool eng_contact_body(const EngContactBoxes *w, const EngBus *b, EngRegs *r)
{
    if (!point(w, b, r, rd(b, 0x0100), ENG_BOXES_AT, ENG_BODY_POSES)) return false;
    body_box(w, b, r);
    static const uint8_t FROM[] = { 0x19, 0x1B, 0x1C, 0x1D, 0x20, 0x21 };
    for (unsigned i = 0; i < sizeof FROM; i++) { lda(r, rd(b, FROM[i])); sta(b, r, 0x23 + i); }
    lda(r, 0x0C); sta(b, r, 0x1D); sta(b, r, 0x1E);     /* 09:B692: the ball is 12 x 12 */
    ball_edge(b, r, 0x4F, 0x5D, -6, 0x1F);
    ball_edge(b, r, 0xA3, 0xB1, 2, 0x21);
    overlap(b, r, 0x25, 0x1F, 0x1D, 6, 0x1B, 2);
    return true;
}

bool eng_contact_action(const EngContactBoxes *w, const EngBus *b, EngRegs *r)
{
    if (!point(w, b, r, rd(b, 0x0034), 0xB8AD, ENG_ACTION_POSES)) return false;
    unsigned x = r->x;
    lda(r, 0xFF); sta(b, r, 0x1D); sta(b, r, 0x1F);     /* 09:B6E5: the action's box */
    lda(r, rec(w, b, 0)); sta(b, r, 0x19);
    if (!(rd(b, 0xC0 + x) & 0x80)) {
        lda(r, rec(w, b, 3)); clc(r); adc(r, rd(b, 0x19));
        lda(r, r->a ^ 0xFF); clc(r); adc(r, 1); sta(b, r, 0x19);
    }
    lda(r, rd(b, 0x19));
    if (!minus(r)) eng_wr(b, 0x1D, (uint8_t)(rd(b, 0x1D) + 1));
    clc(r); adc(r, rd(b, 0x43 + x)); sta(b, r, 0x1C);
    lda(r, rd(b, 0x51 + x)); adc(r, rd(b, 0x1D)); sta(b, r, 0x1D);
    eng_wr(b, 0x1A, 0);
    lda(r, rec(w, b, 1)); sta(b, r, 0x19);
    if (minus(r)) eng_wr(b, 0x1A, 0xFF);
    clc(r); lda(r, rd(b, 0x6D + x)); adc(r, rd(b, 0x19)); sta(b, r, 0x1E);
    lda(r, rd(b, 0x7B + x)); adc(r, rd(b, 0x1A)); sta(b, r, 0x1F);
    clc(r); lda(r, rd(b, 0x97 + x)); adc(r, rec(w, b, 2)); sta(b, r, 0x20);
    lda(r, rd(b, 0xA5 + x)); adc(r, 0); sta(b, r, 0x21);
    for (unsigned i = 0; i < 3; i++) { lda(r, rec(w, b, 3 + i)); sta(b, r, 0x19 + i); }
    lda(r, 0x0E); sta(b, r, 0x22); sta(b, r, 0x24);     /* 09:B6B3: the ball is 14 x 4 x 14 */
    lda(r, 0x04); sta(b, r, 0x23);
    ball_edge(b, r, 0x4F, 0x5D, -7, 0x25);
    ball_edge(b, r, 0x79, 0x87, -2, 0x27);
    ball_edge(b, r, 0xA3, 0xB1, 1, 0x29);
    overlap(b, r, 0x25, 0x1C, 0x19, 9, 0x2B, 3);
    return true;
}

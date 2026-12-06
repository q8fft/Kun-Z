/* moves.c - players' own tackles (engine/moves.h) inside the game's code.
 *
 * For a registry player whose team file names a move, when his own tackle made
 * the hit (attacker $0100, victim $0101):
 *   09:BECC BCS      a charge compares the two staminas: fall = always
 *   09:BE50 LDA      a slide decided trip or fall: fall = always
 *   09:BEFF LDA      a charge hits: sound
 *   09:BE53, 09:BF07 the victim's stamina before the loss: damage
 *   0D:A23A LDA      a fall has its speeds: launch, push
 *   09:BCA2          the tackles' turn in each tick: flying victims topple others
 * A charge is also lost by the one who started it; then his move does nothing.
 * KUNZ_MOVE_TRACE=1 prints what the game did (tests/moves_check.py).
 */
#include "registry.h"
#include "cyc_core.h"
#include "mod_function_hooks.h"
#include "kunz_extras.h"
#include "moves.h"

#include <stdlib.h>
#include <string.h>

#define PLAYERS 12
enum { CHARGE = 0x1A, SLIDE = 0x1B, FALL = 0x0B };

static int s_trace;
static struct Fall {                    /* a victim: which move, who did it, when; then his flight */
    const EngMove *move;
    int by;
    unsigned long frame;
    bool flying, toppled;
} s_fall[PLAYERS];
static char s_sound[32];                /* the sound the last hit asks for */
static unsigned long s_sound_frame;

static uint8_t ram(unsigned a) { return cyc_cpu_ram()[a & 0x7FF]; }
static int16_t word(unsigned lo, unsigned hi) { return (int16_t)(ram(lo) | ram(hi) << 8); }
static uint8_t state(int x) { return ram(0x03FC + (unsigned)x) & 0x7F; }

/* The move slot `x` uses for his tackle in progress, or NULL. */
static const EngMove *tackle(int x)
{
    const RegTeam *t = x < PLAYERS ? reg_side_team(x >= 6) : NULL;
    int m = t ? reg_slot_member(t, x) : -1;
    if (m < 0) return NULL;
    return state(x) == CHARGE ? t->player[m].charge : state(x) == SLIDE ? t->player[m].slide : NULL;
}

/* The hit sound to come is the move's (or, without one, the game's). */
static void set_sound(const EngMove *m)
{
    memcpy(s_sound, m ? m->sound : "", m ? sizeof s_sound : 1);
    s_sound_frame = reg_frame();
}

/* The victim Y is hit by X: remember the move for the sound and his fall. */
static const EngMove *hit(const CycModRegs *r)
{
    const EngMove *m = r->x == ram(0x0100) && r->y != r->x && r->y < PLAYERS ? tackle(r->x) : NULL;
    if (r->y < PLAYERS) s_fall[r->y] = (struct Fall){ m, r->x, reg_frame(), false, false };
    set_sound(m);
    return m;
}

const char *kunz_move_sound(void) { return s_sound[0] && reg_frame() - s_sound_frame <= 1 ? s_sound : NULL; }

static int on_charge(uint16_t addr)     /* BECC: carry = the charger is at least as strong, A = by how much */
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (cyc_mod_isolated()) return 0;
    const EngMove *m = tackle(r.x);
    if (s_trace)
        fprintf(stderr, "move: frame %lu clash %d %d who %02X stamina %d %d\n", reg_frame(), r.x, r.y, ram(0x0451u + r.x),
                ram(0x0184u + r.x), ram(0x0184u + r.y));
    if (!m || !m->fall_always) return 0;
    r.a = 0x7F;                         /* he wins, and clearly */
    r.p |= 1;
    cyc_mod_set_regs(&r);
    return 0;
}

static int on_slide(uint16_t addr)      /* BE50: state $09 (trip) or $0B (fall) is in $03FC,Y */
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    const EngMove *m = cyc_mod_isolated() ? NULL : tackle(r.x);
    if (m && m->fall_always) reg_poke((uint16_t)(0x03FC + r.y), FALL);
    return 0;
}

static int on_charge_hit(uint16_t addr)  /* BEFF: before the hit's sound */
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (!cyc_mod_isolated()) hit(&r);
    return 0;
}

/* A = the victim's stamina; the game takes `loss` off it next, down to 0. */
static int damage(uint8_t loss, const char *what)
{
    CycModRegs r;
    cyc_mod_regs(&r);
    if (cyc_mod_isolated()) return 0;
    const EngMove *m = hit(&r);
    if (s_trace)
        fprintf(stderr, "move: frame %lu %s %d %d attacker %d state %02X who %02X move %s stamina %d air %d\n", reg_frame(), what, r.x, r.y,
                ram(0x0100), state(r.x), ram(0x0451u + r.x), m ? m->key : "-", r.a, ram(0x0439u + r.y) >> 7);
    if (!m || !m->has_damage) return 0;
    unsigned a = r.a > m->damage ? r.a - m->damage + loss : loss;
    r.a = (uint8_t)(a > 255 ? 255 : a);
    reg_set_nz(&r, r.a);
    cyc_mod_set_regs(&r);
    return 0;
}
static int on_slide_loss(uint16_t addr)  { (void)addr; return damage(3, "slide"); }
static int on_charge_loss(uint16_t addr) { (void)addr; return damage(6, "charge"); }

static void scale(unsigned lo, unsigned hi, uint8_t n)
{
    uint16_t v = (uint16_t)eng_move_scale(word(lo, hi), n);
    reg_poke((uint16_t)lo, (uint8_t)v);
    reg_poke((uint16_t)hi, (uint8_t)(v >> 8));
}

static int on_fall(uint16_t addr)       /* A23A, X = the player whose fall begins */
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (cyc_mod_isolated() || r.x >= PLAYERS) return 0;
    struct Fall *f = &s_fall[r.x];
    const EngMove *m = f->move && state(r.x) == FALL && reg_frame() - f->frame <= 4 ? f->move : NULL;
    if (!m) { f->move = NULL; return 0; }
    f->flying = true;
    int16_t vx = word(0x0394u + r.x, 0x03A1u + r.x), vz = word(0x03C8u + r.x, 0x03D5u + r.x);
    if (!f->toppled) {
        scale(0x0394u + r.x, 0x03A1u + r.x, m->push);
        scale(0x03C8u + r.x, 0x03D5u + r.x, m->launch);
    }
    if (s_trace)
        fprintf(stderr, "move: frame %lu fall %d move %s toppled %d kind %d base %d %d\n", reg_frame(), r.x, m->key, f->toppled,
                ram(0x0421u + r.x), vx, vz);
    return 0;
}

static struct { int range; const EngMove *move; } s_strike[PLAYERS];     /* for the tackles' next turn */
void moves_strike(int x, int range, const EngMove *m) { s_strike[x].range = range; s_strike[x].move = m; }

/* x knocks y down as the game's charge does; what it does to him is `m`'s, and `by` is spared by his flight. */
static bool knock(int x, int y, int by, const EngMove *m, bool toppled)
{
    unsigned before = ram(0x0184u + (unsigned)y);
    reg_poke(0x0100, (uint8_t)x);
    reg_poke(0x0101, (uint8_t)y);
    CycModRegs r;
    cyc_mod_regs(&r);
    r.x = (uint8_t)x;
    r.y = (uint8_t)y;
    if (!cyc_mod_call_commit(0xBF04, &r)) return false;
    set_sound(m);
    kunz_audio_play(0x28);                              /* the game's hit */
    if (m && m->has_damage) reg_poke((uint16_t)(0x0184 + y), (uint8_t)(before > m->damage ? before - m->damage : 0));
    s_fall[y] = (struct Fall){ m, by, reg_frame(), false, toppled };
    if (s_trace)
        fprintf(stderr, "move: frame %lu %s %d %d stamina %u %d state %02X\n", reg_frame(), toppled ? "topple" : "strike", x, y, before,
                ram(0x0184u + (unsigned)y), ram(0x03FCu + (unsigned)y));
    return true;
}

static bool upright(int y) { return y % 6 != 5 && state(y) <= 0x1C && reg_peek((uint16_t)(0xBD19 + state(y))); }

static int distance(unsigned lo, unsigned hi, int a, int b) { return abs(word(lo + (unsigned)a, hi + (unsigned)a) - word(lo + (unsigned)b, hi + (unsigned)b)); }

/* Lightning: whoever is on his feet there goes down, as from an opponent's charge. */
static struct { int x, y, reach; } s_bolt;
void moves_lightning(int x, int y, int reach) { s_bolt.x = x; s_bolt.y = y; s_bolt.reach = reach; }

static int on_tackles(uint16_t addr)    /* BCA2: bank 9 is in, X and Y are free */
{
    (void)addr;
    if (cyc_mod_isolated()) return 0;
    techniques_turn();
    storms_turn();
    kunz_length_begin(ENG_AS_GAME, 0);
    kunz_shootout_tick();
    kunz_length_end();
    kunz_crowd_tick();
    for (int y = 0; s_bolt.reach && y < PLAYERS; y++)
        if (upright(y) && abs(word(0x43u + (unsigned)y, 0x51u + (unsigned)y) - s_bolt.x) <= s_bolt.reach
            && abs(word(0x6Du + (unsigned)y, 0x7Bu + (unsigned)y) - s_bolt.y) <= s_bolt.reach && !knock((y + 6) % PLAYERS, y, y, NULL, false)) break;
    s_bolt.reach = 0;
    for (int x = 0; x < PLAYERS; x++) {
        int range = s_strike[x].range;
        s_strike[x].range = 0;
        if (range && s_trace) {
            fprintf(stderr, "move: frame %lu striking %d range %d", reg_frame(), x, range);
            for (unsigned y = 0; y < PLAYERS; y++) fprintf(stderr, " %d:%d:%d:%d", upright((int)y), word(0x43 + y, 0x51 + y), word(0x6D + y, 0x7B + y), word(0x97 + y, 0xA5 + y));
            fputc('\n', stderr);
        }
        for (int y = x < 6 ? 6 : 0, end = y + 5; range && y < end; y++)
            if (upright(y) && distance(0x43, 0x51, x, y) <= range && distance(0x6D, 0x7B, x, y) <= range && ram(0x97u + (unsigned)y) < 16
                && !knock(x, y, x, s_strike[x].move, false)) return 0;
    }
    for (int x = 0; x < PLAYERS; x++) {
        struct Fall *f = &s_fall[x];
        if (!f->flying) continue;
        if (state(x) != FALL) { f->flying = false; f->move = NULL; continue; }
        if (!f->move->topple || !(ram(0x0439u + (unsigned)x) & 0x80)) continue;
        if (s_trace) {
            fprintf(stderr, "move: frame %lu flying %d by %d", reg_frame(), x, f->by);
            for (unsigned y = 0; y < PLAYERS; y++)
                fprintf(stderr, " %02X:%d:%d:%d", state((int)y), word(0x43 + y, 0x51 + y), word(0x6D + y, 0x7B + y), word(0x97 + y, 0xA5 + y));
            fputc('\n', stderr);
        }
        for (int y = 0; y < PLAYERS; y++) {
            if (y == x || y == f->by || !upright(y)) continue;
            if (distance(0x43, 0x51, x, y) >= 16 || distance(0x6D, 0x7B, x, y) >= 8 || distance(0x97, 0xA5, x, y) >= 32) continue;
            if (!knock(x, y, f->by, f->move, true)) return 0;
        }
    }
    return 0;
}

/* Traces only: what the game then has. */
static int on_after_loss(uint16_t addr)
{
    CycModRegs r;
    cyc_mod_regs(&r);
    if (!cyc_mod_isolated())
        fprintf(stderr, "move: frame %lu %s-after %d stamina %d state %02X\n", reg_frame(), addr == 0xBE5D ? "slide" : "charge", r.y,
                ram(0x0184u + r.y), state(r.y));
    return 0;
}
static int on_after_fall(uint16_t addr)
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (!cyc_mod_isolated() && r.x < PLAYERS && s_fall[r.x].flying)
        fprintf(stderr, "move: frame %lu fall-after %d speeds %d %d\n", reg_frame(), r.x,
                word(0x0394u + r.x, 0x03A1u + r.x), word(0x03C8u + r.x, 0x03D5u + r.x));
    return 0;
}

static const struct { const char *id; uint16_t addr; int (*fn)(uint16_t); } H[] = {
    { "kunz.move.tackles", 0xBCA2, on_tackles },       { "kunz.move.clash", 0xBECC, on_charge },
    { "kunz.move.slide", 0xBE50, on_slide },           { "kunz.move.slide_loss", 0xBE53, on_slide_loss },
    { "kunz.move.charge_hit", 0xBEFF, on_charge_hit },
    { "kunz.move.charge_loss", 0xBF07, on_charge_loss }, { "kunz.move.fall", 0xA23A, on_fall },
    { "kunz.move.slide_after", 0xBE5D, on_after_loss }, { "kunz.move.charge_after", 0xBF11, on_after_loss },
    { "kunz.move.fall_after", 0xA246, on_after_fall },
};

/* Called when a loaded team has a player with a move of his own. */
bool moves_enable(void)
{
    s_trace = getenv("KUNZ_MOVE_TRACE") != NULL;
    for (unsigned i = 0; i < sizeof(H) / sizeof(H[0]) - (s_trace ? 0 : 3); i++)   /* the last three only trace */
        if (!nes_mod_set_function_hook_enabled(H[i].id, 1)) return false;
    return true;
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_moves(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_moves_constructor)(void) = register_moves;
#pragma comment(linker, "/include:register_moves_constructor")
static void __cdecl register_moves(void)
#else
static void register_moves(void) __attribute__((constructor));
static void register_moves(void)
#endif
{
    for (unsigned i = 0; i < sizeof(H) / sizeof(H[0]); i++)
        if (!nes_mod_register_function_entry_plugin(H[i].id, H[i].addr, H[i].fn))
            fprintf(stderr, "kunz: moves registration failed (%s)\n", H[i].id);
}

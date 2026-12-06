/* shot_lab.c - do the original special shots, written as data, fly like the ROM's?
 *
 * With KUNZ_SHOT_LAB=N the first original special shot of a match stops to
 * run a comparison on scratch copies of the machine: every loaded shot file
 * with `base = 80..95` and a key starting with `game_` is launched N times
 * from random places beside the ROM's own handler of that id (0D:AB3E launch,
 * AC6F tick, B523 advance, A9ED sprite). Ball position, direction, speed,
 * hold and sprite must agree on every tick until the ball leaves the pitch.
 * The match itself goes on unchanged (tests/shot_data_check.py).
 */
#include "registry.h"
#include "kunz_extras.h"
#include "cyc_core.h"
#include "shots.h"

#include <stdlib.h>
#include <string.h>

#define TICKS 200

typedef struct { uint8_t ball[9], dir, speed, sprite, hold; } Tick;

static const EngBus BUS = { reg_bus_rd, reg_bus_wr, NULL };
static uint32_t s_seed = 0x9E3779B9u;
static unsigned rnd(unsigned n) { s_seed ^= s_seed << 13; s_seed ^= s_seed >> 17; s_seed ^= s_seed << 5; return s_seed % n; }

static uint8_t call(uint16_t addr, uint8_t a, bool *carry)
{
    CycModRegs r;
    cyc_mod_regs(&r);
    r.a = a;
    r.p &= (uint8_t)~0x01;
    if (!cyc_mod_call(addr, &r)) fprintf(stderr, "shot lab: call %04X failed\n", addr);
    if (carry) *carry = r.p & 1;
    return r.a;
}
static uint8_t aim(void *user) { (void)user; return call(0xB3AB, 0x0D, NULL); }
static void sound(void *user, uint8_t id) { (void)user; call(0xFA70, id, NULL); }
static const EngShotHost HOST = { aim, sound, NULL };

/* Fly one shot to the edge of the pitch on a scratch machine; s NULL: the ROM's. */
static int fly(const EngShot *s, const EngContent *c, uint8_t id, const uint8_t *launch, Tick *out)
{
    static const uint16_t BALL[9] = { 0x41, 0x4F, 0x5D, 0x6B, 0x79, 0x87, 0x95, 0xA3, 0xB1 };
    const uint8_t *ram = cyc_cpu_ram();
    int n = 0;
    if (!cyc_mod_isolate_begin()) return 0;
    for (int i = 0; i < 9; i++) cyc_mod_poke(BALL[i], launch[i]);
    cyc_mod_poke(0x034, 12);
    cyc_mod_poke(0x032C, launch[9]);                /* who shot */
    cyc_mod_poke(0x0361, launch[10]);
    cyc_mod_poke(0x03EE, 0x60); cyc_mod_poke(0x03FB, 0);
    cyc_mod_poke(0x0190, 0); cyc_mod_poke(0x0191, 0);
    cyc_mod_poke(0x0347, 0);
    cyc_mod_poke(0x017F, id);
    if (s) eng_shot_launch(s, c, &BUS); else call(0xAB3E, 0, NULL);
    for (; n < TICKS; n++) {
        cyc_mod_poke(0x0110, (uint8_t)(n + 1));
        bool hold;
        if (s) hold = eng_shot_tick(s, c, &BUS, &HOST); else call(0xAC6F, 0, &hold);
        if (!hold) call(0xB523, 0, NULL);
        if (s) eng_shot_sprite(s, c, &BUS); else call(0xA9ED, id, NULL);
        Tick *t = &out[n];
        for (int i = 0; i < 9; i++) t->ball[i] = ram[BALL[i]];
        t->dir = ram[0x0361]; t->speed = ram[0x036E]; t->sprite = ram[0xCC]; t->hold = hold;
        unsigned x = ram[0x4F] | ram[0x5D] << 8, y = ram[0x79] | ram[0x87] << 8;
        if (x < 0x44 || x > 0x3BF || y < 0x20 || y > 0x18F) { n++; break; }     /* 05:B4D1's limits */
    }
    cyc_mod_isolate_end();
    return n;
}

static void print(const char *who, const Tick *t)
{
    fprintf(stderr, " %s x %02X%02X%02X y %02X%02X%02X z %02X%02X%02X dir %02X speed %02X hold %d sprite %02X", who,
            t->ball[2], t->ball[1], t->ball[0], t->ball[5], t->ball[4], t->ball[3], t->ball[8], t->ball[7], t->ball[6],
            t->dir, t->speed, t->hold, t->sprite);
}

void shot_lab(const EngContent *c)
{
    static bool done;
    static Tick a[TICKS], b[TICKS];
    const char *env = getenv("KUNZ_SHOT_LAB");
    if (done || !env || cyc_mod_isolated()) return;
    done = true;
    int tries = atoi(env);
    for (int i = 0; i < eng_shot_count(); i++) {
        const EngShot *s = eng_shot(i);
        if (!s->base || strncmp(s->key, "game_", 5)) continue;
        long ticks = 0, wrong = 0, held = 0;
        for (int v = 0; v < tries; v++) {
            unsigned x = 0x80 + rnd(0x300), y = 0x70 + rnd(0xF0), side = rnd(2);
            uint8_t launch[11] = { (uint8_t)rnd(256), (uint8_t)x, (uint8_t)(x >> 8), (uint8_t)rnd(256), (uint8_t)y, (uint8_t)(y >> 8),
                                   (uint8_t)rnd(256), (uint8_t)(8 + rnd(0x18)), 0, (uint8_t)(6 * side + rnd(6)),
                                   (uint8_t)((side ? 0xC0 : 0x40) + (int)rnd(33) - 16) };
            int na = fly(NULL, c, s->base, launch, a), nb = fly(s, c, s->id, launch, b);
            for (int t = 0; t < na || t < nb; t++) {
                ticks++;
                if (t < na && a[t].hold) held++;
                if (t < na && t < nb && !memcmp(&a[t], &b[t], sizeof(Tick))) continue;
                if (!wrong++ && t < na && t < nb) {
                    fprintf(stderr, "shot lab: %s first difference, launch %d tick %d:", s->key, v, t + 1);
                    print("ROM", &a[t]); print("file", &b[t]); fputc('\n', stderr);
                }
                break;                              /* a flight that went wrong stays wrong */
            }
        }
        fprintf(stderr, "shot lab: %s base %02X launches %d ticks %ld held %ld wrong %ld\n", s->key, s->base, tries, ticks, held, wrong);
    }
}

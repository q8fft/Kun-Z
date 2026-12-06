/* team_play.c - per-player and team gameplay attributes of registry teams.
 *
 * Every reader of these attributes indexes a ROM table by the character class
 * (players) or the team id (tactics) and uses the value right away.
 * Each site below sits on the instruction
 * that consumes the loaded value; for a player or team of the registry whose
 * attribute is its own, the callback replaces the value in A (and the flags
 * the next instruction reads) and lets the original instruction run. For
 * original teams, and for attributes a registry team inherits, the callbacks
 * do nothing: the original code runs on the base team's data (registry.h).
 *
 *   site   instruction            attribute (RegPlayer / RegTeam)
 *   05:B171 STA $0184,X            stamina at match setup (05:B154)
 *   0C:9F9F STA $0362,X            speed bonus: $0362,X + speed (0C:9F79; not
 *                                  in set-piece phases 1-3, which use class 3)
 *   0D:B333 CMP $1A                special shot step (human kicker, 0D:B302)
 *   0D:B345 STA $017F              special shot id (human and CPU paths)
 *   0D:B358 STA $017F              no special shot, but for `shot_step = any`, who always has his:
 *                                  the game gives the men a person does not control none
 *   05:AB3A STA $1A                class whose decision tables are used (05:AB00;
 *                                  type 00 maps an opponent class through $AB57)
 *   0C:8715 STA $1B                pressing count (0C:870C, side $19)
 *   0C:8740 ASL A                  tactic class, zone thresholds (0C:8737, side $19)
 *   0C:974A BEQ $9775              tactic class, formation offsets (0C:96D9)
 */
#include "kunz_extras.h"
#include "registry.h"
#include "cyc_core.h"
#include "mod_function_hooks.h"
#include "content.h"

enum { S_STAMINA, S_SPEED, S_STEP, S_SHOT, S_ANY, S_AI, S_PRESS, S_ZONE, S_FORM, S_COUNT };
static const char *const SITE_ID[S_COUNT] = {
    "kunz.play.stamina", "kunz.play.speed", "kunz.play.shot_step", "kunz.play.shot", "kunz.play.shot_any",
    "kunz.play.ai", "kunz.play.pressing", "kunz.play.zone", "kunz.play.formation",
};
static unsigned long s_acted[S_COUNT], s_fired[S_COUNT];

static uint8_t ram(uint16_t a) { return cyc_cpu_ram()[a & 0x7FF]; }

/* The registry player in slot `slot`, if it owns attribute `bit`. */
static const RegPlayer *own_player_in(const uint8_t *ram, int slot, uint16_t bit)
{
    const RegTeam *t = reg_side_team_in(ram, slot >= 6);
    int m = reg_slot_member_in(ram, t, slot);
    if (m < 0 || !(t->player[m].own & bit)) return NULL;
    return &t->player[m];
}
static const RegPlayer *own_player(int slot, uint16_t bit) { return own_player_in(cyc_cpu_ram(), slot, bit); }

static const RegTeam *own_team(int side, uint16_t bit)
{
    const RegTeam *t = reg_side_team(side);
    return t && (t->own & bit) ? t : NULL;
}

/* Counters count the live machine only, not isolated calls (engine shadow
 * runs of the original). */
static void count_fired(int site) { if (!cyc_mod_isolated()) s_fired[site]++; }

static void set_a(uint8_t v, int site)
{
    CycModRegs r;
    cyc_mod_regs(&r);
    r.a = v;
    reg_set_nz(&r, v);
    cyc_mod_set_regs(&r);
    if (!cyc_mod_isolated()) s_acted[site]++;
}

static int on_stamina(uint16_t addr)
{
    (void)addr;
    count_fired(S_STAMINA);
    if (!cyc_mod_isolated()) bench_rested();
    CycModRegs r;
    cyc_mod_regs(&r);
    const RegPlayer *p = own_player(r.x, OWN_STAMINA);
    if (p) { set_a(p->stamina, S_STAMINA); REG_TRACE("stamina slot %d = %02X", r.x, p->stamina); }
    return 0;
}

static int on_speed(uint16_t addr)
{
    (void)addr;
    count_fired(S_SPEED);
    CycModRegs r;
    cyc_mod_regs(&r);
    uint8_t phase = ram(0x0329) & 0x7F;
    if (phase != 0 && phase < 4) return 0;           /* the game uses class 3 for everyone */
    const RegPlayer *p = own_player(r.x, OWN_SPEED);
    if (!p) return 0;
    uint8_t m = ram((uint16_t)(0x0362 + r.x)), b = (uint8_t)p->speed;
    unsigned sum = (unsigned)m + b;                  /* CLC; ADC */
    uint8_t res = (uint8_t)sum;
    r.a = res;
    r.p = (uint8_t)(r.p & ~0xC3);
    r.p |= (uint8_t)((res & 0x80) | (res ? 0 : 0x02) | (sum > 0xFF ? 0x01 : 0)
                     | ((~(m ^ b) & (m ^ res) & 0x80) ? 0x40 : 0));
    cyc_mod_set_regs(&r);
    s_acted[S_SPEED]++;
    return 0;
}

static int on_shot_step(uint16_t addr)
{
    (void)addr;
    count_fired(S_STEP);
    const RegPlayer *p = own_player(ram(0x0034), OWN_SHOT_STEP);
    if (p) set_a(p->shot_step, S_STEP);
    return 0;
}

static int on_shot(uint16_t addr)
{
    (void)addr;
    count_fired(S_SHOT);
    int slot = ram(0x0034);
    const RegPlayer *p = own_player(slot, OWN_SHOT);
    if (kunz_studio_shot() >= 0) set_a((uint8_t)kunz_studio_shot(), S_SHOT);       /* the studio's, whoever shoots */
    else if (p) { set_a(p->shot, S_SHOT); REG_TRACE("special shot slot %d = %02X", slot, p->shot); }
    return 0;
}

static int on_any_shot(uint16_t addr)
{
    (void)addr;
    count_fired(S_ANY);
    const RegPlayer *p = own_player(ram(0x0034), OWN_SHOT_STEP);
    if (p && p->shot_step == REG_ANY_STEP && p->own & OWN_SHOT) set_a(p->shot, S_ANY);
    return 0;
}

uint8_t team_play_ai_class(const uint8_t *ram, uint8_t slot, uint8_t rom_class, uint8_t useperm)
{
    const RegPlayer *p = own_player_in(ram, slot, OWN_AI);
    if (!p) return rom_class;
    uint8_t c = p->ai;
    if (useperm && c >= 0x0A && c < ENG_CLASSES)     /* as the game maps a team; content profiles stay */
        c = (uint8_t)(reg_peek((uint16_t)(0xAB57 + (c - 9))) + 9);
    return c;
}

static int on_ai(uint16_t addr)
{
    (void)addr;
    count_fired(S_AI);
    CycModRegs r;
    cyc_mod_regs(&r);
    if (own_player(ram(0x0034), OWN_AI)) set_a(team_play_ai_class(cyc_cpu_ram(), ram(0x0034), r.a, ram(0x1A)), S_AI);
    return 0;
}

static int on_pressing(uint16_t addr)
{
    (void)addr;
    count_fired(S_PRESS);
    const RegTeam *t = own_team(ram(0x19), OWN_PRESSING);
    if (t) set_a(t->pressing, S_PRESS);
    return 0;
}

uint8_t team_play_tactic_class(const uint8_t *ram, uint8_t side, uint8_t rom_class)
{
    const RegTeam *t = reg_side_team_in(ram, side);
    return t && (t->own & OWN_TACTIC) ? t->tactic : rom_class;
}

static int on_zone(uint16_t addr)
{
    (void)addr;
    count_fired(S_ZONE);
    const RegTeam *t = own_team(ram(0x19), OWN_TACTIC);
    if (t) set_a(t->tactic, S_ZONE);
    return 0;
}

static int on_formation(uint16_t addr)
{
    (void)addr;
    count_fired(S_FORM);
    const RegTeam *t = own_team(ram(0x0034) >= 6, OWN_TACTIC);
    if (t) set_a(t->tactic, S_FORM);
    return 0;
}

bool team_play_enable(void)
{
    for (int i = 0; i < S_COUNT; i++)
        if (!nes_mod_set_function_hook_enabled(SITE_ID[i], 1)) return false;
    return true;
}

/* KUNZ_TEAMS_TRACE: how often each site replaced a value, every 600 frames. */
void team_play_frame_end(void)
{
    if (!reg_trace || reg_frame() % 600 != 599) return;
    fprintf(stderr, "teams: frame %lu play sites acted:", reg_frame());
    for (int i = 0; i < S_COUNT; i++) fprintf(stderr, " %s=%lu", SITE_ID[i] + 10, s_acted[i]);
    fprintf(stderr, "\nteams: frame %lu play sites fired:", reg_frame());
    for (int i = 0; i < S_COUNT; i++) fprintf(stderr, " %s=%lu", SITE_ID[i] + 10, s_fired[i]);
    fputc('\n', stderr);
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_team_play(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_team_play_constructor)(void) = register_team_play;
#pragma comment(linker, "/include:register_team_play_constructor")
static void __cdecl register_team_play(void)
#else
static void register_team_play(void) __attribute__((constructor));
static void register_team_play(void)
#endif
{
    static const struct { int site; uint16_t addr; int (*fn)(uint16_t); } R[S_COUNT] = {
        { S_STAMINA, 0xB171, on_stamina }, { S_SPEED, 0x9F9F, on_speed },
        { S_STEP, 0xB333, on_shot_step },  { S_SHOT, 0xB345, on_shot },
        { S_ANY, 0xB358, on_any_shot },
        { S_AI, 0xAB3A, on_ai },           { S_PRESS, 0x8715, on_pressing },
        { S_ZONE, 0x8740, on_zone },       { S_FORM, 0x974A, on_formation },
    };
    for (int i = 0; i < S_COUNT; i++)
        if (!nes_mod_register_function_entry_plugin(SITE_ID[R[i].site], R[i].addr, R[i].fn))
            fprintf(stderr, "kunz: team_play registration failed (%s)\n", SITE_ID[R[i].site]);
}

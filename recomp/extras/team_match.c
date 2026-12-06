/* team_match.c - match-side readers of team data that the registry supplies.
 *
 *   kit         0E:D0A2-D1xx copies two sprite sub-palettes per side through
 *               the pointers in $2B/$2C and $2D/$2E (records at $D032); at
 *               $D0F2 both pointers are set and are recomputed here. The
 *               routine saves $0509 (PHA at $D0D3) and stores it back at
 *               $D0EF: through the policy the saved value is the base team,
 *               so at $D0EF A is given the real id that RAM still holds (the
 *               store changes nothing, as in the game)
 *   short name  06:9258 draws the 3-glyph short name on the score screen at
 *               halftime and after a goal (table $9319)
 *   lineup      06:9DB1 draws, per side, the team-name panel (16 kana tiles
 *               via $29/$2A) and six player names (60 tiles via $2B/$2C) on
 *               the practice/VS lineup screen; at $9DF0 both pointers are set for side $19
 *
 * Both readers fetch through a zero-page pointer, so the registry's bytes are
 * handed over by aiming that pointer at a RAM window (registry.h).
 */
#include "registry.h"
#include "mod_function_hooks.h"
#include "cyc_core.h"
#include "kunz_extras.h"

#include <string.h>

#define KIT_RAM0   0x07E0      /* side 1, 6 bytes */
#define KIT_RAM1   0x07E8      /* side 2, 6 bytes */
#define SHORT_RAM  0x07D8      /* score-screen short name, 3 bytes */
#define TNAME_RAM  0x07C8      /* lineup team-name panel, 16 bytes */
#define ROSTER_RAM 0x0780      /* lineup player names, 60 bytes */

static uint8_t s_kit[2][6];
static uint8_t s_short[3];
static uint8_t s_tname[16];
static uint8_t s_roster[60];

static uint8_t kit_window(uint16_t a)   { return a >= KIT_RAM1 ? s_kit[1][a - KIT_RAM1] : s_kit[0][a - KIT_RAM0]; }
static uint8_t short_window(uint16_t a) { return s_short[a - SHORT_RAM]; }
static uint8_t tname_window(uint16_t a) { return s_tname[a - TNAME_RAM]; }
static uint8_t roster_window(uint16_t a) { return s_roster[a - ROSTER_RAM]; }

/* $9DF0 in 06:9DB1: $29/$2A (team-name panel) and $2B/$2C (player names) were
 * set from the base team, as the policy showed it. A registry team with its
 * own kana gets a copy of the base panels with its own names laid over them
 * (names it does not give stay the base team's). Readers: LDA ($29),Y at
 * $9DFF and LDA ($2B),Y at $9E2E. */
static int on_lineup(uint16_t addr)
{
    (void)addr;
    int side = reg_peek(0x19) & 1;
    reg_reset_picks(side);
    const RegTeam *t = reg_by_id(reg_peek((uint16_t)(0x0508 + side)));
    names_put(NAMES_TEAM + side, 0, 0, 0, NULL, NULL);
    for (int m = 0; m < 16; m++) names_put(NAMES_PLAYER + 16 * side + m, 0, 0, 0, NULL, NULL);
    if (!t) return 0;
    bool any = t->has_kana_name;
    for (int j = 0; j < REG_LINEUP; j++) any |= (t->player[j].own & OWN_KANA) != 0;
    if (!any) return 0;
    uint16_t pn = (uint16_t)(reg_peek(0x29) | reg_peek(0x2A) << 8);
    uint16_t pr = (uint16_t)(reg_peek(0x2B) | reg_peek(0x2C) << 8);
    for (int i = 0; i < 16; i++) s_tname[i] = reg_peek((uint16_t)(pn + i));
    for (int i = 0; i < 60; i++) s_roster[i] = reg_peek((uint16_t)(pr + i));
    if (t->has_kana_name) {
        memcpy(s_tname, t->kana_name[0], REG_KANA_TEAM);
        memcpy(s_tname + 8, t->kana_name[1], REG_KANA_TEAM);
    }
    for (int j = 0; j < REG_LINEUP; j++)
        if (t->player[j].own & OWN_KANA) {
            memcpy(s_roster + 10 * j, t->player[j].kana[0], REG_KANA_PLAYER);
            memcpy(s_roster + 10 * j + 5, t->player[j].kana[1], REG_KANA_PLAYER);
        }
    reg_poke(0x29, TNAME_RAM & 0xFF); reg_poke(0x2A, TNAME_RAM >> 8);
    reg_poke(0x2B, ROSTER_RAM & 0xFF); reg_poke(0x2C, ROSTER_RAM >> 8);
    names_put(NAMES_TEAM + side, side ? 0x94 : 0x85, 8, 2, s_tname, t->display);
    for (int j = 0; j < REG_LINEUP; j++)
        names_put(NAMES_PLAYER + 16 * side + j, (size_t)((side ? 0xD4 : 0xC5) + 64 * j), 5, 2, s_roster + 10 * j, t->player[j].display);
    REG_TRACE("lineup names side %d", side + 1);
    return 0;
}

/* A player's name on the lineup screen: the dakuten row and the kana row. */
static void put_name(const RegTeam *t, int side, int m)
{
    const RegPlayer *p = &t->player[reg_pick(side, m)];
    size_t at = reg_peek(0xDD) & 0x80 ? (size_t)((side ? 0xD4 : 0xC5) + 64 * m)
                                      : (size_t)(m < 5 ? 0xC7 + 64 * m : 0xD3 + 64 * (m - 5));
    for (int row = 0; row < 2 && p->own & OWN_KANA; row++) cyc_mod_ciram_upload(at + 32 * (size_t)row, p->kana[row], REG_KANA_PLAYER);
    names_put(NAMES_PLAYER + 16 * side + m, at, REG_KANA_PLAYER, 2, p->kana[0], p->own & OWN_KANA ? p->display : NULL);
}

/* 06:973B in the tournament's lineup screen, which is a picture with Nekketsu's
 * names: the names of the team that plays it. */
static int on_tour_lineup(uint16_t addr)
{
    (void)addr;
    const RegTeam *t = reg_by_id(reg_peek(0x0508));
    if (!t || reg_peek(0xDD) & 0x80) return 0;
    for (int m = 0; m < REG_LINEUP + reg_peek(0x050A) && m < t->squad; m++) put_name(t, 0, m);
    return 0;
}

/* 06:9954, each frame of the lineup editor, $0519 = side: SELECT, which the editor
 * ignores, puts the next player of the bench in the row under the cursor, unless
 * the row has been given its position already. */
static int on_lineup_edit(uint16_t addr)
{
    (void)addr;
    int side = reg_peek(0x0519) & 1, m = reg_peek((uint16_t)(0x0515 + side)), rows = reg_peek(0x0514) + 1;
    const RegTeam *t = reg_by_id(reg_peek((uint16_t)(0x0508 + side)));
    if (!(reg_peek((uint16_t)(0xD1 + side)) & 0x20) || !t || t->squad <= rows || m >= rows) return 0;
    for (int slot = 6 * side; slot < 6 * side + 6; slot++)
        if (reg_peek((uint16_t)(0x0451 + slot)) == m) return 0;
    reg_bench_in(side, m, rows, t->squad);
    put_name(t, side, m);
    kunz_audio_play(0x39);
    REG_TRACE("lineup side %d row %d: player %d", side + 1, m + 1, reg_pick(side, m) + 1);
    return 0;
}

/* 06:8E5A, a goal for side X: the team's own sound. */
static int on_goal(uint16_t addr)
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    const RegTeam *t = cyc_mod_isolated() ? NULL : reg_side_team(r.x & 1);
    if (t && t->goal_sound[0]) kunz_audio_sound(t->goal_sound, true);
    return 0;
}

/* $D0F2 in the kit loader: both kit pointers are set (from base teams, as the
 * policy showed them). Recompute them from the real ids: a registry team gets
 * its own record, an original team its ROM record, and the clash rule applies
 * only when both sides really are the same team. */
static int on_kit(uint16_t addr)
{
    (void)addr;
    uint8_t id[2] = { reg_peek(0x0508), reg_peek(0x0509) };
    if (!reg_by_id(id[0]) && !reg_by_id(id[1])) return 0;
    for (int s = 0; s < 2; s++) {
        const RegTeam *t = reg_by_id(id[s]);
        uint16_t ptr;
        if (t) {
            memcpy(s_kit[s], (s == 1 && id[0] == id[1]) ? t->clash_kit : t->kit, 6);
            ptr = s ? KIT_RAM1 : KIT_RAM0;
        } else {
            uint8_t k = id[s];
            if (s == 1 && id[0] == id[1]) k = id[1] == 0x0B ? 0x0D : 0x07;   /* the game's clash rule */
            ptr = (uint16_t)(reg_peek((uint16_t)(0xD032 + 2 * k)) | reg_peek((uint16_t)(0xD033 + 2 * k)) << 8);
        }
        reg_poke((uint16_t)(0x2B + 2 * s), (uint8_t)ptr);
        reg_poke((uint16_t)(0x2C + 2 * s), (uint8_t)(ptr >> 8));
    }
    REG_TRACE("kit");
    return 0;
}

/* $D0EF STA $0509 in the kit loader: store back the id RAM holds, not the
 * policy's view of it that LDA $0509 at $D0D0 pushed. Without this a registry
 * team on side 2 became its base team at every kickoff. */
static int on_kit_id(uint16_t addr)
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    r.a = reg_peek(0x0509);
    cyc_mod_set_regs(&r);
    return 0;
}

/* $9277 inside $9258 (score screen, called from $923B): the pointer to the
 * 3-glyph short name was just set to $9319 + 3*id from the base team; aim it
 * at the registry's short name. Its only reader is LDA ($2B),Y at $927B. */
static int on_shortname(uint16_t addr)
{
    (void)addr;
    uint8_t lo = reg_peek(0x29), hi = reg_peek(0x2A);
    int side = (hi == 0x20 && lo == 0xE5) ? 0 : (hi == 0x20 && lo == 0xF2) ? 1 : -1;
    if (side < 0) return 0;
    const RegTeam *t = reg_by_id(reg_peek((uint16_t)(0x0508 + side)));
    uint8_t tiles[27];
    for (int i = 0; t && i < 27; i++) tiles[i] = reg_glyph_tile(t->short_name[i % 9 / 3], i % 3, i / 9);
    names_put(NAMES_SCORE + side, side ? 0xF2 : 0xE5, 9, 3, tiles, t ? t->display : NULL);
    if (!t) return 0;
    memcpy(s_short, t->short_name, 3);
    reg_poke(0x2B, SHORT_RAM & 0xFF); reg_poke(0x2C, SHORT_RAM >> 8);
    REG_TRACE("shortname side %d", side + 1);
    return 0;
}

bool team_match_enable(void)
{
    static bool on;                                    /* once, whatever the number of packs */
    if (on) return true;
    on = true;
    reg_add_window(0xD0F2, 0xD180, KIT_RAM0, KIT_RAM0 + 6, kit_window);
    reg_add_window(0xD0F2, 0xD180, KIT_RAM1, KIT_RAM1 + 6, kit_window);
    reg_add_window(0x927B, 0x927C, SHORT_RAM, SHORT_RAM + 3, short_window);
    reg_add_window(0x9DFF, 0x9E01, TNAME_RAM, TNAME_RAM + 16, tname_window);
    reg_add_window(0x9E2E, 0x9E30, ROSTER_RAM, ROSTER_RAM + 60, roster_window);
    return nes_mod_set_function_hook_enabled("kunz.teams.kit_id", 1) &&
           nes_mod_set_function_hook_enabled("kunz.teams.kit", 1) &&
           nes_mod_set_function_hook_enabled("kunz.teams.shortname", 1) &&
           nes_mod_set_function_hook_enabled("kunz.teams.lineup", 1) &&
           nes_mod_set_function_hook_enabled("kunz.teams.lineup_edit", 1) &&
           nes_mod_set_function_hook_enabled("kunz.teams.tour_lineup", 1) &&
           nes_mod_set_function_hook_enabled("kunz.teams.goal", 1);
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_team_match(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_team_match_constructor)(void) = register_team_match;
#pragma comment(linker, "/include:register_team_match_constructor")
static void __cdecl register_team_match(void)
#else
static void register_team_match(void) __attribute__((constructor));
static void register_team_match(void)
#endif
{
    if (!nes_mod_register_function_entry_plugin("kunz.teams.kit_id", 0xD0EF, on_kit_id) ||
        !nes_mod_register_function_entry_plugin("kunz.teams.kit", 0xD0F2, on_kit) ||
        !nes_mod_register_function_entry_plugin("kunz.teams.shortname", 0x9277, on_shortname) ||
        !nes_mod_register_function_entry_plugin("kunz.teams.lineup", 0x9DF0, on_lineup) ||
        !nes_mod_register_function_entry_plugin("kunz.teams.lineup_edit", 0x9954, on_lineup_edit) ||
        !nes_mod_register_function_entry_plugin("kunz.teams.tour_lineup", 0x973B, on_tour_lineup) ||
        !nes_mod_register_function_entry_plugin("kunz.teams.goal", 0x8E5A, on_goal))
        fprintf(stderr, "kunz: team_match registration failed\n");
}

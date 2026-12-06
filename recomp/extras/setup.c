/* setup.c - choosing content in the game itself, before a practice/VS match.
 *
 * The game's own screens stay as they are. While one of them is up, SELECT (which
 * they do not use) steps through what the loaded packs offer, and a line above the
 * picture names the choice:
 *   team list      06:94B0  rules (content/rules): how the match is scored and ends
 *   ground screen  06:95BE  stadium (content/stadiums); without one, the picked ground
 *   title menu     0F:EBAF  on a tournament row: LEFT/RIGHT the player's team, SELECT
 *                           the tournament
 *   a paused match 0F:E8B2  the next player of the bench, for the one you play with
 * Rules that name a stadium bring it along. The first choice is always the original
 * game's. The line belongs to the presentation, never to the machine's picture.
 */
#include "registry.h"
#include "cyc_core.h"
#include "cyc_overlay.h"
#include "cyc_render.h"
#include "kunz_extras.h"
#include "mod_function_hooks.h"
#include "ground.h"
#include "rules.h"
#include "tournament.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

enum { SELECT = 0x20 };
static char          s_line[2][96];
static unsigned long s_shown;

static bool pressed(void) { return (cyc_cpu_ram()[0xD1] | cyc_cpu_ram()[0xD2]) & SELECT; }

static void show(int line, const char *what, const char *title)
{
    s_line[1][0] = 0;
    snprintf(s_line[line], sizeof s_line[0], "%s: %.*s", what, (int)strcspn(title, ":("), title);     /* the name, not the story */
    s_shown = reg_frame();
}

static int on_teams(uint16_t addr)
{
    (void)addr;
    if (cyc_mod_isolated()) return 0;
    const EngRules *r = kunz_engine_practice_rules();
    if (pressed()) {
        int i = 0;
        while (r && i < eng_rules_count() && eng_rules_at(i++) != r) {}
        r = eng_rules_at(i);                    /* NULL after the last one: the game's */
        kunz_engine_rules(r ? r->key : NULL);
        kunz_audio_play(0x39);                  /* the sound of a cursor */
    }
    show(0, "SELECT = RULES", r ? r->title : "ORIGINAL");
    return 0;
}

static int on_grounds(uint16_t addr)
{
    (void)addr;
    if (cyc_mod_isolated()) return 0;
    const EngStadium *s = kunz_engine_practice_stadium();
    if (pressed()) {
        int i = 0;
        while (s && i < eng_stadium_count() && eng_stadium_at(i++) != s) {}
        s = eng_stadium_at(i);
        kunz_engine_stadium(s ? s->key : NULL);
        kunz_audio_play(0x39);
    }
    show(0, "SELECT = STADIUM", s ? s->title : "LISTED");
    return 0;
}

static int on_title(uint16_t addr)
{
    (void)addr;
    const uint8_t *ram = cyc_cpu_ram();
    if (cyc_mod_isolated() || ram[0x0505] > 1) return 0;                /* practice has its own screens */
    uint8_t keys = ram[0xD1] | ram[0xD2];
    const EngTournament *t = kunz_tournament_now();
    if (keys & SELECT && eng_tournament_at(0)) {
        if (!t || kunz_tour_continued() || !kunz_tour_continue()) {     /* a tournament left half way: from there, after "from the start" */
            int i = 0;
            while (t && eng_tournament_at(i) && eng_tournament_at(i++) != t) {}
            t = eng_tournament_at(i);
            kunz_tournament(t ? t->key : NULL);
        }
        kunz_audio_play(0x39);
    }
    const char *key = kunz_tour_team_key();
    const RegTeam *team = key ? reg_by_key(key) : NULL;
    int round = kunz_tour_continued();
    if (keys & 3 && reg_count() && !round) {
        int n = reg_count() + 1, at = team ? team->id - REG_FIRST_ID + 1 : 0;
        at = (at + (keys & 1 ? 1 : n - 1)) % n;                         /* 0 = Nekketsu */
        team = at ? reg_team(at - 1) : NULL;
        kunz_tour_team(team ? team->key : NULL);
        kunz_audio_play(0x39);
    }
    char name[96];
    if (round) snprintf(name, sizeof name, "ROUND %d, %s", round, t->title);
    show(0, "SELECT", round ? name : t ? t->title : "ORIGINAL TOURNAMENT");
    show(1, "LEFT/RIGHT", team ? team->title : "NEKKETSU");
    return 0;
}

/* A paused match: the one this pad plays with goes to the end of the bench, with the
 * stamina he has left; the first of the bench comes on where he stood, with his. */
static uint8_t s_left[2][REG_PLAYERS];          /* 0: fresh */
void bench_rested(void) { memset(s_left, 0, sizeof s_left); }

static int on_paused(uint16_t addr)
{
    (void)addr;
    const uint8_t *ram = cyc_cpu_ram();
    if (cyc_mod_isolated() || !(ram[0xDE] & 0x80) || kunz_crowd_active()) return 0;
    for (uint8_t x = 0, done = 0; x < 12; x++) {
        int pad = ram[0x0439 + x] & 1, side = x >= 6, rows = REG_LINEUP + (ram[0xDD] & 0x80 ? 0 : ram[0x050A]);
        const RegTeam *t = reg_side_team(side);
        int row = reg_slot_row(ram, t, x);
        if (!(ram[0x0439 + x] & 0x40) || done & 1 << pad || !t || t->squad <= rows || row < 0) continue;
        done |= (uint8_t)(1 << pad);
        if (ram[0xD1 + pad] & SELECT) {
            s_left[side][reg_pick(side, row)] = ram[0x0184 + x] ? ram[0x0184 + x] : 1;
            reg_bench_in(side, row, rows, t->squad);
            int in = reg_pick(side, row);
            uint8_t left = s_left[side][in] ? s_left[side][in] : t->player[in].own & OWN_STAMINA ? t->player[in].stamina : ram[0x0184 + x];
            cyc_mod_poke((uint16_t)(0x0184 + x), left);
            kunz_audio_play(0x39);
            REG_TRACE("change slot %d: player %d on, stamina %02X", x, in + 1, left);
        }
        char who[32];
        snprintf(who, sizeof who, "%d FOR %d", reg_pick(side, rows) + 1, reg_pick(side, row) + 1);
        if (done == 1 << pad) show(0, "SELECT = PLAYER", who);
    }
    return 0;
}

const uint32_t *kunz_setup_present(int *width, int *height)
{
    const uint32_t *pic = kunz_names_present(width, height);
    if (!s_line[0][0] || reg_frame() - s_shown > 2) return pic;
    if (!pic) pic = cyc_render_present(width, height);
    static uint32_t *out;
    static size_t size;
    size_t need = (size_t)*width * (size_t)*height * sizeof *out;
    if (need > size) {
        uint32_t *grown = realloc(out, need);
        if (!grown) return NULL;
        out = grown;
        size = need;
    }
    memcpy(out, pic, need);
    for (int n = 0; n < 2 && s_line[n][0]; n++) {
        char *line = s_line[n];
        if (strlen(line) > 31) line[31] = 0;
        int scale = *height / 240, w = (int)strlen(line) * 8 * scale, x = (*width - w) / 2, top = (10 + 12 * n) * scale;
        for (int y = top; y < top + 14 * scale; y++)
            for (int i = x - 4 * scale; i < x + w + 2 * scale; i++)
                if (i >= 0 && i < *width) out[y * *width + i] = 0xFF000000;
        cyc_overlay_text(out, *width, *height, x, top + 2 * scale, 2 * scale, 0xFFFFFF, line);
    }
    return out;
}

/* Called after each --content: there may be something to choose now. */
bool kunz_setup_enable(void)
{
    return (!eng_rules_count() || nes_mod_set_function_hook_enabled("kunz.setup.teams", 1))
           && ((!eng_tournament_at(0) && !reg_count()) || nes_mod_set_function_hook_enabled("kunz.setup.title", 1))
           && (!reg_count() || nes_mod_set_function_hook_enabled("kunz.setup.paused", 1))
           && (!eng_stadium_count() || nes_mod_set_function_hook_enabled("kunz.setup.grounds", 1));
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_setup(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_setup_constructor)(void) = register_setup;
#pragma comment(linker, "/include:register_setup_constructor")
static void __cdecl register_setup(void)
#else
static void register_setup(void) __attribute__((constructor));
static void register_setup(void)
#endif
{
    if (!nes_mod_register_function_entry_plugin("kunz.setup.teams", 0x94B0, on_teams)
        || !nes_mod_register_function_entry_plugin("kunz.setup.grounds", 0x95BE, on_grounds)
        || !nes_mod_register_function_entry_plugin("kunz.setup.paused", 0xE8B2, on_paused)
        || !nes_mod_register_function_entry_plugin("kunz.setup.title", 0xEBAF, on_title))
        fprintf(stderr, "kunz: setup registration failed\n");
}

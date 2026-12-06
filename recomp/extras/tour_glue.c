/* tour_glue.c - content tournaments in play (engine/tournament.h).
 *
 *   --tournament KEY   tournament mode plays content/tournaments/KEY.tournament
 *
 * The game's tournament flow runs unchanged; where it consumes its round
 * tables the engine gives the content round's value instead:
 *
 *   kunz.tour.vs         0F:E696  STA $0509   VS intro: the round's opponent
 *   kunz.tour.ground     0F:E7C8  STA $0507   period init: the round's ground
 *                                             (a stadium's base; the stadium is
 *                                             made the match's, engine_glue.c)
 *   kunz.tour.opponent   0F:E7CE  STA $0509   period init: the opponent
 *   kunz.tour.music      0F:E85D  TYA         match music (Y)
 *   kunz.tour.roster     0F:E9E7  STA $050A   extra lineup members
 *   kunz.tour.final      0F:E525  BCS         "this was the final": C of CMP last
 *   kunz.tour.half_scene 0F:EC5A  STA $0709   halftime scene and script index
 *   kunz.tour.half_music 0F:ECB4  BNE         final-round halftime music: Z
 *   kunz.tour.password   0F:E584  BEQ         a content tournament takes no
 *   kunz.tour.code       07:A93C  BNE         password and shows none (Z=1);
 *                                             at E584 (the start: E57D has
 *                                             zeroed $050A, and only a password
 *                                             calls E9E1) round 1's roster
 *   kunz.tour.before     0F:E681  the round's own scenes (scenes.c): before the VS
 *   kunz.tour.halftime   0F:EC3F  intro, before the halftime scene,
 *   kunz.tour.result     0F:E9F9  before the result scene of a won match,
 *   kunz.tour.ending     0F:EEBD  and in place of the ending
 *   kunz.tour.script1-4  04:829E 82C6 82D8 82E9  scene scripts index round
 *                                             tables with X: the round's scenes
 *
 * The player's team is Nekketsu (id 00) unless --team, the title menu (setup.c)
 * or the tournament's `team` names a registry team: 0F:E580, after the game has
 * zeroed $0508, puts its id there. Unported readers still see team 00, so the
 * game's scenes and its lineup screen work as they are; the team's players (the
 * first six, then one more for each the game's roster grows by) are its own.
 *
 * KUNZ_TOUR_WATCH=1 (with or without --tournament): at every frame's end,
 * a `watch:` line whenever the state a tournament check reads changes:
 * round $0506, ground $0507, opponent $0509, roster $050A, halftime scene
 * $0709 and script $0446, music id $0720, mode $DD (bit 4, set and cleared
 * by every kick, masked), half $DE bit 5 (second half), score $050B/$050C,
 * clock $050F:$050E and whether a match is on screen ($052E-$0530 = 60 61
 * 62). It reads RAM only, so it observes what the game did, whoever set it.
 *
 * Every hook acts only in tournament mode ($DD bit 7 clear) with a content
 * tournament chosen; otherwise the game runs as it is. A registry opponent
 * is written to $0509 at the hook so the registry's read policy (registry.c:
 * unported readers see the base team) is on before the next instruction
 * reads it.
 */
#include "kunz_extras.h"
#include "registry.h"
#include "cyc_core.h"
#include "cyc_mod.h"
#include "mod_function_hooks.h"
#include "tournament.h"
#include "rules.h"
#include "scene.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const EngTournament *s_tour;
static char s_team[32];           /* the chosen team's key, or "" */
static int  s_state;              /* 0 not bound, 1 bound, -1 failed */
static bool s_trace;
static uint8_t s_opp_id[ENG_TOUR_ROUNDS_MAX];
static uint8_t s_place[ENG_TOUR_ORIGINAL];      /* the game's opponents, in its order */
static unsigned long s_events;

static uint8_t *s_cart;
static size_t   s_cart_len;
static uint8_t rom_byte(void *user, unsigned bank, uint16_t addr)
{
    (void)user;
    size_t o = (size_t)bank * 0x2000u + (addr & 0x1FFFu);
    return o < s_cart_len ? s_cart[o] : 0;
}

static bool bind(void)
{
    if (s_state) return s_state > 0;
    s_state = -1;
    EngTourWindow w;
    s_cart_len = cyc_mod_copy_cart_payload(NULL, 0);
    s_cart = s_cart_len ? malloc(s_cart_len) : NULL;
    bool ok = s_cart && cyc_mod_copy_cart_payload(s_cart, s_cart_len) == s_cart_len && eng_tour_window_original(rom_byte, NULL, &w);
    free(s_cart);
    s_cart = NULL;
    if (!ok) { fprintf(stderr, "tournaments: the round tables are not where expected\n"); return false; }
    eng_tournaments_bind(&w);
    memcpy(s_place, w.opponent, sizeof s_place);
    for (int i = 0; i < s_tour->nrounds; i++) {
        const EngTourRound *r = &s_tour->round[i];
        if (r->opponent_key[0]) {
            const RegTeam *t = reg_by_key(r->opponent_key);
            if (!t) { fprintf(stderr, "tournaments: %s round %d: no team `%s` loaded\n", s_tour->key, i + 1, r->opponent_key); return false; }
            s_opp_id[i] = reg_lend(t);
        } else s_opp_id[i] = r->opponent;
        if (r->stadium_key[0] && kunz_engine_stadium_base(r->stadium_key) == 0xFF) {
            fprintf(stderr, "tournaments: %s round %d: no stadium `%s` loaded\n", s_tour->key, i + 1, r->stadium_key);
            return false;
        }
    }
    s_state = 1;
    return true;
}

/* The content round being played, or NULL outside a content tournament. */
static const EngTourRound *round_now(int *index)
{
    if (!s_tour || cyc_mod_isolated()) return NULL;
    const uint8_t *ram = cyc_cpu_ram();
    if (ram[0x00DD] & 0x80) return NULL;                 /* practice/VS */
    if (!bind()) return NULL;
    int i = ram[0x0506];
    if (i >= s_tour->nrounds) i = s_tour->nrounds - 1;    /* not reached: the final ends it */
    if (index) *index = i;
    return &s_tour->round[i];
}

static void regs_with(void (*fn)(CycModRegs *, void *), void *arg)
{
    CycModRegs r;
    cyc_mod_regs(&r);
    fn(&r, arg);
    cyc_mod_set_regs(&r);
}

static void put_a(CycModRegs *r, void *arg) { r->a = *(uint8_t *)arg; r->p = (uint8_t)((r->p & 0x7D) | (r->a ? 0 : 0x02) | (r->a & 0x80)); }
static void put_x(CycModRegs *r, void *arg) { r->x = *(uint8_t *)arg; }
static void put_y(CycModRegs *r, void *arg) { r->y = *(uint8_t *)arg; }

/* flags of CMP A=v with m */
typedef struct { uint8_t v, m; } Cmp;
static void put_cmp(CycModRegs *r, void *arg)
{
    const Cmp *c = arg;
    EngRegs e = { r->a, r->x, r->y, r->s, r->p };
    eng_cmp(&e, c->v, c->m);
    r->p = e.p;
}
static void put_z(CycModRegs *r, void *arg) { r->p = (uint8_t)(*(int *)arg ? (r->p | 0x02) : (r->p & ~0x02)); }

static void set_opponent(int i, const char *where)
{
    uint8_t id = s_opp_id[i];
    regs_with(put_a, &id);
    cyc_mod_poke(0x0509, id);          /* the STA writes it again; the policy must see it now */
    reg_update_policy();
    if (s_trace) fprintf(stderr, "tour: frame %lu round %d %s opponent %02X\n", reg_frame(), i, where, id);
    s_events++;
}

static int s_continue;                  /* the round to begin with; the title menu sets it */
static int s_saved;                     /* the round last written (progress.c) */

/* The table of a league: the player's team and every opponent, in the file's order. */
static void league_ready(int round)
{
    if (!s_tour->league) return;
    if (!league_on()) {
        uint8_t team[17] = { cyc_cpu_ram()[0x0508] };
        int n = 1;
        for (int i = 0; i < s_tour->nrounds && n < 16; i++)
            if (n == 1 || !memchr(team + 1, s_opp_id[i], (size_t)n - 1)) team[n++] = s_opp_id[i];
        league_begin(s_tour->title, team, n);
        char who[32];
        if (round) progress_load(s_tour->key, s_tour->nrounds, who, true);
    }
    league_at(round);
}

static int on_vs(uint16_t a)
{
    (void)a;
    int i;
    if (!round_now(&i)) return 0;
    league_ready(i);
    if (i && i != s_saved) progress_save(s_tour->key, i, s_team);
    s_saved = i;
    names_round(i < ENG_TOUR_ORIGINAL && s_place[i] == s_opp_id[i] ? 0 : i + 1);
    set_opponent(i, "vs");
    return 0;
}

static int on_opponent(uint16_t a)
{
    (void)a;
    int i;
    if (!round_now(&i)) return 0;
    set_opponent(i, "match");
    return 0;
}

static void set_stadium(const EngTourRound *r) { kunz_engine_round_stadium(r->stadium_key[0] ? r->stadium_key : NULL); }

static int on_ground(uint16_t a)
{
    (void)a;
    int i;
    const EngTourRound *r = round_now(&i);
    if (!r) return 0;
    names_round(0);
    uint8_t g = r->stadium_key[0] ? kunz_engine_stadium_base(r->stadium_key) : r->ground;
    set_stadium(r);
    regs_with(put_a, &g);
    if (s_trace)
        fprintf(stderr, "tour: frame %lu round %d ground %u stadium %s roster %u scenes %u final %s\n", reg_frame(), i, g,
                r->stadium_key[0] ? r->stadium_key : "-", r->roster, r->scenes, i == s_tour->nrounds - 1 ? "yes" : "no");
    s_events++;
    return 0;
}

static int on_music(uint16_t a)
{
    (void)a;
    int i;
    const EngTourRound *r = round_now(&i);
    if (!r) return 0;
    set_stadium(r);                                     /* the game asks for the music before the ground: it may be the stadium's own */
    uint8_t m = r->music;
    regs_with(put_y, &m);
    if (s_trace) fprintf(stderr, "tour: frame %lu round %d music %02X\n", reg_frame(), i, m);
    s_events++;
    return 0;
}

static const RegTeam *own_team(void)
{
    return s_team[0] ? reg_by_key(s_team) : s_tour && s_tour->team_key[0] ? reg_by_key(s_tour->team_key) : NULL;
}

/* Extra lineup rows: no more than the team has players for. */
static uint8_t fit_roster(uint8_t n)
{
    const RegTeam *t = own_team();
    return t && n > t->squad - REG_LINEUP ? (uint8_t)(t->squad - REG_LINEUP) : n;
}

static int on_team(uint16_t a)          /* E580: $0508 and $050A were just zeroed */
{
    (void)a;
    const RegTeam *t = own_team();
    if (cyc_mod_isolated() || cyc_cpu_ram()[0x00DD] & 0x80) return 0;
    reg_reset_picks(0);
    if (!t) return 0;
    cyc_mod_poke(0x0508, reg_lend(t));
    reg_update_policy();
    if (s_trace) fprintf(stderr, "tour: frame %lu team %s\n", reg_frame(), t->key);
    return 0;
}

static int on_roster(uint16_t a)
{
    (void)a;
    int i = cyc_cpu_ram()[0x0506];
    const EngTourRound *r = round_now(&i);
    if (cyc_mod_isolated() || cyc_cpu_ram()[0x00DD] & 0x80 || (!r && !own_team())) return 0;
    CycModRegs now;
    cyc_mod_regs(&now);
    uint8_t n = fit_roster(r ? r->roster : now.a);
    regs_with(put_a, &n);
    if (s_trace) fprintf(stderr, "tour: frame %lu round %d roster %u\n", reg_frame(), i, n);
    s_events++;
    return 0;
}

/* The content's own scenes: a hook returns 1 while one plays. */
static int s_told;                      /* rounds whose `before` was shown */
static int on_before(uint16_t a)
{
    int i;
    const EngTourRound *r = round_now(&i);
    if (!r || !r->before[0] || i < s_told) return 0;
    if (kunz_scene(r->before, a)) return 1;
    s_told = i + 1;
    return 0;
}

static int on_halftime(uint16_t a)
{
    if (!cyc_mod_isolated() && cyc_cpu_ram()[0x00DD] & 0x80) return 1;      /* a practice match with periods (rules.h): no scene */
    const EngTourRound *r = round_now(NULL);
    return r && r->halftime[0] && kunz_scene(r->halftime, a);
}

/* After a league match: its scene if it was won, the table, then the next match,
 * the ending, or the title again. Takes the place of 0F:E9F9, which asks about a retry. */
static int s_step;
static int league_after(const EngTourRound *r, int i, uint16_t a)
{
    const uint8_t *ram = cyc_cpu_ram();
    int us = (ram[0x050B] >> 4) * 10 + (ram[0x050B] & 15), them = (ram[0x050C] >> 4) * 10 + (ram[0x050C] & 15);
    bool last = i == s_tour->nrounds - 1;
    if (s_step == 0) { league_result(s_opp_id[i], us, them); s_step = 1; }
    if (s_step == 1) {
        if (r->after[0] && us > them && kunz_scene(r->after, a)) return 1;
        s_step = 2;
    }
    if (s_step == 2) {
        if (kunz_scene(KUNZ_TABLE, a)) return 1;
        s_step = 3;
    }
    if (s_step == 3 && last && !league_won() && s_tour->lost[0] && kunz_scene(s_tour->lost, a)) return 1;
    s_step = 0;
    uint8_t de = (uint8_t)(ram[0xDE] & ~0x48);
    if (!last) {
        cyc_mod_poke(0x0506, (uint8_t)(i + 1));
        cyc_mod_poke(0x050A, fit_roster(s_tour->round[i + 1].roster));
        de |= 0x08;                                     /* "won": on to the next (0F:E52C) */
    } else if (league_won()) {                          /* the RTS goes to the ending, 0F:E544 */
        CycModRegs now;
        cyc_mod_regs(&now);
        cyc_mod_poke((uint16_t)(0x0100 + (uint8_t)(now.s + 1)), 0x43);
        cyc_mod_poke((uint16_t)(0x0100 + (uint8_t)(now.s + 2)), 0xE5);
    }
    cyc_mod_poke(0xDE, de);
    if (s_trace) fprintf(stderr, "tour: frame %lu league round %d over, %s\n", reg_frame(), i, !last ? "next" : league_won() ? "champion" : "not first");
    if (last) { league_end(); progress_clear(s_tour->key); }
    return 1;
}

static int on_result(uint16_t a)
{
    int i;
    const EngTourRound *r = round_now(&i);
    if (r && s_tour->league) return league_after(r, i, a);
    return r && r->after[0] && cyc_cpu_ram()[0x00DE] & 0x08 && kunz_scene(r->after, a);
}

static int on_ending(uint16_t a)        /* RTS: past the game's own */
{
    if (!round_now(NULL) || !s_tour->ending[0]) return 0;
    kunz_scene(s_tour->ending, a);
    return 1;
}

static int on_final(uint16_t a)
{
    (void)a;
    int i;
    if (!round_now(&i)) return 0;
    Cmp c = { cyc_cpu_ram()[0x0506], (uint8_t)(s_tour->nrounds - 1) };
    if (s_tour->league) c = (Cmp){ 0, 1 };              /* the table decides: league_after */
    regs_with(put_cmp, &c);
    if (c.v >= c.m) progress_clear(s_tour->key);
    if (s_trace) fprintf(stderr, "tour: frame %lu round %d won, final %s\n", reg_frame(), i, c.v >= c.m ? "yes" : "no");
    s_events++;
    return 0;
}

static int on_half_scene(uint16_t a)
{
    (void)a;
    int i;
    const EngTourRound *r = round_now(&i);
    if (!r) return 0;
    uint8_t s = r->scenes;
    regs_with(put_a, &s);
    if (s_trace) fprintf(stderr, "tour: frame %lu round %d halftime scenes %u\n", reg_frame(), i, s);
    s_events++;
    return 0;
}

static int on_half_music(uint16_t a)
{
    (void)a;
    int i;
    if (!round_now(&i)) return 0;
    Cmp c = { cyc_cpu_ram()[0x0506], (uint8_t)(s_tour->nrounds - 1) };
    regs_with(put_cmp, &c);
    return 0;
}

static int on_no_password(uint16_t a)
{
    (void)a;
    if (!round_now(NULL)) return 0;
    int z = 1;
    regs_with(put_z, &z);
    return 0;
}

static int on_start(uint16_t a)
{
    if (!round_now(NULL)) return 0;
    cyc_mod_poke(0x0506, (uint8_t)s_continue);
    cyc_mod_poke(0x050A, fit_roster(s_tour->round[s_continue].roster));
    s_told = s_saved = s_continue;
    league_end();
    s_step = 0;
    if (s_trace) fprintf(stderr, "tour: frame %lu start, round %d, roster %u\n", reg_frame(), s_continue, cyc_cpu_ram()[0x050A]);
    s_continue = 0;
    s_events++;
    return on_no_password(a);
}

static int on_script(uint16_t a)
{
    (void)a;
    const EngTourRound *r = round_now(NULL);
    if (!r) return 0;
    uint8_t s = r->scenes;
    regs_with(put_x, &s);
    return 0;
}

static const char *const HOOKS[] = {
    "kunz.tour.vs", "kunz.tour.ground", "kunz.tour.opponent", "kunz.tour.music", "kunz.tour.roster",
    "kunz.tour.final", "kunz.tour.half_scene", "kunz.tour.half_music", "kunz.tour.password", "kunz.tour.code",
    "kunz.tour.script1", "kunz.tour.script2", "kunz.tour.script3", "kunz.tour.script4",
    "kunz.tour.before", "kunz.tour.halftime", "kunz.tour.result", "kunz.tour.ending",
};

bool kunz_tournaments_dir(const char *dir)
{
    if (eng_tournaments_load_dir(dir) <= 0) { fprintf(stderr, "tournaments: no .tournament files in %s\n", dir); return false; }
    return true;
}

bool kunz_tour_team(const char *key)
{
    if (key && !reg_by_key(key)) { fprintf(stderr, "tournaments: no team `%s` loaded (give --content first)\n", key); return false; }
    snprintf(s_team, sizeof s_team, "%s", key ? key : "");
    return nes_mod_set_function_hook_enabled("kunz.tour.team", 1) && nes_mod_set_function_hook_enabled("kunz.tour.roster", 1);
}

const char *kunz_tour_team_key(void) { return own_team() ? own_team()->key : NULL; }
int kunz_tour_continued(void) { return s_continue ? s_continue + 1 : 0; }

bool kunz_tour_continue(void)
{
    char team[32] = "";
    int round = s_tour ? progress_load(s_tour->key, s_tour->nrounds, team, false) : 0;
    if (!round || (team[0] && !reg_by_key(team))) return false;         /* nothing saved, or his team is not loaded */
    s_continue = round;
    return kunz_tour_team(team[0] ? team : NULL);
}

const EngTournament *kunz_tournament_now(void) { return s_tour; }

/* Every key a loaded tournament names exists. */
bool kunz_tour_references(void)
{
    bool ok = true;
    const EngTournament *t;
    for (int n = 0; (t = eng_tournament_at(n)); n++) {
        if (t->team_key[0] && !reg_by_key(t->team_key)) { fprintf(stderr, "tournaments: %s: no team `%s` loaded\n", t->key, t->team_key); ok = false; }
        if (t->lost[0] && !eng_scene_by_key(t->lost)) { fprintf(stderr, "tournaments: %s: no scene `%s` loaded\n", t->key, t->lost); ok = false; }
        if (t->rules_key[0] && !eng_rules_by_key(t->rules_key)) { fprintf(stderr, "tournaments: %s: no rules `%s` loaded\n", t->key, t->rules_key); ok = false; }
        for (int i = -1; i < t->nrounds; i++) {
            const EngTourRound *r = &t->round[i < 0 ? 0 : i];
            const char *keys[3] = { i < 0 ? t->ending : r->before, i < 0 ? "" : r->halftime, i < 0 ? "" : r->after };
            for (int k = 0; k < 3; k++)
                if (keys[k][0] && !eng_scene_by_key(keys[k])) { fprintf(stderr, "tournaments: %s: no scene `%s` loaded\n", t->key, keys[k]); ok = false; }
        }
    }
    return ok;
}

bool kunz_tournament(const char *key)
{
    s_state = s_continue = 0;
    if (!key) { s_tour = NULL; kunz_engine_round_stadium(NULL); return kunz_engine_tour_rules(NULL); }
    s_tour = eng_tournament_by_key(key);
    if (!s_tour) { fprintf(stderr, "tournaments: no tournament `%s` loaded (give --content first)\n", key); return false; }
    s_trace = getenv("KUNZ_TOUR_TRACE") != NULL;
    if (!kunz_engine_tour_rules(s_tour->rules_key[0] ? s_tour->rules_key : NULL)) return false;
    if (s_tour->team_key[0] && !nes_mod_set_function_hook_enabled("kunz.tour.team", 1)) return false;
    for (unsigned i = 0; i < sizeof(HOOKS) / sizeof(HOOKS[0]); i++)
        if (!nes_mod_set_function_hook_enabled(HOOKS[i], 1)) return false;
    return true;
}

static bool s_watch;
static uint8_t s_seen[16];     /* 13 addresses and the match flag */

void kunz_tour_frame_end(void)
{
    if (!s_watch) return;
    static const uint16_t A[] = { 0x0506, 0x0507, 0x0509, 0x050A, 0x0709, 0x0446, 0x0720, 0x00DD,
                                  0x00DE, 0x050B, 0x050C, 0x050F, 0x050E };
    const uint8_t *ram = cyc_cpu_ram();
    uint8_t now[16];
    for (unsigned i = 0; i < 13; i++) now[i] = ram[A[i]];
    now[7] &= 0xEF;                    /* $DD bit 4 flips at every kick */
    now[8] &= 0x20;
    now[13] = ram[0x052E] == 0x60 && ram[0x052F] == 0x61 && ram[0x0530] == 0x62;
    if (!memcmp(now, s_seen, 14)) return;
    memcpy(s_seen, now, 14);
    fprintf(stderr, "watch: frame %lu round %02X ground %02X opponent %02X roster %02X scene %02X script %02X music %02X "
            "mode %02X half %02X score %02X-%02X clock %X:%02X match %u\n", reg_frame(), now[0], now[1], now[2], now[3],
            now[4], now[5], now[6], now[7], now[8], now[9], now[10], now[11], now[12], now[13]);
}

static void report(void)
{
    if (s_tour && s_trace) fprintf(stderr, "tour: %s, %d rounds, %lu substitutions\n", s_tour->key, s_tour->nrounds, s_events);
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_tour(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_tour_constructor)(void) = register_tour;
#pragma comment(linker, "/include:register_tour_constructor")
static void __cdecl register_tour(void)
#else
static void register_tour(void) __attribute__((constructor));
static void register_tour(void)
#endif
{
    static const struct { const char *id; uint16_t addr; int (*fn)(uint16_t); } R[] = {
        { "kunz.tour.vs", 0xE696, on_vs },
        { "kunz.tour.team", 0xE580, on_team },
        { "kunz.tour.ground", 0xE7C8, on_ground },
        { "kunz.tour.opponent", 0xE7CE, on_opponent },
        { "kunz.tour.music", 0xE85D, on_music },
        { "kunz.tour.roster", 0xE9E7, on_roster },
        { "kunz.tour.final", 0xE525, on_final },
        { "kunz.tour.half_scene", 0xEC5A, on_half_scene },
        { "kunz.tour.half_music", 0xECB4, on_half_music },
        { "kunz.tour.password", 0xE584, on_start },
        { "kunz.tour.code", 0xA93C, on_no_password },
        { "kunz.tour.script1", 0x829E, on_script },
        { "kunz.tour.script2", 0x82C6, on_script },
        { "kunz.tour.script3", 0x82D8, on_script },
        { "kunz.tour.script4", 0x82E9, on_script },
        { "kunz.tour.before", 0xE681, on_before },
        { "kunz.tour.halftime", 0xEC3F, on_halftime },
        { "kunz.tour.result", 0xE9F9, on_result },
        { "kunz.tour.ending", 0xEEBD, on_ending },
    };
    for (unsigned i = 0; i < sizeof(R) / sizeof(R[0]); i++)
        if (!nes_mod_register_function_entry_plugin(R[i].id, R[i].addr, R[i].fn))
            fprintf(stderr, "kunz: tournament registration failed (%s)\n", R[i].id);
    atexit(report);
    s_watch = getenv("KUNZ_TOUR_WATCH") != NULL;
    if (s_watch) memset(s_seen, 0xFF, sizeof s_seen);
}

/* extras.c - Kun-Z's host additions (nesrecomp cyc_host_extras.h).
 *
 * One CycHostExtras for the whole title; each module registers its options
 * and per-frame work here. Every module is inert unless its option is given,
 * so a run without options is the stock machine (tests/regress.py goldens).
 *
 * Modules:
 *   nmi_probe.c    --nmi-log FILE  log the instruction each NMI interrupts
 *   autopilot.c    --autopilot FILE  play pad 1 from RAM, write it as a route (tests)
 *   (all)          --content DIR   DIR/music, DIR/sounds, DIR/shots, DIR/ai, DIR/rules, DIR/tactics, DIR/stadiums, DIR/tournaments,
 *                                  then DIR/teams
 *   overlay.c      --overlay on    frame rate and pacing over the picture (F3)
 *   studio.c       --studio HOW    Kun-Z Studio: `open` its window, or serve its page on port HOW
 *   registry.c     --teams DIR     registry teams from DIR/*.team (registry.h:
 *                                  team_select.c, team_match.c)
 *                  --teams-report  print what each registry team owns/inherits
 *   engine_glue.c  --shots DIR     content special shots from DIR/*.shot (engine/shots.h)
 *                  --ai DIR        content AI profiles from DIR/*.ai (engine/ai_profile.h)
 *                  --tactics DIR   content tactics from DIR/*.tactic (engine/tactics.h)
 *                  --stadiums DIR  content stadiums from DIR/*.stadium (engine/ground.h)
 *                  --stadium KEY   play practice/VS matches on stadium KEY
 *                  --rules KEY     play practice/VS matches by DIR/rules/KEY.rules (engine/rules.h)
 *   tour_glue.c    --tournaments DIR  content tournaments from DIR/*.tournament (engine/tournament.h)
 *                  --tournament KEY   tournament mode plays tournament KEY
 *   scenes.c       --scenes DIR    stories from DIR/*.scene (engine/scene.h)
 *                  --scene KEY     the game starts with scene KEY
 *   audio_glue.c   --music DIR     content songs from DIR/*.song (engine/music.h)
 *                  --sounds DIR    content sounds from DIR/*.sound
 *                  --shadow        run the engine's C ports beside the ROM routines
 *                                  they own and compare every call (engine/)
 */
#include "cyc_host_extras.h"
#include "kunz_extras.h"
#include "moves.h"
#include "kicks.h"
#include "techniques.h"
#include "files.h"

#include <stdio.h>
#include <string.h>

static const CycHostOption OPTIONS[] = {
    { "--nmi-log", true, "write one line per NMI: frame, interrupted PC, S, cycle" },
    { "--autopilot", true, "test driver: play pad 1 from the game's RAM and write it to FILE as a route" },
    { "--content", true, "load a content root: DIR/shots, DIR/ai, DIR/rules, DIR/tactics, DIR/stadiums, then DIR/teams (content/)" },
    { "--stadiums", true, "add the stadiums in DIR/*.stadium (content/stadiums)" },
    { "--stadium", true, "after --content or --stadiums: play practice/VS matches on stadium KEY" },
    { "--music", true, "add the songs in DIR/*.song (content/music)" },
    { "--sounds", true, "add the sounds in DIR/*.sound (content/sounds)" },
    { "--shots", true, "add the special shots in DIR/*.shot (content/shots)" },
    { "--tactics", true, "add the tactics in DIR/*.tactic (content/tactics); before --teams" },
    { "--ai", true, "add the AI profiles in DIR/*.ai (content/ai)" },
    { "--rules", true, "after --content: play practice/VS matches by rules KEY (content/rules)" },
    { "--scenes", true, "add the stories in DIR/*.scene (content/scenes)" },
    { "--scene", true, "after --content: the game starts with scene KEY" },
    { "--tournaments", true, "add the tournaments in DIR/*.tournament (content/tournaments)" },
    { "--tournament", true, "after --content: tournament mode plays tournament KEY" },
    { "--saves", true, "keep tournaments that are left half way in DIR" },
    { "--continue", false, "after --tournament: go on from the round that was saved" },
    { "--team", true, "after --content: in tournament mode the player's team is KEY (content/teams)" },
    { "--teams", true, "add the teams in DIR/*.team to practice/VS mode (content/teams)" },
    { "--teams-report", false, "with --teams: print what each team owns and inherits" },
    { "--sprites", true, "all: no sprite vanishes from a crowded line (default with a window); console: as on the NES" },
    { "--pace", true, "steady: matches keep their average speed and never slow down (default with a window); console: as on the NES" },
    { "--motion", true, "smooth: the picture moves between the game's steps, three frames each; steps: as the game does (default)" },
    { "--view", true, "wide: 16:9, more of the pitch on both sides; 21:9, 32:9; fit: as wide as the window; narrow: as the console (default)" },
    { "--overlay", true, "on: frame rate, game steps and missed frames over the picture (F3 in the window)" },
    { "--studio", true, "open: Kun-Z Studio, the shot laboratory; PORT: only its server (tests)" },
    { "--straight", false, "no menus: the game is at the first match's kick-off at once" },
    { "--tunes-check", false, "build each of the game's tunes again from its items and compare every APU write with the original; then exit" },
    { "--shadow", false, "verify the engine's C ports against the ROM routines on every call" },
    { "--shadow-fuzz", true, "with --shadow: N more comparisons on random inputs per call" },
};

static bool s_report, s_reported;

static void report_once(void)
{
    if (s_report && !s_reported && kunz_teams_count() > 0) {
        kunz_teams_report(stdout);
        s_reported = true;
    }
}

/* The kinds of content in the order they need each other. */
static bool songs(const char *d) { return kunz_audio_tunes(d, true); }
static bool sounds(const char *d) { return kunz_audio_tunes(d, false); }
static bool moves(const char *d) { return eng_moves_load_dir(d) >= 0; }
static bool kicks(const char *d) { return eng_kicks_load_dir(d) >= 0; }
static bool techniques(const char *d) { return eng_techniques_load_dir(d) >= 0 && eng_techniques_references(); }
static bool teams(const char *d) { if (!kunz_teams_open(d)) return false; report_once(); return true; }
static const struct { const char *dir, *ext; bool (*load)(const char *dir); } KINDS[] = {
    { "music", ".song", songs }, { "sounds", ".sound", sounds }, { "shots", ".shot", kunz_engine_shots }, { "moves", ".move", moves },
    { "kicks", ".kick", kicks }, { "techniques", ".technique", techniques }, { "ai", ".ai", kunz_engine_ai }, { "balls", ".ball", kunz_balls_dir },
    { "rules", ".rules", kunz_engine_rules_dir }, { "tactics", ".tactic", kunz_engine_tactics }, { "stadiums", ".stadium", kunz_engine_stadiums },
    { "scenes", ".scene", kunz_scenes_dir }, { "tournaments", ".tournament", kunz_tournaments_dir }, { "teams", ".team", teams },
};
static int s_files;
static void count_file(const char *path) { (void)path; s_files++; }

static bool option(void *ctx, const char *name, const char *value)
{
    (void)ctx;
    if (!strcmp(name, "--nmi-log")) return kunz_nmi_probe_open(value);
    if (!strcmp(name, "--autopilot")) return kunz_autopilot_open(value);
    if (!strcmp(name, "--music")) return kunz_audio_tunes(value, true);
    if (!strcmp(name, "--sounds")) return kunz_audio_tunes(value, false);
    if (!strcmp(name, "--shots")) return kunz_engine_shots(value);
    if (!strcmp(name, "--ai")) return kunz_engine_ai(value);
    if (!strcmp(name, "--tactics")) return kunz_engine_tactics(value);
    if (!strcmp(name, "--stadiums")) return kunz_engine_stadiums(value);
    if (!strcmp(name, "--stadium")) return kunz_engine_stadium(value);
    if (!strcmp(name, "--rules")) return kunz_engine_rules(value);
    if (!strcmp(name, "--scenes")) return kunz_scenes_dir(value);
    if (!strcmp(name, "--scene")) return kunz_scene_preview(value);
    if (!strcmp(name, "--tournaments")) return kunz_tournaments_dir(value);
    if (!strcmp(name, "--tournament")) return kunz_tournament(value);
    if (!strcmp(name, "--saves")) return progress_dir(value);
    if (!strcmp(name, "--continue")) return kunz_tour_continue();
    if (!strcmp(name, "--team")) return kunz_tour_team(value);
    if (!strcmp(name, "--content")) {
        for (size_t i = 0; i < sizeof KINDS / sizeof KINDS[0]; i++) {
            char sub[1024];
            snprintf(sub, sizeof sub, "%s/%s", value, KINDS[i].dir);
            s_files = 0;
            eng_each_file(sub, KINDS[i].ext, count_file);
            if (KINDS[i].load == songs || KINDS[i].load == sounds) eng_each_file(sub, ".tune", count_file);
            if (s_files && !KINDS[i].load(sub)) return false;       /* a folder somebody emptied is no fault */
        }
        return kunz_engine_references() && kunz_scene_references() && kunz_tour_references() && kunz_setup_enable();
    }
    if (!strcmp(name, "--teams")) {
        if (!kunz_teams_open(value)) return false;
        report_once();
        return true;
    }
    if (!strcmp(name, "--teams-report")) { s_report = true; report_once(); return true; }   /* either order */
    if (!strcmp(name, "--sprites")) return kunz_sprites(value);
    if (!strcmp(name, "--pace")) return kunz_pace(value);
    if (!strcmp(name, "--motion")) return kunz_motion(value);
    if (!strcmp(name, "--view")) return kunz_view(value);
    if (!strcmp(name, "--overlay")) return kunz_overlay(value);
    if (!strcmp(name, "--straight")) return kunz_straight();
    if (!strcmp(name, "--studio")) return kunz_studio(value);
    if (!strcmp(name, "--shadow")) return kunz_engine_shadow();
    if (!strcmp(name, "--tunes-check")) return kunz_audio_tunes_check();
    if (!strcmp(name, "--shadow-fuzz")) return kunz_engine_shadow_fuzz(value);
    return false;
}

static void frame_end(void *ctx)
{
    (void)ctx;
    kunz_nmi_probe_frame_end();
    kunz_engine_frame_end();
    kunz_teams_frame_end();
    kunz_tour_frame_end();
    kunz_story_frame_end();
    kunz_audio_frame_end();
    kunz_overlay_frame_end();
    kunz_studio_frame_end();                                        /* last: it may put the machine back */
}

static void frame_begin(void *ctx)
{
    (void)ctx;
    kunz_overlay_frame_begin();
}

static void event(void *ctx, const void *event, int player)
{
    (void)ctx; (void)player;
    kunz_overlay_event(event);
}

static void audio_mix(void *ctx, int16_t *samples, size_t count)
{
    (void)ctx;
    kunz_audio_mix(samples, count);
}

static void state_loaded(void *ctx)
{
    (void)ctx;
    kunz_audio_state_loaded();
    kunz_techniques_state_loaded();
    kunz_scene_state_loaded();
}

static void input(void *ctx, uint8_t buttons[2])
{
    (void)ctx;
    kunz_autopilot_input(buttons);
    kunz_scene_input(buttons);
    kunz_studio_input(buttons);
}

static const uint32_t *present(void *ctx, int *width, int *height)
{
    (void)ctx;
    const uint32_t *scene = kunz_scene_present(width, height);
    if (!scene) scene = kunz_setup_present(width, height);
    return kunz_overlay_present(scene, width, height);              /* NULL: the machine's or the compositor's picture */
}

static const CycHostExtras EXTRAS = {
    .present = present,
    .frame_begin = frame_begin,
    .frame_end = frame_end,
    .event = event,
    .input = input,
    .audio_rate = 48000,
    .audio_mix = audio_mix,
    .state_loaded = state_loaded,
    .options = OPTIONS,
    .option_count = sizeof(OPTIONS) / sizeof(OPTIONS[0]),
    .option = option,
};

const CycHostExtras *cyc_host_extras(void)
{
#ifdef KUNZ_WINDOWED
    static bool once;
    if (!once) { once = true; kunz_sprites("all"); kunz_pace("steady"); }
#endif
    return &EXTRAS;
}

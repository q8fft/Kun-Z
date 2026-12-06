/* kunz_extras.h - modules of recomp/extras (see extras.c). */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "content.h"

bool kunz_nmi_probe_open(const char *path);
void kunz_nmi_probe_frame_end(void);

bool kunz_autopilot_open(const char *path);
void kunz_autopilot_input(uint8_t buttons[2]);
bool kunz_in_match(void);                            /* the pitch is on the screen */

bool kunz_sprites(const char *how);                  /* team_art.c: "all" or "console" */
bool kunz_view(const char *how);                     /* team_art.c: "wide", "fit" or "narrow" */
bool kunz_motion(const char *how);                   /* team_art.c: "smooth" or "steps" */
bool kunz_pace(const char *how);                     /* pace.c: "steady" or "console" */
bool kunz_sprites_all(void);
bool kunz_motion_smooth(void);
bool kunz_pace_steady(void);
bool kunz_overlay(const char *how);                  /* overlay.c: "on" or "off" */
void kunz_overlay_event(const void *event);
void kunz_overlay_frame_begin(void);
void kunz_overlay_frame_end(void);
const uint32_t *kunz_overlay_present(const uint32_t *picture, int *width, int *height);
bool kunz_teams_open(const char *dir);
void kunz_teams_frame_end(void);
void kunz_teams_report(FILE *f);
int  kunz_teams_count(void);

bool kunz_engine_shadow(void);
bool kunz_engine_shadow_fuzz(const char *n);
bool kunz_engine_shots(const char *dir);
const EngContent *kunz_engine_content(void);         /* the original game's data, or NULL */
bool kunz_engine_ai(const char *dir);
bool kunz_engine_rules_dir(const char *dir);
bool kunz_engine_rules(const char *key);             /* practice/VS matches; NULL: the game's */
struct EngRules;
const struct EngRules *kunz_engine_practice_rules(void);
void kunz_shootout_tick(void);
void kunz_crowd_tick(void);
bool kunz_crowd_active(void);
void kunz_crowd_draw(uint32_t *out);                 /* over the pitch, under the game's own players */
bool kunz_shootout_watches(int slot);                /* he only stands there: his turn to move is skipped */
bool kunz_engine_tactics(const char *dir);
bool kunz_engine_stadiums(const char *dir);
bool kunz_engine_references(void);                   /* every tune named by a loaded shot or stadium exists */
bool kunz_engine_stadium(const char *key);           /* practice/VS matches; NULL: the ground picked in the game */
struct EngStadium;
const struct EngStadium *kunz_engine_practice_stadium(void);
struct EngBall;
bool kunz_balls_dir(const char *dir);
const struct EngBall *kunz_match_ball(void);                /* the match's content ball, or NULL */
bool ball_art_load(const struct EngBall *b);
const struct EngStadium *kunz_engine_match_stadium(void);  /* the match's content stadium, or NULL */
bool stadium_art_load(const struct EngStadium *st);
bool kunz_engine_round_stadium(const char *key);     /* NULL: an original ground */
uint8_t kunz_engine_stadium_base(const char *key);   /* 0xFF if not loaded */
bool kunz_engine_tour_rules(const char *key);

bool kunz_audio_shadow(unsigned fuzz);
bool kunz_audio_tunes(const char *dir, bool music);
void kunz_audio_frame_end(void);
int16_t *kunz_audio_hear(const char *path, double seconds, size_t *samples);   /* a song file as the engine plays it (48 kHz, free it), or NULL */
char *kunz_audio_score(const char *path, size_t *size);
int16_t *kunz_audio_hear_part(const char *path, const char *id, unsigned from, unsigned frames, size_t *samples);   /* a tune's items and what playing it does, as JSON (free it) */
bool kunz_audio_tunes_check(void);                       /* --tunes-check */
void kunz_audio_mix(int16_t *samples, size_t count);
void kunz_audio_state_loaded(void);
void kunz_techniques_state_loaded(void);
struct EngTechnique;
const struct EngTechnique *kunz_technique_now(int slot, int *phase, int *tick);   /* what a player is doing, or NULL */
void kunz_audio_sound(const char *key, bool goal);   /* a content sound */
struct EngTune;
bool kunz_recordings_load(void);                     /* recordings.c */
void kunz_recording_start(const struct EngTune *t);
void kunz_recordings_mix(int16_t *out, size_t count, const struct EngTune *song);
void kunz_audio_play(uint8_t id);                    /* the machine plays one of its sound effects */
bool kunz_audio_is_music(uint8_t id);                /* one of the game's own ids is a tune (its header begins $FF) */
const char *kunz_engine_sound_for(uint8_t id);       /* content tune key standing in for an id now, or NULL */
const char *kunz_move_sound(void);                   /* the content sound of the tackle that just hit, or NULL */

bool kunz_studio(const char *how);                   /* studio.c: "open" or a port */
bool kunz_straight(void);                            /* no menus: the first match starts at once */
void kunz_studio_frame_end(void);
void kunz_studio_input(uint8_t buttons[2]);
int  kunz_studio_shot(void);                         /* the shot everybody takes, or -1 */

bool kunz_setup_enable(void);
const uint32_t *kunz_setup_present(int *width, int *height);
const uint32_t *kunz_names_present(int *width, int *height);        /* names.c */
/* Words in any language as large as fits w x h with `pad` free above and below, at most
 * `size` pixels high, as a mask of 0-255. Says where its lines are. */
typedef struct { int top, high; bool rtl; } KunzLines;
KunzLines kunz_text(uint8_t *mask, int w, int h, int pad, int size, bool centre, const char *font, const char *say);

bool kunz_scenes_dir(const char *dir);               /* scenes.c */
bool kunz_scene_references(void);
bool kunz_scene_preview(const char *key);
bool kunz_scene(const char *key, uint16_t back);     /* from a hook at `back`: true while it plays (return 1) */
#define KUNZ_TABLE "league table"                     /* a scene: the table as it stands (league.c) */
void league_begin(const char *title, const uint8_t *team, int n);
void league_at(int round);
bool league_on(void);
void league_end(void);
void league_result(uint8_t opponent, int scored, int conceded);
bool league_won(void);
void league_write(FILE *f);
bool league_read(FILE *f, int round);
void league_draw(uint32_t *out);                     /* 1024 x 960 */
int kunz_scene_on(void);                                /* 1 a story, 2 a league's table */
const char *kunz_scene_song(void);                   /* the content song of the moment, or "" */
const uint32_t *kunz_scene_present(int *width, int *height);
void kunz_scene_input(const uint8_t buttons[2]);
void kunz_scene_state_loaded(void);

bool progress_dir(const char *dir);                  /* tournaments left half way (progress.c) */
void progress_save(const char *key, int round, const char *team);
void progress_clear(const char *key);
int  progress_load(const char *key, int rounds, char team[32], bool table);

bool kunz_tour_continue(void);                       /* the chosen tournament from its saved round */
int  kunz_tour_continued(void);                      /* that round (from 1), or 0 */
bool kunz_tournaments_dir(const char *dir);
bool kunz_tournament(const char *key);               /* NULL: the game's own */
bool kunz_tour_team(const char *key);                /* who the player is in tournaments; NULL: Nekketsu */
const char *kunz_tour_team_key(void);
struct EngTournament;
const struct EngTournament *kunz_tournament_now(void);
bool kunz_tour_references(void);
void kunz_tour_frame_end(void);
void kunz_story_frame_end(void);                       /* KUNZ_STORY_TRACE / KUNZ_STORY_RECORD, story_record.c */
void kunz_engine_frame_end(void);
void shot_lab(const EngContent *c);                  /* KUNZ_SHOT_LAB, shot_lab.c */

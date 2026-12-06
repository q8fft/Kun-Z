/* audio_glue.c - the sound driver port (engine/sound.h) beside the machine.
 *
 * Shadow verification (--shadow): on every call of the driver's request
 * (0A:8026) and update (0A:8196) routines the original runs on a scratch copy
 * of the machine with its APU writes recorded, and the port runs on a copy of
 * RAM; every RAM byte (except the dead stack below S) and every APU write, in
 * order, must match. With --shadow-fuzz N each live call also advances a
 * driver state of the test's own by N steps - updates, and now and then a
 * request of a random id - so every sound of the game is played through.
 *
 * Content audio (--music, --sounds, --content; engine/music.h): a player runs
 * beside the machine. It gets every request and update the game's driver gets
 * and renders through an audio-only 2A03 (cyc_apu_voice.h) that is mixed into
 * the output. The machine keeps playing its own sound and none of its state
 * changes; a channel is muted in the mix only while what it plays has a content
 * stand-in. KUNZ_AUDIO_TRACE=1 prints requests, APU writes and channel masks.
 */
#include "registry.h"
#include "kunz_extras.h"
#include "cyc_core.h"
#include "mod_function_hooks.h"

#include "music.h"
#include "tune.h"
#include "cyc_apu_voice.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BANK_SIZE 0x4000
static uint8_t s_bank[2 * BANK_SIZE];           /* $8000-$FFFF as the driver sees it: PRG bank 5, the fixed bank */

static bool load_bank(void)
{
    static int state;                           /* 0 not tried, 1 loaded, -1 failed */
    if (state) return state > 0;
    size_t n = cyc_mod_copy_cart_payload(NULL, 0);
    uint8_t *cart = n >= 0x20000 ? malloc(n) : NULL;
    bool ok = cart && cyc_mod_copy_cart_payload(cart, n) == n;
    if (ok) {
        memcpy(s_bank, cart + 5 * BANK_SIZE, BANK_SIZE);
        memcpy(s_bank + BANK_SIZE, cart + 7 * BANK_SIZE, BANK_SIZE);
    }
    free(cart);
    state = ok ? 1 : -1;
    return ok;
}
static uint8_t bank_rd(void *user, uint16_t a) { (void)user; return a >= 0x8000 ? s_bank[a - 0x8000] : (uint8_t)(a >> 8); }   /* below: open bus */
static uint8_t game_rd(void *user, uint16_t a) { return load_bank() ? bank_rd(user, a) : 0x80; }      /* the game's own tunes (music.h) */

/* ---- shadow ------------------------------------------------------------------- */

#define MAX_WRITES 256
typedef struct { int n; struct { uint16_t addr; uint8_t v; } w[MAX_WRITES]; } WriteLog;
static WriteLog s_orig_log, s_port_log;

static void log_add(WriteLog *l, uint16_t a, uint8_t v)
{
    if (l->n < MAX_WRITES) { l->w[l->n].addr = a; l->w[l->n].v = v; }
    l->n++;
}
static void orig_apu(uint16_t a, uint8_t v, uint64_t cycle) { (void)cycle; log_add(&s_orig_log, a, v); }
static void port_apu(void *user, uint16_t a, uint8_t v) { (void)user; log_add(&s_port_log, a, v); }

enum { REQUEST, UPDATE };
static const uint16_t ENTRY[2] = { 0x8026, 0x8196 };
static struct { const char *name; unsigned long calls, mismatches, skipped; bool told; } s_stat[2] = {
    { "sound_request 0A:8026", 0, 0, 0, false }, { "sound_update 0A:8196", 0, 0, 0, false },
};
static bool     s_shadow, s_busy, s_control;
static unsigned s_fuzz;
static uint32_t s_seed = 0x9E3779B9u;
static uint32_t next_rand(void) { s_seed ^= s_seed << 13; s_seed ^= s_seed >> 17; s_seed ^= s_seed << 5; return s_seed; }

static bool differ(int which, const char *what, unsigned a, unsigned want, unsigned got)
{
    if (!s_stat[which].told)
        fprintf(stderr, "shadow: %s first mismatch at frame %lu: %s %04X original %02X port %02X\n",
                s_stat[which].name, reg_frame(), what, a, want, got);
    s_stat[which].told = true;
    return true;
}

/* Compare one call on the RAM image `in`; leaves the original's RAM in `out`. */
static void compare(int which, const uint8_t *in, uint8_t *out)
{
    static uint8_t port[0x800];
    CycModRegs r;
    cyc_mod_regs(&r);
    uint8_t sp = r.s;
    s_stat[which].calls++;
    s_orig_log.n = s_port_log.n = 0;
    s_busy = true;
    bool ok = cyc_mod_isolate_begin();
    if (ok) {
        const uint8_t *now = cyc_cpu_ram();
        for (unsigned a = 0; a < 0x800; a++) if (now[a] != in[a]) cyc_mod_poke((uint16_t)a, in[a]);
        ok = cyc_mod_set_apu_write_hook(orig_apu) && cyc_mod_call(ENTRY[which], &r);
        if (ok) memcpy(out, cyc_cpu_ram(), 0x800);
        cyc_mod_isolate_end();
    }
    s_busy = false;
    if (!ok) { s_stat[which].skipped++; return; }

    memcpy(port, in, sizeof port);
    EngSound s = { port, bank_rd, port_apu, NULL, NULL };
    if (which == REQUEST) eng_sound_request(&s);
    else eng_sound_update(&s);
    if (s_control) port[0x0739 + (which == REQUEST ? 0xC5 : 2)] ^= 1;    /* flags $07FE, tempo sum $073B */

    bool bad = false;
    for (unsigned a = 0; a < 0x800 && !bad; a++)
        if (!(a >= 0x100 && a <= 0x100u + sp) && out[a] != port[a]) bad = differ(which, "ram", a, out[a], port[a]);
    if (!bad && s_orig_log.n != s_port_log.n) bad = differ(which, "apu write count", 0, (unsigned)s_orig_log.n, (unsigned)s_port_log.n);
    for (int i = 0; i < s_orig_log.n && i < MAX_WRITES && !bad; i++)
        if (s_orig_log.w[i].addr != s_port_log.w[i].addr || s_orig_log.w[i].v != s_port_log.w[i].v)
            bad = differ(which, "apu write", s_orig_log.w[i].addr, s_orig_log.w[i].v, s_port_log.w[i].v);
    if (bad) s_stat[which].mismatches++;
}

static void shadow(int which)
{
    static uint8_t in[0x800], out[0x800], sim[0x800], next[0x800];
    static bool    sim_started;
    memcpy(in, cyc_cpu_ram(), sizeof in);
    compare(which, in, out);
    if (!s_fuzz) return;
    if (!sim_started) { memcpy(sim, out, sizeof sim); sim_started = true; }
    for (unsigned i = 0; i < s_fuzz; i++) {
        /* The live stack and zero page, the test's own driver state. */
        memcpy(in, cyc_cpu_ram(), sizeof in);
        memcpy(in + 0x720, sim + 0x720, 0xE0);
        memcpy(in, sim, 4);
        int op = UPDATE;
        if (next_rand() % 40 == 0) {
            static const uint8_t CTRL[] = { 0x00, 0x80, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF, 0xFF };
            op = REQUEST;
            in[SND_ID] = next_rand() % 4 ? (uint8_t)(1 + next_rand() % 0x52) : CTRL[next_rand() % 8];
        }
        unsigned long skipped = s_stat[op].skipped;
        compare(op, in, next);
        if (s_stat[op].skipped == skipped) memcpy(sim, next, sizeof sim);
    }
}

/* ---- content audio ---------------------------------------------------------------- */

#define RATE 48000

/* What the voice has still to play: APU writes and audible-channel changes
 * (addr 0), each at a machine cycle. */
typedef struct { uint64_t cycle; uint16_t addr; uint8_t v; } Event;
static Event       s_event[4096];
static unsigned    s_nevent;
static uint64_t    s_voice_cycle, s_frame_cycle;
static uint8_t     s_voice_mask;                /* the mask at s_voice_cycle */
static CycApuVoice *s_voice;
static int16_t     s_fifo[8192];
static unsigned    s_fifo_n;

static EngPlayer   s_player;
static const EngTune *s_goal;                   /* a goal's sound, until the game lets sounds be heard again */
static bool        s_content, s_trace;
static bool        s_covered[4];                /* the machine's effect on channel c has a content stand-in */
static uint8_t     s_mute, s_audible;

static void push(uint16_t addr, uint8_t v)
{
    if (s_nevent == sizeof s_event / sizeof s_event[0]) s_nevent = 0;       /* nobody is listening */
    Event e = { cyc_cycle_count(), addr, v };
    s_event[s_nevent++] = e;
}

static void content_apu(void *user, uint16_t a, uint8_t v)
{
    (void)user;
    if (a < 0x4000 || a > 0x4017 || a == 0x4014 || a == 0x4016) return;
    push(a, v);
    if (s_trace) fprintf(stderr, "audio: frame %lu write %04X %02X\n", reg_frame(), a, v);
}

/* An original id's header; its first byte is $FF for music, else a priority. */
static uint16_t header(uint8_t id) { return (uint16_t)(s_bank[0x0A00 + 2 * (id - 1)] | s_bank[0x0A01 + 2 * (id - 1)] << 8); }
static bool is_music(uint8_t id) { return (bank_rd(NULL, header(id)) & 0x80) != 0; }
#define ORIGINAL_IDS 0x52

static const EngTune *bound(void *user, uint8_t id)
{
    (void)user;
    if (!id || id > ORIGINAL_IDS) return NULL;
    const char *key = kunz_engine_sound_for(id);
    bool music = is_music(id);
    const EngTune *t = key ? eng_tune_by_key(key, music) : NULL;
    if (t) return t;
    for (int i = 0; i < eng_tune_count(); i++) {
        t = eng_tune(i);
        for (int k = 0; t->music == music && k < t->nreplaces; k++) if (t->replaces[k] == id) return t;
    }
    return NULL;
}

/* Which machine channels are silenced and which of the player's are heard. */
static void set_masks(void)
{
    const uint8_t *ram = cyc_cpu_ram();
    bool music = eng_player_has_music(&s_player);
    uint8_t mute = 0, audible = 0;
    for (int c = 0; c < 4; c++) {
        bool effect = ram[SND_TRACK + 4 + c] != 0, own = s_player.ram[SND_TRACK + 4 + c] != 0;
        if (effect ? s_covered[c] : music) mute |= (uint8_t)(1 << c);
        if (own || !effect || s_covered[c]) audible |= (uint8_t)(1 << c);      /* a silent channel stays in: no click when it starts */
    }
    if (mute != s_mute) cyc_mod_set_apu_audio_mute(mute);
    if (audible != s_audible) push(0, audible);
    if (s_trace && (mute != s_mute || audible != s_audible))
        fprintf(stderr, "audio: frame %lu mute %X play %X\n", reg_frame(), mute, audible);
    s_mute = mute;
    s_audible = audible;
}

/* The game asks for `id`: would its driver take a sound effect? */
static bool accepted(uint16_t h, const uint8_t *ram)
{
    uint8_t prio = bank_rd(NULL, h), x;
    for (uint16_t a = (uint16_t)(h + 1); !((x = bank_rd(NULL, a)) & 0x80); a = (uint16_t)(a + 3))
        if (prio < ram[SND_MUSIC + (x & 7)]) return false;
    return true;
}

static void content_request(void)
{
    const uint8_t *ram = cyc_cpu_ram();
    uint8_t id = ram[SND_ID];
    bool music = true;
    const EngTune *t = NULL;
    if (id && id <= ORIGINAL_IDS) {
        uint16_t h = header(id);
        music = is_music(id);
        t = bound(NULL, id);
        if (!music) {
            if (!accepted(h, ram)) return;
            uint8_t x;
            for (uint16_t a = (uint16_t)(h + 1); !((x = bank_rd(NULL, a)) & 0x80); a = (uint16_t)(a + 3)) s_covered[x & 3] = t != NULL;
        }
    }
    if (s_trace) fprintf(stderr, "audio: frame %lu request %02X %s\n", reg_frame(), id, t ? t->key : "-");
    eng_player_request(&s_player, id, music);
    if (s_goal && id == 0xFF) eng_player_sound(&s_player, s_goal);
    if (id == 0xFF || !id) s_goal = NULL;
}

/* Ask the machine's driver for sound effect `id` from a hook. A call of the
 * game's own 0F:FA70 cannot be kept (it switches banks), so the port of the
 * request runs on the driver's RAM. Its one device write, $4015 = 0F, changes
 * nothing while sounds play. */
static void no_apu(void *user, uint16_t a, uint8_t v) { (void)user; (void)a; (void)v; }
bool kunz_audio_is_music(uint8_t id) { return load_bank() && id && id <= ORIGINAL_IDS && is_music(id); }

void kunz_audio_play(uint8_t id)
{
    static uint8_t ram[0x800];
    const uint8_t *live = cyc_cpu_ram();
    if (s_busy || cyc_mod_isolated() || !load_bank() || !id || id > ORIGINAL_IDS || is_music(id)
        || (live[SND_FLAGS] & 0xC0) != 0x80) return;        /* not set up, or paused */
    cyc_mod_poke(SND_ID, id);
    if (s_content) content_request();
    memcpy(ram, live, sizeof ram);
    EngSound s = { ram, bank_rd, no_apu, NULL, NULL };
    eng_sound_request(&s);
    for (unsigned a = 0x720; a < 0x800; a++) if (ram[a] != live[a]) cyc_mod_poke((uint16_t)a, ram[a]);
}

static int on_request(uint16_t addr)
{
    (void)addr;
    if (s_busy || cyc_mod_isolated() || !load_bank()) return 0;
    if (s_shadow) shadow(REQUEST);
    if (s_content) content_request();
    return 0;
}
static int on_update(uint16_t addr)
{
    (void)addr;
    if (s_busy || cyc_mod_isolated() || !load_bank()) return 0;
    if (s_shadow) shadow(UPDATE);
    if (s_content && (cyc_cpu_ram()[SND_FLAGS] & 0x80)) {
        if (s_trace) fprintf(stderr, "audio: frame %lu update%s\n", reg_frame(), s_player.ram[SND_FLAGS] & 0x40 ? " paused" : "");
        eng_player_update(&s_player);
        set_masks();                            /* an effect about to start has its channel */
    }
    return 0;
}
/* KUNZ_AUDIO_SAME=1: the player's tracks against the machine's own driver, every frame: status,
 * stream, durations, notes (and, for music, lengths and tempo; $0794 has four). The music tracks while the
 * player has music; an effect track while the player plays one of the game's own effects on it
 * (`game-XX`). Equal while both play the same original. */
static unsigned long s_same[2][2];              /* music, effects: frames compared, frames that differ */
static void same(void)
{
    static const uint16_t AT[] = { 0x0730, 0x073C, 0x0744, 0x074C, 0x0754, 0x0794 };    /* status, stream lo/hi, duration, note, length */
    const uint8_t *m = cyc_cpu_ram(), *p = s_player.ram;
    for (int kind = 0; kind < 2; kind++) {
        int bad = 0, any = 0;
        if (kind == 0) {
            if (!eng_player_has_music(&s_player)) continue;
            any = 1;
            bad = m[0x0739] != p[0x0739] ? 0x0739 : m[0x073B] != p[0x073B] ? 0x073B : 0;
        }
        for (int x = 4 * kind; x < 4 * kind + 4; x++) {
            if (kind == 1 && !(p[0x0730 + x] && s_player.track[x] && !strncmp(s_player.track[x]->key, "game-", 5))) continue;
            any = 1;
            for (int i = 0; !bad && i < 6 - kind; i++) if (m[AT[i] + x] != p[AT[i] + x]) bad = AT[i] + x;
        }
        if (!any) continue;
        s_same[kind][0]++;
        if (bad && s_same[kind][1]++ < (getenv("KUNZ_AUDIO_SAME")[0] == '2' ? 100000u : 5u))
            fprintf(stderr, "audio: frame %lu %s differs at %04X: machine %02X, player %02X\n",
                    reg_frame(), kind ? "effect" : "music", bad, m[bad], p[bad]);
    }
}

static int on_updated(uint16_t addr)            /* 0A:8204 RTS: effects that ended gave theirs back */
{
    (void)addr;
    if (s_content && !s_busy && !cyc_mod_isolated()) {
        set_masks();
        static int check = -1;
        if (check < 0) check = getenv("KUNZ_AUDIO_SAME") != NULL;
        if (check) same();
    }
    return 0;
}

static void recording_started(void *user, const EngTune *t) { (void)user; kunz_recording_start(t); }

/* A content sound, asked for by an engine event. At a goal the game silences every
 * voice ($FD) and lets them go on ($FF, ending all effects) 11 frames later: notes
 * start then. A recording needs no voice. */
void kunz_audio_sound(const char *key, bool goal)
{
    const EngTune *t = eng_tune_by_key(key, false);
    if (!t || !s_content || s_busy || cyc_mod_isolated() || !load_bank()) return;
    if (s_trace) fprintf(stderr, "audio: frame %lu event %s\n", reg_frame(), t->key);
    if (goal && !t->wave[0]) { s_goal = t; return; }
    eng_player_sound(&s_player, t);
    set_masks();
}

static void restart_player(void)
{
    memset(&s_player, 0, sizeof s_player);
    s_goal = NULL;
    s_player.bound = bound;
    s_player.rom = bank_rd;
    s_player.apu = content_apu;
    s_player.started = recording_started;
    eng_player_request(&s_player, 0x00, true);        /* stop all: sets the driver up */
    memset(s_covered, 0, sizeof s_covered);
}

bool kunz_audio_tunes(const char *dir, bool music)
{
    if (eng_tunes_load_dir(dir, music) <= 0) { fprintf(stderr, "music: no tunes in %s\n", dir); return false; }
    if (!kunz_recordings_load()) return false;
    if (s_content) return true;
    s_trace = getenv("KUNZ_AUDIO_TRACE") != NULL;
    restart_player();
    s_content = true;
    return nes_mod_set_function_hook_enabled("kunz.sound.request", 1)
           && nes_mod_set_function_hook_enabled("kunz.sound.update", 1)
           && nes_mod_set_function_hook_enabled("kunz.sound.updated", 1);
}

/* A savestate was loaded: the player is not in it. Start again from what the
 * machine's driver is playing (the song from its beginning). */
void kunz_audio_state_loaded(void)
{
    if (!s_content || !load_bank()) return;
    const uint8_t *ram = cyc_cpu_ram();
    uint8_t id = ram[SND_MUSIC];
    restart_player();
    if (id && id <= ORIGINAL_IDS && (ram[SND_FLAGS] & 0x02)) eng_player_request(&s_player, id, true);
    if (ram[SND_FLAGS] & 0x40) eng_player_request(&s_player, 0xFD, true);
    set_masks();
}

static bool s_tunes_check;
static void tunes_check(void);
void kunz_audio_frame_end(void)
{
    s_frame_cycle = cyc_cycle_count();
    if (s_tunes_check && load_bank()) tunes_check();
}

/* Run the voice up to the end of the last machine frame. */
static void render(void)
{
    unsigned i = 0;
    if (s_frame_cycle < s_voice_cycle || s_frame_cycle - s_voice_cycle > 600000) s_voice_cycle = s_frame_cycle - 29780;
    while (s_voice_cycle < s_frame_cycle) {
        static CycApuWrite w[512];
        unsigned n = 0;
        uint64_t end = s_frame_cycle;
        if (end - s_voice_cycle > 60000) end = s_voice_cycle + 60000;
        for (; i < s_nevent && n < 512; i++) {
            const Event *e = &s_event[i];
            if (e->cycle >= end) break;
            uint64_t at = e->cycle > s_voice_cycle ? e->cycle - s_voice_cycle : 0;
            if (!e->addr) {                     /* the mask changes here: finish this stretch first */
                if (at) { end = e->cycle; break; }
                s_voice_mask = e->v;
                continue;
            }
            w[n].cycle = (uint32_t)at;
            w[n].addr = e->addr;
            w[n++].value = e->v;
        }
        if (n == 512 && i < s_nevent && s_event[i].cycle < end && s_event[i].cycle > s_voice_cycle) end = s_event[i].cycle;
        if (!cyc_apu_voice_run(s_voice, w, n, (unsigned)(end - s_voice_cycle), s_voice_mask)) break;
        s_voice_cycle = end;
        if (s_fifo_n < 4096) s_fifo_n += (unsigned)cyc_apu_voice_read(s_voice, s_fifo + s_fifo_n, 8192 - s_fifo_n);
    }
    s_voice_cycle = s_frame_cycle;
    memmove(s_event, s_event + i, (s_nevent - i) * sizeof s_event[0]);
    s_nevent -= i;
}

void kunz_audio_mix(int16_t *samples, size_t count)
{
    if (!s_content) return;
    kunz_recordings_mix(samples, count, eng_player_recording(&s_player));
    if (!s_voice) {
        s_voice = cyc_apu_voice_new(RATE, bank_rd, NULL);
        if (!s_voice) return;
        s_fifo_n = 4;                           /* the two samplers differ by a sample now and then */
    }
    if (s_fifo_n < count) render();
    unsigned n = s_fifo_n < count ? s_fifo_n : (unsigned)count;
    for (unsigned i = 0; i < n; i++) {
        int v = samples[i] + s_fifo[i];
        samples[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    memmove(s_fifo, s_fifo + n, (s_fifo_n - n) * sizeof s_fifo[0]);
    s_fifo_n -= n;
}

/* ---- a song by itself, for the studio ------------------------------------------------ */

static struct { EngTune tune; EngPlayer player; CycApuWrite w[512]; size_t n; } s_hear;
static const EngTune *hear_bound(void *user, uint8_t id) { (void)user; (void)id; return &s_hear.tune; }
static void hear_apu(void *user, uint16_t a, uint8_t v)
{
    (void)user;
    if (a < 0x4000 || a > 0x4017 || a == 0x4014 || a == 0x4016 || s_hear.n == 512) return;
    s_hear.w[s_hear.n] = (CycApuWrite){ (uint32_t)(8 * s_hear.n), a, v };
    s_hear.n++;
}

int16_t *kunz_audio_hear(const char *path, double seconds, size_t *samples)
{
    memset(&s_hear, 0, sizeof s_hear);
    size_t want = (size_t)(seconds * RATE), n = 0;
    const EngTune *game = !strncmp(path, "game-", 5) ? eng_tune_by_key(path, true) : NULL;
    if (!game && !strncmp(path, "game-", 5)) game = eng_tune_by_key(path, false);
    if (game && (s_hear.tune = *game, s_hear.tune.changes = NULL, s_hear.tune.data = malloc(game->size))) memcpy(s_hear.tune.data, game->data, game->size);   /* the game's own */
    CycApuVoice *voice = load_bank() && (game ? s_hear.tune.data != NULL : eng_tune_load(path, &s_hear.tune)) ? cyc_apu_voice_new(RATE, bank_rd, NULL) : NULL;
    int16_t *out = voice && !s_hear.tune.wave[0] ? malloc((want + 4096) * sizeof *out) : NULL;
    EngPlayer *p = &s_hear.player;
    p->bound = hear_bound; p->rom = bank_rd; p->apu = hear_apu;
    if (out) eng_player_request(p, 0x00, true);
    for (unsigned frame = 0; out && n < want; frame++) {
        if (frame == 20) { if (s_hear.tune.music) eng_player_request(p, 0x16, true); else eng_player_sound(p, &s_hear.tune); n = 0; }          /* the voices' switch-on click is over */
        eng_player_update(p);
        if (!cyc_apu_voice_run(voice, s_hear.w, s_hear.n, 29780 + (frame & 1), 0x0F)) break;
        s_hear.n = 0;
        n += cyc_apu_voice_read(voice, out + n, want + 4096 - n);
    }
    if (voice) cyc_apu_voice_free(voice);
    eng_tune_free(&s_hear.tune);
    *samples = n < want ? n : want;
    return out;
}

/* ---- a tune piece by piece, for the workshop --------------------------------------------------
 * Frames [from, from + frames) of a tune as /hear plays it. The next piece of the same tune goes on
 * with the same driver and the same voice, so pieces put end to end are the tune played once. A
 * piece that starts elsewhere plays the driver silently up to `from` and gives the voice the
 * registers as they stand there (only the waves' phases are not those of a whole play). */
static struct { char *id; EngTune tune; EngPlayer player; CycApuVoice *voice; unsigned frame; bool priming;
                CycApuWrite w[512]; size_t n; uint8_t reg[0x18]; bool set[0x18]; } s_part;
static const EngTune *part_bound(void *user, uint8_t id) { (void)user; (void)id; return &s_part.tune; }
static void part_apu(void *user, uint16_t a, uint8_t v)
{
    (void)user;
    if (a < 0x4000 || a > 0x4017 || a == 0x4014 || a == 0x4016) return;
    s_part.reg[a - 0x4000] = v, s_part.set[a - 0x4000] = true;
    if (s_part.priming || s_part.n == 512) return;
    s_part.w[s_part.n] = (CycApuWrite){ (uint32_t)(8 * s_part.n), a, v };
    s_part.n++;
}
static void part_drop(void)
{
    if (s_part.voice) cyc_apu_voice_free(s_part.voice);
    eng_tune_free(&s_part.tune);
    free(s_part.id);
    memset(&s_part, 0, sizeof s_part);
}

int16_t *kunz_audio_hear_part(const char *path, const char *id, unsigned from, unsigned frames, size_t *samples)
{
    *samples = 0;
    if (!(s_part.voice && s_part.id && !strcmp(s_part.id, id) && from == s_part.frame)) {
        part_drop();
        const EngTune *game = !strncmp(path, "game-", 5) ? eng_tune_by_key(path, true) : NULL;
        if (!game && !strncmp(path, "game-", 5)) game = eng_tune_by_key(path, false);
        if (game && (s_part.tune = *game, s_part.tune.changes = NULL, s_part.tune.data = malloc(game->size))) memcpy(s_part.tune.data, game->data, game->size);
        bool ok = load_bank() && (game ? s_part.tune.data != NULL : eng_tune_load(path, &s_part.tune)) && !s_part.tune.wave[0];
        if (!ok || !(s_part.voice = cyc_apu_voice_new(RATE, bank_rd, NULL)) || !(s_part.id = _strdup(id))) { part_drop(); return NULL; }
        EngPlayer *p = &s_part.player;
        p->bound = part_bound; p->rom = bank_rd; p->apu = part_apu;
        int16_t sink[4096];
        eng_player_request(p, 0x00, true);
        for (unsigned f = 0; f < 20; f++) {             /* the voices' switch-on click, as /hear */
            eng_player_update(p);
            cyc_apu_voice_run(s_part.voice, s_part.w, s_part.n, 29780 + (f & 1), 0x0F);
            s_part.n = 0;
            while (cyc_apu_voice_read(s_part.voice, sink, 4096) == 4096) {}
        }
        s_part.priming = from > 0;
        if (s_part.tune.music) eng_player_request(p, 0x16, true); else eng_player_sound(p, &s_part.tune);
        for (unsigned f = 0; f < from; f++) eng_player_update(p);
        if (from) {                                     /* the registers as they stand at `from` */
            static const uint8_t ORDER[] = { 0x15, 0, 1, 2, 3, 4, 5, 6, 7, 8, 0x0A, 0x0B, 0x0C, 0x0E, 0x0F, 0x11 };
            s_part.priming = false;
            s_part.n = 0;
            for (unsigned i = 0; i < sizeof ORDER; i++)
                if (s_part.set[ORDER[i]]) s_part.w[s_part.n] = (CycApuWrite){ (uint32_t)(8 * s_part.n), (uint16_t)(0x4000 + ORDER[i]), s_part.reg[ORDER[i]] }, s_part.n++;
        }
        s_part.frame = from;
    }
    size_t room = (size_t)frames * 820 + 4096, n = 0;
    int16_t *out = malloc(room * sizeof *out);
    for (unsigned f = 0; out && f < frames; f++, s_part.frame++) {
        eng_player_update(&s_part.player);
        if (!cyc_apu_voice_run(s_part.voice, s_part.w, s_part.n, 29780 + (s_part.frame & 1), 0x0F)) break;
        s_part.n = 0;
        n += cyc_apu_voice_read(s_part.voice, out + n, room - n);
    }
    *samples = n;
    return out;
}

/* ---- what a tune does, for the studio's workshop ----------------------------------------------
 * The tune's items (tune.h), and the frames of playing it from its start as /hear plays it: every
 * event each track reads (frame, track, item, then its note, length or wait, and volume), what each
 * channel of the chip sounds (volume, period) whenever it changes, and where each track begins
 * again: the first time a track is back at an event in the same state of loops, calls, repeats and
 * transposition. The game's own play from the cartridge; a changed one is built and played. */

typedef struct { char *s; size_t n, cap; } Text;
static void put(Text *b, const char *fmt, ...)
{
    va_list ap;
    for (;;) {
        va_start(ap, fmt);
        int k = vsnprintf(b->s ? b->s + b->n : NULL, b->s ? b->cap - b->n : 0, fmt, ap);
        va_end(ap);
        if (k < 0) return;
        if (b->s && b->n + (size_t)k < b->cap) { b->n += (size_t)k; return; }
        size_t cap = b->cap ? 2 * b->cap + (size_t)k : 65536 + (size_t)k;
        char *more = realloc(b->s, cap);
        if (!more) return;
        b->s = more, b->cap = cap;
    }
}

#define SEEN 65536
static struct {
    EngTune tune; EngPlayer player; Tune *prog; bool game;
    unsigned frame, nev; Text ev;
    uint8_t reg[0x18];
    int from[8], to[8];
    uint64_t *key; uint32_t *when;              /* SEEN slots per track */
} s_score;

static const EngTune *score_bound(void *user, uint8_t id) { (void)user; (void)id; return &s_score.tune; }
static void score_apu(void *user, uint16_t a, uint8_t v) { (void)user; if (a >= 0x4000 && a < 0x4018) s_score.reg[a - 0x4000] = v; }
static void score_read(void *user, uint8_t x, uint16_t a)
{
    (void)user;
    const uint8_t *r = s_score.player.ram;
    char hex[8];
    const char *name = s_score.game ? (snprintf(hex, sizeof hex, "%04X", a), hex) : tune_name_at(s_score.prog, a);
    put(&s_score.ev, "%s[%u,%u,\"%s\",%u,%u,%u]", s_score.nev++ ? "," : "", s_score.frame, x, name ? name : "?",
        r[0x0754 + x], x < 4 ? r[0x0794 + x] : r[0x074C + x], r[0x0764 + x]);
    if (s_score.to[x] >= 0) return;
    uint64_t key = a | (uint64_t)r[0x076C + x] << 16 | (uint64_t)r[0x0774 + x] << 24 | (uint64_t)(r[0x077C + x] | r[0x0784 + x] << 8) << 32
                   | (uint64_t)r[0x078C + x] << 48 | (uint64_t)(x < 4 ? r[0x07AC + x] : 0) << 56;
    key++;                                              /* 0 is an empty slot */
    uint64_t *k = s_score.key + (size_t)x * SEEN;
    uint32_t *w = s_score.when + (size_t)x * SEEN;
    for (uint32_t h = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 48);; h = (h + 1) & (SEEN - 1)) {
        if (!k[h]) { k[h] = key; w[h] = s_score.frame; return; }
        if (k[h] == key) { s_score.from[x] = (int)w[h]; s_score.to[x] = (int)s_score.frame; return; }
    }
}

char *kunz_audio_score(const char *path, size_t *size)
{
    Text j = { 0 };
    char err[256] = "";
    memset(&s_score.tune, 0, sizeof s_score.tune);
    s_score.game = strlen(path) == 7 && !strncmp(path, "game-", 5);
    unsigned id = 0;
    if (!load_bank()) snprintf(err, sizeof err, "no cartridge");
    else if (s_score.game) {
        const EngTune *g = eng_tune_by_key(path, true);
        if (!g) g = eng_tune_by_key(path, false);
        if (g) s_score.tune = *g, s_score.tune.changes = NULL, s_score.tune.data = NULL, sscanf(path + 5, "%2x", &id);
        s_score.prog = g ? tune_open(id, bank_rd, NULL, err, sizeof err) : NULL;
        if (g && (s_score.tune.data = malloc(g->size))) memcpy(s_score.tune.data, g->data, g->size);
    } else if (eng_tune_load(path, &s_score.tune)) s_score.prog = eng_tune_program(&s_score.tune, err, sizeof err);
    else snprintf(err, sizeof err, "the engine does not understand this tune");
    s_score.key = calloc(8 * SEEN, sizeof *s_score.key);
    s_score.when = calloc(8 * SEEN, sizeof *s_score.when);
    if (s_score.prog && s_score.tune.data && s_score.key && s_score.when) {
        if (!s_score.game) {                            /* names of what the player reads: as it was built */
            unsigned n;
            uint8_t *buf = malloc(ENG_TUNE_MAX);
            if (buf && tune_write(s_score.prog, buf, ENG_TUNE_MAX, &n, err, sizeof err)) { free(s_score.tune.data); s_score.tune.data = buf, s_score.tune.size = n; }
            else free(buf);
        }
        bool music = tune_music(s_score.prog);
        char *items = tune_json(s_score.prog);
        put(&j, "{\"key\":\"%s\",\"base\":\"game-%02X\",\"music\":%s,\"items\":%s,\"events\":[", s_score.tune.key,
            s_score.game ? id : s_score.tune.base, music ? "true" : "false", items ? items : "[]");
        free(items);
        EngPlayer *p = &s_score.player;
        memset(p, 0, sizeof *p);
        memset(s_score.reg, 0, sizeof s_score.reg);
        for (int x = 0; x < 8; x++) s_score.from[x] = s_score.to[x] = -1;
        p->bound = score_bound; p->rom = bank_rd; p->apu = score_apu; p->read = score_read;
        s_score.ev = j;
        s_score.frame = s_score.nev = 0;
        eng_player_request(p, 0x00, true);
        if (music) eng_player_request(p, 0x16, true); else eng_player_sound(p, &s_score.tune);
        Text chip = { 0 };
        int last[4][2], cap = music ? 36000 : 1800, nchip = 0;
        memset(last, 0xFF, sizeof last);
        put(&chip, "[");
        for (; (int)s_score.frame < cap; s_score.frame++) {
            eng_player_update(p);
            const uint8_t *r = s_score.reg;
            for (int c = 0; c < 4; c++) {
                int vol = !(r[0x15] >> c & 1) ? 0 : c < 2 ? r[4 * c] & 15 : c == 2 ? (r[8] & 0x7F ? 15 : 0) : r[0x0C] & 15;
                int period = c < 3 ? r[4 * c + 2] | (r[4 * c + 3] & 7) << 8 : r[0x0E] & 0x8F;
                if (vol == last[c][0] && (period == last[c][1] || !vol)) continue;
                put(&chip, "%s[%u,%d,%d,%d]", nchip++ ? "," : "", s_score.frame, c, vol, period);
                last[c][0] = vol, last[c][1] = period;
            }
            bool done = true;                           /* every track is over or has begun again */
            for (int x = music ? 0 : 4; x < (music ? 4 : 8); x++) done = done && (!p->ram[SND_TRACK + x] || s_score.to[x] >= 0);
            if (done) { s_score.frame++; break; }
        }
        j = s_score.ev;
        s_score.ev = (Text){ 0 };
        put(&j, "],\"chip\":%s],\"frames\":%u,\"loop\":[", chip.s ? chip.s : "[", s_score.frame);
        free(chip.s);
        for (int x = 0; x < 8; x++)
            if (s_score.to[x] < 0) put(&j, x ? ",null" : "null");
            else put(&j, x ? ",[%d,%d]" : "[%d,%d]", s_score.from[x], s_score.to[x]);
        put(&j, "]}");
    } else if (!err[0]) snprintf(err, sizeof err, "out of memory");
    tune_close(s_score.prog);
    s_score.prog = NULL;
    eng_tune_free(&s_score.tune);
    free(s_score.key), free(s_score.when);
    s_score.key = NULL, s_score.when = NULL;
    if (!j.s) {                                         /* what is wrong, for the page to say */
        put(&j, "{\"error\":\"");
        for (const char *c = err; *c; c++) put(&j, *c == '"' || *c == '\\' ? "\\%c" : "%c", *c);
        put(&j, "\"}");
    }
    *size = j.n;
    return j.s;
}

/* --tunes-check: every original, built again from its items with no change, plays as the original:
 * every APU write, in order, frame by frame (music 7200 frames, sounds 900). Then exit. */
bool kunz_audio_tunes_check(void)
{
    if (load_bank()) tunes_check();                     /* the cartridge is read before the options: at once */
    return s_tunes_check = true;
}
typedef struct { uint16_t a; uint8_t v; } Write;
static struct { Write *w; size_t n, cap; } s_writes[2];
static int s_side;
static uint8_t *s_built;
static uint8_t check_rd(void *user, uint16_t a) { (void)user; return a >= ENG_TUNE_BASE && s_side ? s_built[a - ENG_TUNE_BASE] : bank_rd(NULL, a); }
static void check_apu(void *user, uint16_t a, uint8_t v)
{
    (void)user;
    if (s_writes[s_side].n == s_writes[s_side].cap) {
        size_t cap = s_writes[s_side].cap ? 2 * s_writes[s_side].cap : 65536;
        Write *more = realloc(s_writes[s_side].w, cap * sizeof *more);
        if (!more) return;
        s_writes[s_side].w = more, s_writes[s_side].cap = cap;
    }
    s_writes[s_side].w[s_writes[s_side].n++] = (Write){ a, v };
}
static void check_play(int side, unsigned id, int frames)
{
    static uint8_t ram[0x800];
    memset(ram, 0, sizeof ram);
    s_side = side;
    s_writes[side].n = 0;
    EngSound s = { ram, check_rd, check_apu, NULL, NULL, NULL };
    ram[SND_ID] = 0;
    eng_sound_request(&s);
    ram[SND_ID] = (uint8_t)id;
    if (side) eng_sound_start(&s, ENG_TUNE_BASE); else eng_sound_request(&s);
    for (int f = 0; f < frames; f++) { eng_sound_update(&s); check_apu(NULL, 0xFFFF, (uint8_t)f); }
}
static void tunes_check(void)
{
    int bad = 0, items = 0;
    int own_all = getenv("KUNZ_TUNES_OWN") ? atoi(getenv("KUNZ_TUNES_OWN")) : 0;     /* tests/tune_check.py --own */
    s_built = malloc(ENG_TUNE_MAX);
    unsigned only = getenv("KUNZ_TUNES_ONLY") ? (unsigned)strtoul(getenv("KUNZ_TUNES_ONLY"), NULL, 16) : 0;
    for (unsigned id = 1; id <= ENG_GAME_TUNES && s_built; id++) {
        if (only && id != only) continue;
        char err[256] = "";
        unsigned size = 0;
        Tune *t = tune_open(id, bank_rd, NULL, err, sizeof err);
        int shared = -1;
        if (t && getenv("KUNZ_TUNES_DUMP")) {          /* what the workshop reads of it, and the plays a pass of each track has */
            char *j = tune_json(t);
            printf("%s\n", j ? j : "");
            free(j);
            for (unsigned x = 0; x < 8; x++) printf("track %u: %d plays\n", x, tune_plays(t, x));
        }
        if (t && own_all) {                             /* every play its own item */
            Text lines = { 0 };
            for (unsigned x = 0, k = 0; x < 8; x++)
                for (int r = 1, plays = tune_plays(t, x); r <= plays; r++)
                    if (own_all == 1 || (int)k + 1 < own_all) put(&lines, "own %u %d p%u\n", x, r, ++k);   /* KUNZ_TUNES_OWN=N: the first N-1 */
            if (lines.s && !tune_change(t, lines.s, err, sizeof err)) { tune_close(t); t = NULL; }
            free(lines.s);
            shared = t ? tune_shared(t) : -1;
        }
        bool ok = t && tune_write(t, s_built, ENG_TUNE_MAX, &size, err, sizeof err) && (own_all != 1 || shared == 0);
        size_t same = 0, n = 0;
        if (ok) {
            int frames = tune_music(t) ? 7200 : 900;
            check_play(0, id, frames);
            check_play(1, id, frames);
            n = s_writes[0].n;
            while (same < n && same < s_writes[1].n && s_writes[0].w[same].a == s_writes[1].w[same].a && s_writes[0].w[same].v == s_writes[1].w[same].v) same++;
            ok = ok && same == n && n == s_writes[1].n && n > 0;
            char *j = tune_json(t);
            for (const char *c = j; c && (c = strstr(c, "\"id\"")); c++) items++;
            free(j);
        }
        printf("tune %02X %s: %s%s (%u bytes, %zu writes", id, t && tune_music(t) ? "song" : "sound", ok ? "same" : "DIFFERENT", err, size, n);
        if (own_all) printf(", %d shared reads left", shared);
        printf(")\n");
        bad += !ok;
        tune_close(t);
    }
    printf("tunes: %d of %d differ; %d items\n", bad, ENG_GAME_TUNES, items);
    fflush(stdout);
    exit(bad || !s_built ? 1 : 0);
}

bool kunz_audio_shadow(unsigned fuzz)
{
    s_fuzz = fuzz;
    s_control = getenv("KUNZ_SHADOW_CONTROL") != NULL;
    s_shadow = true;
    return nes_mod_set_function_hook_enabled("kunz.sound.request", 1)
           && nes_mod_set_function_hook_enabled("kunz.sound.update", 1);
}

static void report(void)
{
    if (getenv("KUNZ_AUDIO_SAME")) fprintf(stderr, "audio: same music %lu frames, %lu differ; same effects %lu frames, %lu differ\n",
                                         s_same[0][0], s_same[0][1], s_same[1][0], s_same[1][1]);
    if (!s_shadow) return;
    for (int i = 0; i < 2; i++)
        fprintf(stderr, "shadow: %s calls %lu mismatches %lu skipped %lu\n",
                s_stat[i].name, s_stat[i].calls, s_stat[i].mismatches, s_stat[i].skipped);
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_audio(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_audio_constructor)(void) = register_audio;
#pragma comment(linker, "/include:register_audio_constructor")
static void __cdecl register_audio(void)
#else
static void register_audio(void) __attribute__((constructor));
static void register_audio(void)
#endif
{
    eng_tunes_rom(game_rd, load_bank);
    static const struct { const char *id; uint16_t addr; int (*fn)(uint16_t); } H[] = {
        { "kunz.sound.request", 0x8026, on_request },
        { "kunz.sound.update", 0x8196, on_update },
        { "kunz.sound.updated", 0x8204, on_updated },
    };
    for (unsigned i = 0; i < sizeof(H) / sizeof(H[0]); i++)
        if (!nes_mod_register_function_entry_plugin(H[i].id, H[i].addr, H[i].fn))
            fprintf(stderr, "kunz: audio registration failed (%s)\n", H[i].id);
    atexit(report);
}

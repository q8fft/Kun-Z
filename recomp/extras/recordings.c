/* recordings.c - recorded audio for content songs and sounds (`wave = file`).
 *
 * The tune itself is silence the sound driver's port plays (engine/music.c), so a
 * recording starts, pauses at a goal, resumes and stops exactly where a tune made of
 * notes would; this module adds the recording to the host's output. WAV and OGG,
 * any rate, mixed down to one channel as the game's sound is.
 */
#include "kunz_extras.h"
#include "music.h"

#define STB_VORBIS_NO_PUSHDATA_API
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "../../third_party/nesrecomp/runner/src/stb_vorbis.c"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE   48000u
#define VOICES 8

typedef struct { int16_t *pcm; size_t n, loop_at; } Rec;
static Rec s_rec[ENG_MAX_TUNES];                /* by tune number */
static size_t s_song_pos;
static struct { const Rec *r; size_t pos; int volume; } s_voice[VOICES];

static uint32_t le(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }

/* A PCM WAV, 8 or 16 bits; *out is malloc'ed, interleaved. */
static int load_wav(const char *path, int *channels, int *rate, short **out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    uint8_t h[24];
    int bits = 0, n = -1;
    *channels = 0;
    if (fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4))
        while (fread(h, 1, 8, f) == 8) {
            uint32_t size = le(h + 4, 4);
            if (!memcmp(h, "fmt ", 4) && size >= 16 && fread(h, 1, 16, f) == 16) {
                if (le(h, 2) != 1 && le(h, 2) != 0xFFFE) break;         /* PCM */
                *channels = (int)le(h + 2, 2);
                *rate = (int)le(h + 4, 4);
                bits = (int)le(h + 14, 2);
                size -= 16;
            } else if (!memcmp(h, "data", 4) && *channels && (bits == 8 || bits == 16) && size < 1u << 30) {
                uint8_t *raw = malloc(size + 1);
                *out = malloc((size_t)size * 2 + 2);
                if (raw && *out) {
                    size = (uint32_t)fread(raw, 1, size, f);
                    n = (int)(size / (uint32_t)(bits / 8 * *channels));
                    for (int i = 0; i < n * *channels; i++) (*out)[i] = (short)(bits == 16 ? (int16_t)le(raw + 2 * i, 2) : (raw[i] - 128) * 256);
                }
                free(raw);
                break;
            }
            fseek(f, (long)(size + (size & 1)), SEEK_CUR);
        }
    fclose(f);
    return n;
}

static bool load(const EngTune *t, Rec *r)
{
    int channels = 0, rate = 0;
    short *in = NULL;
    size_t len = strlen(t->wave);
    bool ogg = len > 4 && (!strcmp(t->wave + len - 4, ".ogg") || !strcmp(t->wave + len - 4, ".OGG"));
    int n = ogg ? stb_vorbis_decode_filename(t->wave, &channels, &rate, &in) : load_wav(t->wave, &channels, &rate, &in);
    if (n <= 0 || channels < 1 || rate < 1000) {
        fprintf(stderr, "music: %s: cannot play %s (a PCM WAV or an OGG)\n", t->key, t->wave);
        free(in);
        return false;
    }
    r->n = (size_t)((double)n * RATE / rate);
    r->pcm = malloc((r->n + 1) * sizeof *r->pcm);
    for (size_t i = 0; r->pcm && i < r->n; i++) {
        double at = (double)i * rate / RATE, mix[2] = { 0, 0 };
        int a = (int)at, b = a + 1 < n ? a + 1 : a;
        for (int c = 0; c < channels; c++) { mix[0] += in[a * channels + c]; mix[1] += in[b * channels + c]; }
        r->pcm[i] = (int16_t)((mix[0] + (mix[1] - mix[0]) * (at - a)) / channels);
    }
    free(in);
    r->loop_at = t->loop ? (size_t)(t->loop_at * RATE) : r->n;
    if (t->loop && r->loop_at >= r->n) r->loop_at = 0;
    return r->pcm != NULL;
}

static Rec *rec_of(const EngTune *t) { return t && t->wave[0] ? &s_rec[t - eng_tune(0)] : NULL; }

bool kunz_recordings_load(void)
{
    for (int i = 0; i < eng_tune_count(); i++)
        if (eng_tune(i)->wave[0] && !s_rec[i].pcm && !load(eng_tune(i), &s_rec[i])) return false;
    return true;
}

/* The player started this tune. */
void kunz_recording_start(const EngTune *t)
{
    const Rec *r = rec_of(t);
    if (!r) return;
    if (t->music) { s_song_pos = 0; return; }
    int v = 0;
    for (int i = 0; i < VOICES; i++) {                  /* a free voice, or the one that has played longest */
        if (!s_voice[i].r) { v = i; break; }
        if (s_voice[i].pos > s_voice[v].pos) v = i;
    }
    s_voice[v].r = r;
    s_voice[v].pos = 0;
    s_voice[v].volume = t->volume;
}

static int16_t add(int16_t a, int b) { b += a; return (int16_t)(b > 32767 ? 32767 : b < -32768 ? -32768 : b); }

/* `song`: the song playing now, or NULL. */
void kunz_recordings_mix(int16_t *out, size_t count, const EngTune *song)
{
    const Rec *r = rec_of(song);
    for (size_t i = 0; r && i < count; i++) {
        if (s_song_pos >= r->n) s_song_pos = r->loop_at;
        if (s_song_pos < r->n) out[i] = add(out[i], r->pcm[s_song_pos++] * song->volume / 100);
    }
    for (int v = 0; v < VOICES; v++)
        for (size_t i = 0; s_voice[v].r && i < count; i++) {
            if (s_voice[v].pos < s_voice[v].r->n) out[i] = add(out[i], s_voice[v].r->pcm[s_voice[v].pos++] * s_voice[v].volume / 100);
            else s_voice[v].r = NULL;
        }
}

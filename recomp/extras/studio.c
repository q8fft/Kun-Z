/* studio.c - Kun-Z Studio's engine side: `--studio open` or `--studio PORT`.
 *
 * The studio is a page (studio/) shown in a window of its own; the picture and the sound in it
 * are this engine's, running the real game. The machine plays a route (--input) to the moment
 * before a special shot, keeps that state, and from there plays the shot on the page again and
 * again. A change on the page reaches the engine as a .shot file's text, so whatever the page
 * can make is also a content file, and the engine alone judges it.
 *
 *   GET  /            the page's files (studio/)
 *   GET  /stream      pictures and sound, as they come: packets of HEAD, ARGB pixels, PCM
 *   GET  /files       every content file there is, as text: path, 0x1F, text, 0x1E
 *   GET  /file        ?path=content/... or mods/...: one of them, or a picture beside it
 *   GET  /rom, /rom2  the player's own cartridge, and the sequel's if he has it: the pages draw with them
 *   POST /rom2        the sequel's, from the settings page
 *   GET  /stay        answered for as long as a page without the engine's picture is open
 *   GET  /looks       the ball in each of its looks: LOOKS pictures of LOOK x LOOK, ARGB
 *   POST /shot        fly this text ("ok SPEED SPRITE" as the game has them, or what is wrong)
 *   POST /hear        ?seconds=N: this song's text as the engine plays it: 48 kHz, 16 bits, one channel;
 *                     &sound=1 a sound's, &tune=1 a .tune's (a game's tune changed), or a game's own key
 *   POST /score       a game's own key or a .tune's text: its items and what playing it does (JSON)
 *   POST /play        ?speed=100&smooth=1: the same shot again; speed 25 is slow motion
 *   POST /save        ?kind=shot&key=K: keep it as mods/local-studio/shots/K.shot (any kind of content);
 *                     &ext=png, json or wav: a picture, a recipe or a recording beside it
 *   POST /remove      ?kind=shot&key=K: out of the game, into mods/local-studio/removed
 *   POST /match       ?tournament=K (the studio's own without it): open the game itself at its first kick-off;
 *                     &continue=1: at the round that was saved; ?game=1: the whole game, from its first screen
 *   GET  /saved       ?tournament=K: that round, or 0
 *   GET  /settings    config.ini and kunz.ini beside the program
 *   POST /settings    "section|key|value" lines into them
 *
 * Only this computer can reach it (127.0.0.1), and only the studio's own page: a request that
 * another site's page makes carries its Origin or another Host and is refused.
 */
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <timeapi.h>
#endif

#include "kunz_extras.h"
#include "registry.h"
#include "cyc_core.h"
#include "cyc_render.h"
#include "cyc_session.h"
#include "cyc_state.h"
#include "mod_function_hooks.h"
#include "shots.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* ---- straight to the match ---------------------------------------------------------- */

static bool s_straight;
bool kunz_straight(void) { return s_straight = true; }

/* Press through the menus at full speed, inside one frame of the window; a story on the way is shown as it is. */
static void skip_menus(void)
{
    int16_t pcm[2048];
    if (kunz_scene_on()) return;
    s_straight = false;
    for (int f = 0, on = 0; f < 20000 && on < 30; f++) {
        if (kunz_scene_on()) { s_straight = true; break; }
        cyc_set_controller(0, on ? 0 : f % 20 < 3 ? 0x10 : f % 20 >= 10 && f % 20 < 13 ? 0x80 : 0);
        cyc_session_frame_begin();
        cyc_run_frame();
        cyc_session_frame_end();
        while (cyc_audio_read(pcm, 2048) > 0) {}
        on = kunz_in_match() ? on + 1 : 0;
    }
    cyc_set_controller(0, 0);
}

#if !defined(_WIN32)
bool kunz_studio(const char *how) { (void)how; fprintf(stderr, "studio: Windows only for now\n"); return false; }
void kunz_studio_frame_end(void) { if (s_straight) skip_menus(); }
void kunz_studio_input(uint8_t buttons[2]) { (void)buttons; }
int  kunz_studio_shot(void) { return -1; }
#else

#pragma comment(lib, "ws2_32")
#pragma comment(lib, "winmm")
#pragma comment(lib, "shell32")

#define HOME "mods/local-studio"
#define FPS 60.0988
enum { SCENE = 1885, RATE = 48000, PCM = 2048, TEXT = 16384, BODY = 32 << 20, MAX_PIXELS = 1024 * 240 };
enum { RING = 32 };                             /* pictures kept for the page; the engine is LEAD ahead of it, */
#define LEAD 0.35                               /* seconds, so that a busy computer does not make it stutter */
enum { LOOKS = ENG_BALL_ANIMS, LOOK = 24 };
enum { LOADING, FLYING, WAITING };

#pragma pack(push, 1)
typedef struct {
    char     magic[4];                          /* "KUNZ" */
    uint16_t width, height;
    uint32_t samples;
    uint8_t  state, percent, goal, flying;      /* flying: the ball is in the special shot */
    uint32_t run;                               /* counts the times a shot was played */
    float    due;                               /* when to show it, in seconds after the run's first picture */
} Head;
#pragma pack(pop)
typedef struct { Head head; int16_t pcm[PCM]; uint32_t pixels[MAX_PIXELS]; } Packet;

static int s_port;
static CRITICAL_SECTION s_lock;
static CONDITION_VARIABLE s_news, s_orders, s_answered;

/* the page's side (under s_lock) */
static Packet  *s_ring;
static unsigned long s_picture, s_run_at;       /* counts pictures; the run's first */
static int      s_watching;
static bool     s_watched;
static ULONGLONG s_left_at;

/* orders for the machine's thread (under s_lock) */
static char s_text[TEXT];                       /* a shot to fly, or "" */
static const char *s_song_is;                   /* "song", "sound" or "tune" */
static bool s_song_score;                       /* /score, not /hear */
static char *s_scored;
static size_t s_scored_n;
static char *s_song;                            /* a song to play, or NULL */
static double s_song_seconds;
static unsigned s_song_from, s_song_frames;     /* a piece of it (the workshop), or 0 frames: all of it */
static int16_t *s_heard;
static size_t s_heard_n;
static bool s_order_shot, s_order_play, s_order_smooth = true;
static char s_answer[256];
static unsigned long s_asked, s_replied;
static int  s_speed = 100;

/* the machine's side */
static int      s_state = LOADING, s_frame, s_t, s_shoots, s_quiet, s_id = -1;
static bool     s_flown, s_goal, s_looking;
static uint32_t s_run;
static uint8_t *s_scene;
static size_t   s_scene_len;
static double   s_due;

int kunz_studio_shot(void) { return s_port ? s_id : -1; }

static double now(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)f.QuadPart;
}

/* ---- the scene ------------------------------------------------------------------- */

/* The player runs at the goal and shoots on the step that gives him his special shot (07: 0D:B392). */
void kunz_studio_input(uint8_t buttons[2])
{
    if (!s_port || s_state == LOADING) return;
    if (!s_shoots && s_t > 2 && cyc_cpu_ram()[0x0180] == 7) s_shoots = s_t;
    buttons[0] = s_shoots && s_t < s_shoots + 6 ? 0x41 : s_t < 90 ? 0x01 : 0;
    buttons[1] = 0;
}

static void again(void)
{
    char err[256];
    if (!cyc_state_load(s_scene, s_scene_len, err, sizeof err)) { fprintf(stderr, "studio: %s\n", err); exit(2); }
    cyc_session_state_loaded();
    s_t = s_shoots = s_quiet = 0;
    s_flown = s_goal = false;
    s_state = FLYING;
    int16_t pcm[2048];
    while (cyc_audio_read(pcm, 2048) > 0) {}                       /* the end of the last run's sound */
    EnterCriticalSection(&s_lock);
    s_run++;
    s_run_at = s_picture;
    LeaveCriticalSection(&s_lock);
    s_due = now();
}

static const char *as_file(const char *text, const char *ext)
{
    static char path[2 * MAX_PATH];
    char dir[MAX_PATH];
    GetTempPathA(sizeof dir, dir);
    snprintf(path, sizeof path, "%skunz-studio-%lu.%s", dir, GetCurrentProcessId(), ext);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(text, 1, strlen(text), f); fclose(f); }
    return path;
}

/* Fly the shot the page sent: the same reader and the same rules as any content file's. */
static void take_shot(const char *text, char *answer, size_t n)
{
    const char *path = as_file(text, "shot");
    const EngShot *s = eng_shot_put(path);
    DeleteFileA(path);
    const EngContent *c = kunz_engine_content();
    if (!s || !c) { snprintf(answer, n, "the engine does not understand this shot"); return; }
    s_id = s->id;
    snprintf(answer, n, "ok %02X %02X", s->base && !s->has_speed ? c->shot_speed[s->base & 0x7F] : s->speed,
             s->base && !s->has_sprite ? s->base & 0x7F : s->sprite);
}

static const uint32_t *shown(int *w, int *h)
{
    const CycHostExtras *x = cyc_session_extras();
    const uint32_t *p = x->present(x->ctx, w, h);
    return p ? p : cyc_render_present(w, h);
}
static uint32_t rgba(uint32_t c) { return 0xFF000000u | (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF); }    /* as the page's canvas wants it */

/* The ball as it looks in each row of the game's table, cut out of the game's own picture. */
static uint32_t s_look[LOOKS][LOOK * LOOK];
static void run(int frames)
{
    for (int i = 0; i < frames; i++) { uint8_t b[2]; kunz_studio_input(b); cyc_set_controller(0, b[0]); cyc_run_frame(); cyc_session_frame_end(); s_t++; }
}
/* Cut the ball out of the picture on show; false while it blinks (only grass there). */
static bool cut(uint32_t *out)
{
    const uint8_t *ram = cyc_cpu_ram();
    int w, h, drawn = 0, x = ram[0x4F] | ram[0x5D] << 8, y = (ram[0x79] | ram[0x87] << 8) + (ram[0xA3] | ram[0xB1] << 8);
    const uint32_t *p = shown(&w, &h);
    int left = (ram[0xD5] | ram[0xD6] << 8) - (w - 256) / 2;
    left = left < 0 ? 0 : left > 1024 - w ? 1024 - w : left;
    int x0 = x - left - LOOK / 2, y0 = 237 - (y - (ram[0xD7] | ram[0xD8] << 8)) - 17;
    for (int k = 0; k < LOOK * LOOK; k++) {
        int px = x0 + k % LOOK, py = y0 + k / LOOK;
        if (px < 0 || px >= w || py < 0 || py >= h) continue;
        uint32_t c = p[py * w + px];
        out[k] = rgba(c);
        drawn += (c >> 8 & 0xFF) < 0x80 || (c & 0xFF) > 0x80 || (c >> 16 & 0xFF) > 0x80;
    }
    return drawn > 24;
}

static void looks(void)
{
    char text[128], answer[64], err[256];
    uint8_t *shot = NULL;
    size_t len = 0;
    s_looking = true;
    again();
    for (int n = 0; n < LOOKS; n++) {
        snprintf(text, sizeof text, "key = studio_now\nsprite = %02X\n[phase 1]\nmove = %s\n", n, n ? "no" : "yes");
        take_shot(text, answer, sizeof answer);
        if (n == 0) {
            while (s_t < 60 && cyc_cpu_ram()[0x0408] != 0x88) run(1);
            run(22);                                               /* clear of whoever shot it, and of the next line */
            if (!cyc_state_save(&shot, &len, err, sizeof err)) break;
            take_shot("key = studio_now\nsprite = 00\n[phase 1]\nmove = no\n", answer, sizeof answer);
        }
        if (!cyc_state_load(shot, len, err, sizeof err)) break;
        run(8);
        for (int tries = 0; !cut(s_look[n]) && tries < 8; tries++) run(3);
    }
    free(shot);
    s_looking = false;
}

static void publish(void)
{
    int w, h;
    const uint32_t *p = shown(&w, &h);
    int16_t pcm[2048];
    size_t n;
    if (w * h > MAX_PIXELS) return;
    uint8_t ball = cyc_cpu_ram()[0x0408] & 0x7F;
    EnterCriticalSection(&s_lock);
    Packet *k = &s_ring[s_picture % RING];
    k->head = (Head){ { 'K', 'U', 'N', 'Z' }, (uint16_t)w, (uint16_t)h, 0, (uint8_t)s_state, (uint8_t)(s_state == LOADING ? s_frame * 100 / SCENE : 100),
                      s_goal, s_state == FLYING && !s_goal && (ball == 8 || ball == 9), s_run, (float)(s_t / FPS * 100 / s_speed) };
    for (int i = 0; i < w * h; i++) k->pixels[i] = rgba(p[i]);
    while ((n = cyc_audio_read(pcm, 2048)) > 0) {
        kunz_audio_mix(pcm, n);
        if (s_state != FLYING || s_speed != 100) continue;         /* no sound of a picture that is not at its own pace */
        for (size_t i = 0; i < n && k->head.samples < PCM; i++) k->pcm[k->head.samples++] = pcm[i];
    }
    s_picture++;
    WakeAllConditionVariable(&s_news);
    LeaveCriticalSection(&s_lock);
}

static void orders(void)
{
    EnterCriticalSection(&s_lock);
    while (s_state == WAITING && !s_order_shot && !s_order_play && !s_song) {
        if (!SleepConditionVariableCS(&s_orders, &s_lock, 1000)
            && s_watched && !s_watching && GetTickCount64() - s_left_at > 10000) exit(0);      /* the page was closed */
    }
    bool shot = s_order_shot, play = s_order_play || shot, smooth = s_order_smooth;
    if (shot) {
        take_shot(s_text, s_answer, sizeof s_answer);
        s_replied = s_asked;
        WakeAllConditionVariable(&s_answered);
    }
    if (s_song) {
        bool game = strlen(s_song) == 7 && !strncmp(s_song, "game-", 5);        /* the game's own, by its key */
        const char *path = game ? s_song : as_file(s_song, s_song_is);
        if (s_song_score) s_scored = kunz_audio_score(path, &s_scored_n);
        else if (s_song_frames) s_heard = kunz_audio_hear_part(path, s_song, s_song_from, s_song_frames, &s_heard_n);
        else s_heard = kunz_audio_hear(path, s_song_seconds, &s_heard_n);
        if (!game) DeleteFileA(path);
        free(s_song);
        s_song = NULL;
        WakeAllConditionVariable(&s_answered);
    }
    if (s_state != LOADING) s_order_play = false;
    s_order_shot = false;
    if (s_watched && !s_watching && GetTickCount64() - s_left_at > 10000) exit(0);
    LeaveCriticalSection(&s_lock);
    if (play && s_state != LOADING) { kunz_motion(smooth ? "smooth" : "steps"); again(); }
}

void kunz_studio_frame_end(void)
{
    if (s_straight) skip_menus();
    if (!s_port || s_looking) return;
    const uint8_t *ram = cyc_cpu_ram();
    if (s_state == LOADING) {
        char err[256];
        if (s_frame == 0) cyc_audio_enable(RATE);
        if (++s_frame < SCENE) { if (s_frame % 60 == 0) { publish(); orders(); } return; }
        if (!cyc_state_save(&s_scene, &s_scene_len, err, sizeof err)) { fprintf(stderr, "studio: %s\n", err); exit(2); }
        kunz_pace("steady");                                       /* as the game in its window */
        looks();
        kunz_motion("smooth");
        again();
        return;
    }
    uint8_t ball = ram[0x0408] & 0x7F;
    s_t++;
    if (ball == 8 || ball == 9) s_flown = true;
    if ((ram[0x0329] & 0x7F) == 4) s_goal = true;
    if (s_goal || (s_flown && ball != 8 && ball != 9)) s_quiet++;
    if (s_quiet > 75 || s_t > 600) s_state = WAITING;              /* the last picture stays */
    publish();
    orders();
    s_due += 1 / FPS * 100 / s_speed;
    if (s_due < now()) s_due = now();
    for (double left; (left = s_due - now() - LEAD) > 0;) Sleep((DWORD)(left * 1000) + 1);
}

/* ---- the page's server ------------------------------------------------------------ */

static bool put(SOCKET c, const void *data, size_t n)
{
    for (const char *p = data; n;) {
        int k = send(c, p, (int)(n > 1 << 20 ? 1 << 20 : n), 0);
        if (k <= 0) return false;
        p += k, n -= (size_t)k;
    }
    return true;
}

static void reply(SOCKET c, const char *status, const char *type, const void *data, size_t n)
{
    char h[256];
    int k = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", status, type, n);
    if (put(c, h, (size_t)k)) put(c, data, n);
}
static void say(SOCKET c, const char *status, const char *text) { reply(c, status, "text/plain; charset=utf-8", text, strlen(text)); }

static char *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f);
    rewind(f);
    char *b = malloc(*n + 1);
    if (b) b[fread(b, 1, *n, f)] = 0;
    fclose(f);
    return b;
}

static void stream(SOCKET c)
{
    static const char H[] = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
    Packet *k = malloc(sizeof *k);
    bool on = k && put(c, H, sizeof H - 1);
    EnterCriticalSection(&s_lock);
    s_watching++, s_watched = true;
    unsigned long next = s_picture ? s_picture - 1 : 0;
    while (on) {
        if (s_picture <= next) SleepConditionVariableCS(&s_news, &s_lock, 1000);
        if (!s_picture) continue;
        bool old = s_picture <= next;                              /* a picture a second at least: it notices a closed page */
        if (old) next = s_picture - 1;
        if (next < s_run_at && s_run_at < s_picture) next = s_run_at;      /* the last run is over */
        if (s_picture - next > RING) next = s_picture - RING;
        const Packet *from = &s_ring[next++ % RING];
        size_t n = (size_t)from->head.width * from->head.height;
        k->head = from->head;
        if (old) k->head.samples = 0;
        memcpy(k->pcm, from->pcm, k->head.samples * 2);
        memcpy(k->pixels, from->pixels, n * 4);
        LeaveCriticalSection(&s_lock);
        on = put(c, &k->head, sizeof k->head) && put(c, k->pixels, n * 4) && put(c, k->pcm, k->head.samples * 2);
        EnterCriticalSection(&s_lock);
    }
    s_watching--;
    s_left_at = GetTickCount64();
    LeaveCriticalSection(&s_lock);
    free(k);
}

typedef struct { char *text; size_t n; } Text;
static void add_text(Text *t, const char *s, size_t n)
{
    char *b = realloc(t->text, t->n + n + 1);
    if (!b) return;
    memcpy(b + t->n, s, n);
    t->text = b, t->n += n, b[t->n] = 0;
}

static void add_files(Text *t, const char *dir, const char *ext)
{
    char path[MAX_PATH];
    WIN32_FIND_DATAA fd;
    snprintf(path, sizeof path, "%s/*%s", dir, ext);
    HANDLE h = FindFirstFileA(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        size_t n;
        snprintf(path, sizeof path, "%s/%s", dir, fd.cFileName);
        char *b = read_file(path, &n);
        if (!b) continue;
        add_text(t, path, strlen(path)), add_text(t, "\x1F", 1), add_text(t, b, n), add_text(t, "\x1E", 1);
        free(b);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static const char *const KIND[][2] = { { "shot", "shots" }, { "team", "teams" }, { "stadium", "stadiums" }, { "rules", "rules" }, { "tournament", "tournaments" },
                                       { "ball", "balls" }, { "ai", "ai" }, { "tactic", "tactics" }, { "song", "music" }, { "sound", "sounds" }, { "scene", "scenes" } };
enum { KINDS = sizeof KIND / sizeof KIND[0] };

static void add_pack(Text *t, const char *pack)
{
    char dir[MAX_PATH], ext[16];
    for (int i = 0; i < KINDS; i++) {
        snprintf(dir, sizeof dir, "%s/%s", pack, KIND[i][1]), snprintf(ext, sizeof ext, ".%s", KIND[i][0]);
        add_files(t, dir, ext);
        add_files(t, dir, ".json");
        if (!strcmp(KIND[i][0], "song") || !strcmp(KIND[i][0], "sound")) add_files(t, dir, ".tune");
    }
}

static void files(SOCKET c)
{
    Text t = { 0 };
    WIN32_FIND_DATAA fd;
    add_files(&t, "studio/originals", ".shot");
    add_pack(&t, "content");
    HANDLE h = FindFirstFileA("mods/*", &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            char dir[MAX_PATH];
            snprintf(dir, sizeof dir, "mods/%s", fd.cFileName);
            if (fd.cFileName[0] != '.') add_pack(&t, dir);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    reply(c, "200 OK", "text/plain; charset=utf-8", t.text ? t.text : "", t.n);
    free(t.text);
}

static void send_file(SOCKET c, const char *path)
{
    size_t n;
    char *b = path ? read_file(path, &n) : NULL;
    if (b) reply(c, "200 OK", "application/octet-stream", b, n); else say(c, "404 Not Found", "");
    free(b);
}

static void content_file(SOCKET c, const char *query)
{
    const char *path = strncmp(query, "path=", 5) ? "" : query + 5;
    bool ok = !strncmp(path, "content/", 8) || !strncmp(path, "mods/", 5);
    for (const char *p = path; *p; p++) ok = ok && (isalnum((unsigned char)*p) || strchr("-_/", *p) || (*p == '.' && p[1] != '.'));
    send_file(c, ok ? path : NULL);
}

/* The official sequel's cartridge, if the player put one in a folder of its own beside the game. */
static void second_rom(SOCKET c)
{
    char path[MAX_PATH] = "";
    WIN32_FIND_DATAA d, f;
    HANDLE h = FindFirstFileA("Kunio-kun*", &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            snprintf(path, sizeof path, "%s/*.nes", d.cFileName);
            HANDLE g = FindFirstFileA(path, &f);
            path[0] = 0;
            if (g != INVALID_HANDLE_VALUE) { snprintf(path, sizeof path, "%s/%s", d.cFileName, f.cFileName); FindClose(g); }
        } while (!path[0] && FindNextFileA(h, &d));
        FindClose(h);
    }
    send_file(c, path[0] ? path : NULL);
}

/* "kind=K&key=N": the folder and the file's name without its ending. */
static const char *const *named(const char *query, char *key)
{
    char kind[16];
    if (sscanf(query, "kind=%15[a-z]&key=%31[a-z0-9_]", kind, key) == 2)
        for (int i = 0; i < KINDS; i++) if (!strcmp(KIND[i][0], kind)) return KIND[i];
    return NULL;
}

static void write_file(SOCKET c, const char *path, const char *body, size_t n)
{
    char tmp[MAX_PATH + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    bool ok = f && fwrite(body, 1, n, f) == n;
    if (f) ok = fclose(f) == 0 && ok;
    ok = ok && MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);  /* a full disk never eats the shot that was there */
    say(c, ok ? "200 OK" : "500 Error", ok ? "ok" : "it could not be written");
}

static void save(SOCKET c, const char *query, const char *body, size_t n)
{
    char key[32], path[MAX_PATH];
    const char *const *k = named(query, key);
    if (!k) { say(c, "400 Bad Request", "no name"); return; }
    const char *ext = strstr(query, "&ext=png") ? "png" : strstr(query, "&ext=json") ? "json" : strstr(query, "&ext=wav") ? "wav"
                    : strstr(query, "&ext=tune") ? "tune" : k[0];
    snprintf(path, sizeof path, HOME "/%s", k[1]);
    CreateDirectoryA("mods", NULL), CreateDirectoryA(HOME, NULL), CreateDirectoryA(path, NULL);
    snprintf(path, sizeof path, HOME "/%s/%s.%s", k[1], key, ext);
    write_file(c, path, body, n);
}

/* Nothing made by hand is destroyed: the file moves out of the game's sight. */
static void take_away(SOCKET c, const char *query)
{
    char key[32], from[MAX_PATH], to[MAX_PATH];
    const char *const *k = named(query, key);
    if (!k) { say(c, "400 Bad Request", "no name"); return; }
    CreateDirectoryA(HOME "/removed", NULL);
    bool ok = false;
    for (int i = 0; i < 3; i++) {
        const char *ext = i == 2 ? "tune" : i ? "json" : k[0];
        snprintf(from, sizeof from, HOME "/%s/%s.%s", k[1], key, ext);
        snprintf(to, sizeof to, HOME "/removed/%s.%s", key, ext);
        ok |= MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0;
    }
    say(c, ok ? "200 OK" : "404 Not Found", ok ? "ok" : "");
}

/* The window's settings (config.ini, cyc_settings.h) and the studio's own (kunz.ini, section Kun-Z). */
static const char *settings_file(bool own)
{
    static char path[2][MAX_PATH];
    GetModuleFileNameA(NULL, path[own], MAX_PATH - 16);
    strcpy(strrchr(path[own], '\\') + 1, own ? "kunz.ini" : "config.ini");
    return path[own];
}
static void setting(const char *key, const char *usual, char v[16])
{
    GetPrivateProfileStringA("Kun-Z", key, usual, v, 16, settings_file(true));
    for (const char *p = v; *p; p++) if (!isalnum((unsigned char)*p) && *p != ':') { strcpy(v, usual); return; }
}
static void settings(SOCKET c, char *body)
{
    Text t = { 0 };
    bool ok = true;
    for (char *l = strtok(body, "\r\n"); l; l = strtok(NULL, "\r\n")) {
        char *key = strchr(l, '|'), *value = key ? strchr(key + 1, '|') : NULL;
        if (!value) continue;
        *key++ = 0, *value++ = 0;
        ok = WritePrivateProfileStringA(l, key, value, settings_file(!strcmp(l, "Kun-Z"))) && ok;
    }
    for (int own = 0; own < 2; own++) {
        size_t n;
        char *b = read_file(settings_file(own), &n);
        if (b) add_text(&t, b, n), add_text(&t, "\n", 1);
        free(b);
    }
    reply(c, ok ? "200 OK" : "500 Error", "text/plain; charset=utf-8", t.text ? t.text : "", t.n);
    free(t.text);
}

/* The same program once more, as the game in its window. */
static void match(SOCKET c, const char *query)
{
    char exe[MAX_PATH], line[8192], key[32] = "studio";
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    WIN32_FIND_DATAA fd;
    sscanf(query, "tournament=%31[a-z0-9_]", key);
    GetModuleFileNameA(NULL, exe, sizeof exe);
    int n = snprintf(line, sizeof line, "\"%s\" \"%s\" --content content", exe, __argv[1]);
    HANDLE h = FindFirstFileA("mods/*", &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do if (fd.cFileName[0] != '.' && fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY && n < 7000) n += snprintf(line + n, sizeof line - n, " --content \"mods/%s\"", fd.cFileName);
        while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    char view[16], motion[16];
    setting("View", "wide", view), setting("Motion", "smooth", motion);
    n += snprintf(line + n, sizeof line - n, " --view %s --motion %s", view, motion);
    if (!strstr(query, "game=1")) snprintf(line + n, sizeof line - n, " --tournament %s%s --straight", key, strstr(query, "continue=1") ? " --continue" : "");
    bool ok = CreateProcessA(exe, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    if (ok) CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    say(c, ok ? "200 OK" : "500 Error", ok ? "ok" : "the game did not start");
}

static void fly(SOCKET c, const char *body)
{
    char answer[256];
    EnterCriticalSection(&s_lock);
    snprintf(s_text, sizeof s_text, "%s", body);
    s_order_shot = true;
    unsigned long mine = ++s_asked;
    WakeAllConditionVariable(&s_orders);
    while (s_replied < mine && SleepConditionVariableCS(&s_answered, &s_lock, 5000)) {}
    snprintf(answer, sizeof answer, "%s", s_replied >= mine ? s_answer : "the engine does not answer");
    LeaveCriticalSection(&s_lock);
    say(c, "200 OK", answer);
}

static void hear(SOCKET c, const char *query, const char *text)
{
    double seconds = 0;
    sscanf(query, "seconds=%lf", &seconds);
    EnterCriticalSection(&s_lock);
    while (s_song) SleepConditionVariableCS(&s_answered, &s_lock, 1000);
    s_song = _strdup(text);
    s_song_score = false;
    s_song_is = strstr(query, "&sound=1") ? "sound" : strstr(query, "&tune=1") ? "tune" : "song";
    s_song_seconds = seconds > 0 && seconds < 600 ? seconds : 1;
    const char *from = strstr(query, "&from="), *frames = strstr(query, "&frames=");
    s_song_from = from ? (unsigned)strtoul(from + 6, NULL, 10) : 0;
    s_song_frames = frames ? (unsigned)strtoul(frames + 8, NULL, 10) : 0;
    if (s_song_from > 600000 || s_song_frames > 3600) s_song_from = 0, s_song_frames = 1;
    s_heard = NULL;
    WakeAllConditionVariable(&s_orders);
    while (s_song) SleepConditionVariableCS(&s_answered, &s_lock, 1000);
    int16_t *pcm = s_heard;
    size_t n = s_heard_n;
    s_heard = NULL;
    LeaveCriticalSection(&s_lock);
    if (pcm) reply(c, "200 OK", "application/octet-stream", pcm, n * sizeof *pcm); else say(c, "400 Bad Request", "the engine does not understand this song");
    free(pcm);
}

static void score(SOCKET c, const char *text)
{
    EnterCriticalSection(&s_lock);
    while (s_song) SleepConditionVariableCS(&s_answered, &s_lock, 1000);
    s_song = _strdup(text);
    s_song_score = true;
    s_song_is = "tune";
    s_scored = NULL;
    WakeAllConditionVariable(&s_orders);
    while (s_song) SleepConditionVariableCS(&s_answered, &s_lock, 1000);
    char *json = s_scored;
    size_t n = s_scored_n;
    s_scored = NULL;
    LeaveCriticalSection(&s_lock);
    if (json) reply(c, "200 OK", "application/json; charset=utf-8", json, n); else say(c, "500 Error", "the engine did not answer");
    free(json);
}

static void saved(SOCKET c, const char *query)
{
    char key[32] = "", team[32], text[16];
    sscanf(query, "tournament=%31[a-z0-9_]", key);
    int round = key[0] ? progress_load(key, 64, team, false) : 0;
    snprintf(text, sizeof text, "%d", round ? round + 1 : 0);
    say(c, "200 OK", text);
}

/* A page that shows none of the engine's pictures is open too. */
static void stay(SOCKET c)
{
    static const char H[] = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n \n";
    char x;
    EnterCriticalSection(&s_lock);
    s_watching++, s_watched = true;
    LeaveCriticalSection(&s_lock);
    put(c, H, sizeof H - 1);
    while (recv(c, &x, 1, 0) > 0) {}
    EnterCriticalSection(&s_lock);
    s_watching--;
    s_left_at = GetTickCount64();
    LeaveCriticalSection(&s_lock);
}

static void page(SOCKET c, const char *path)
{
    static const char *const TYPE[][2] = { { ".html", "text/html; charset=utf-8" }, { ".js", "text/javascript; charset=utf-8" },
                                           { ".css", "text/css; charset=utf-8" }, { ".png", "image/png" } };
    char file[MAX_PATH];
    const char *type = "application/octet-stream";
    for (const char *p = path + 1; *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '-' && (*p != '.' || p[1] == '.')) { say(c, "404 Not Found", ""); return; }
    snprintf(file, sizeof file, "studio/%s", path[1] ? path + 1 : "index.html");
    for (int i = 0; i < 4; i++) if (strstr(file, TYPE[i][0])) type = TYPE[i][1];
    size_t n;
    char *b = read_file(file, &n);
    if (b) reply(c, "200 OK", type, b, n); else say(c, "404 Not Found", "");
    free(b);
}

static bool from_our_page(const char *head)
{
    char host[64], origin[64];
    snprintf(host, sizeof host, "\r\nHost: 127.0.0.1:%d\r\n", s_port);
    snprintf(origin, sizeof origin, "\r\nOrigin: http://127.0.0.1:%d\r\n", s_port);
    return strstr(head, host) && (!strstr(head, "\r\nOrigin:") || strstr(head, origin));
}

static DWORD WINAPI serve(void *arg)
{
    SOCKET c = (SOCKET)arg;
    int n = 0, k, need = -1, room = 8192;
    char *b = malloc(room), *body = NULL;
    while (b && n < room - 1 && (k = recv(c, b + n, room - 1 - n, 0)) > 0) {
        b[n += k] = 0;
        if (!body && (body = strstr(b, "\r\n\r\n"))) {
            int head = (int)(body + 4 - b);
            char *l = strstr(b, "\r\nContent-Length:");
            need = l && l < body ? atoi(l + 17) : 0;
            if (need < 0 || need > BODY) { body += 4; break; }
            char *more = realloc(b, room = (head + need > n ? head + need : n) + 2);
            if (!more) { body = NULL; break; }
            b = more, body = b + head;
        }
        if (body && n - (body - b) >= need) break;
    }
    char verb[8], path[512];
    if (body && sscanf(b, "%7s %511s", verb, path) == 2) {
        const char *text = body;
        body[-2] = 0;
        bool post = !strcmp(verb, "POST");
        char *query = strchr(path, '?');
        if (query) *query++ = 0; else query = "";
        if (!from_our_page(b)) say(c, "403 Forbidden", "");
        else if (need < 0 || need > BODY || n - (body - b) < need) say(c, "413 Too Large", "too long");
        else if (!post && !strcmp(path, "/stream")) stream(c);
        else if (!post && !strcmp(path, "/files")) files(c);
        else if (!post && !strcmp(path, "/looks")) reply(c, "200 OK", "application/octet-stream", s_look, sizeof s_look);
        else if (!post && !strcmp(path, "/stay")) stay(c);
        else if (!post && !strcmp(path, "/file")) content_file(c, query);
        else if (!post && !strcmp(path, "/rom")) send_file(c, __argv[1]);
        else if (!post && !strcmp(path, "/rom2")) second_rom(c);
        else if (!post && !strcmp(path, "/saved")) saved(c, query);
        else if (!strcmp(path, "/settings")) settings(c, post ? body : body + need);
        else if (post && !strcmp(path, "/match")) match(c, query);
        else if (post && !strcmp(path, "/hear")) hear(c, query, text);
        else if (post && !strcmp(path, "/score")) score(c, text);
        else if (post && !strcmp(path, "/shot")) fly(c, need < TEXT ? text : "");
        else if (post && !strcmp(path, "/rom2")) { CreateDirectoryA("Kunio-kun", NULL); write_file(c, "Kunio-kun/second.nes", text, (size_t)need); }
        else if (post && !strcmp(path, "/save")) save(c, query, text, (size_t)need);
        else if (post && !strcmp(path, "/remove")) take_away(c, query);
        else if (post && !strcmp(path, "/play")) {
            int speed = 100, smooth = 1;
            sscanf(query, "speed=%d&smooth=%d", &speed, &smooth);
            EnterCriticalSection(&s_lock);
            s_speed = speed < 10 ? 10 : speed > 100 ? 100 : speed;
            s_order_play = true;
            s_order_smooth = smooth != 0;
            WakeAllConditionVariable(&s_orders);
            LeaveCriticalSection(&s_lock);
            say(c, "200 OK", "ok");
        }
        else if (!post) page(c, path);
        else say(c, "404 Not Found", "");
    }
    free(b);
    shutdown(c, SD_SEND);
    closesocket(c);
    return 0;
}

static DWORD WINAPI listen_on(void *arg)
{
    for (SOCKET s = (SOCKET)arg, c;;)
        if ((c = accept(s, NULL, NULL)) != INVALID_SOCKET) {
            HANDLE t = CreateThread(NULL, 0, serve, (void *)c, 0, NULL);
            if (t) CloseHandle(t); else closesocket(c);
        }
}

/* The page in a window of its own: Edge comes with Windows; any browser will do without it. */
static void open_window(void)
{
    char url[64], args[1024], home[MAX_PATH];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/home.html", s_port);
    if (!GetEnvironmentVariableA("LOCALAPPDATA", home, sizeof home)) home[0] = 0;
    snprintf(args, sizeof args, "--app=%s --window-size=1400,900 --autoplay-policy=no-user-gesture-required --no-first-run "
             "--no-default-browser-check --user-data-dir=\"%s\\Kun-Z\\studio-window\"", url, home);
    if ((INT_PTR)ShellExecuteA(NULL, "open", "msedge.exe", args, NULL, SW_SHOWNORMAL) <= 32)
        ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
}

bool kunz_studio(const char *how)
{
    WSADATA w;
    bool open = !strcmp(how, "open");
    struct sockaddr_in a = { 0 };
    int len = sizeof a;
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)(open ? 0 : atoi(how)));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (WSAStartup(MAKEWORD(2, 2), &w)) return false;
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET || bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 8)
        || getsockname(s, (struct sockaddr *)&a, &len)) { fprintf(stderr, "studio: cannot listen on %s\n", how); return false; }
    kunz_pace("console");                                          /* the way to the scene was recorded so */
    if (!nes_mod_set_function_hook_enabled("kunz.play.shot", 1)) return false;
    InitializeCriticalSection(&s_lock);
    InitializeConditionVariable(&s_news), InitializeConditionVariable(&s_orders), InitializeConditionVariable(&s_answered);
    if (!(s_ring = calloc(RING, sizeof *s_ring))) return false;
    s_port = ntohs(a.sin_port);
    timeBeginPeriod(1);
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);            /* other work must not make it stutter */
    HANDLE t = CreateThread(NULL, 0, listen_on, (void *)s, 0, NULL);
    if (!t) return false;
    CloseHandle(t);
    if (open) { open_window(); FreeConsole(); }                     /* the page is the only window */
    fprintf(stderr, "studio: http://127.0.0.1:%d/\n", s_port);
    return true;
}
#endif

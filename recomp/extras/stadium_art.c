/* stadium_art.c - a content stadium's own look.
 *
 *   pitch   = <png>      the ground as a picture in pitch coordinates (up to
 *                        1024 x 480; image x = pitch x, image y = 480 - pitch
 *                        y). Drawn by the presentation in place of the
 *                        background, under the players; where it is
 *                        transparent the game's own ground shows (the goals
 *                        and their moving nets). Machine state is untouched.
 *   palette = 8 values   the game's ground colours (background sub-palettes 1
 *                        and 2 with the backdrop first), read by the loader
 *                        0E:D0A2 through the pointer $29/$2A that is set at
 *                        0E:D0C1: a RAM window (registry.h)
 *
 * The pitch is on screen while the match phase $0329 is set and the IRQ mode
 * $EE is 0 (halftime, result and menu screens use others). A line belongs to
 * it while its scroll continues line 0's: the HUD's does not. The scroll gives
 * y whole (0-479) and x modulo 256; $D9/$DA, the camera the map was last
 * drawn for, gives the rest (tests/stadium_look_check.py).
 * KUNZ_PITCH_TEMPLATE=FILE writes the ground as the machine shows it during
 * the run, in the same coordinates (PPM; black where the camera never was):
 * tools/art/pitch_template.py makes a template of it for a new picture.
 */
#include "registry.h"
#include "cyc_core.h"
#include "cyc_render.h"
#include "kunz_extras.h"
#include "mod_function_hooks.h"

#include "ground.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 1024
#define H 480
#define PAL_RAM 0x07C0              /* window address, for 0E:D0F4-D113 only */
#define MAX_PITCH 64

enum { NATIVE = 0xFF };

typedef struct { const EngStadium *st; int w, h; uint32_t *rgba; uint8_t *code; } Pitch;
static Pitch s_pitch[MAX_PITCH];
static int   s_count;
static const EngStadium *s_palette_of;

static uint8_t pal_window(uint16_t a) { return s_palette_of->palette[a - PAL_RAM]; }

/* 0E:D0C1: the ground's palette pointer $29/$2A is set. */
static int on_palette(uint16_t addr)
{
    (void)addr;
    const EngStadium *st = kunz_engine_match_stadium();
    if (!st || !st->has_palette) return 0;
    s_palette_of = st;
    reg_poke(0x29, PAL_RAM & 0xFF);
    reg_poke(0x2A, PAL_RAM >> 8);
    reg_windows_this_frame();
    return 0;
}

/* Called for every loaded stadium. */
bool stadium_art_load(const EngStadium *st)
{
    for (int i = 0; i < s_count; i++)
        if (s_pitch[i].st == st) return true;           /* from an earlier pack */
    if (st->has_palette) {
        static bool window;
        if (!window) reg_add_window(0xD0F2, 0xD115, PAL_RAM, PAL_RAM + 8, pal_window);
        window = true;
        if (!nes_mod_set_function_hook_enabled("kunz.stadium.palette", 1)) return false;
    }
    if (st->more) {
        art_compositor_on();
        if (!length_enable() || !kunz_places()) return false;
    }
    if (st->weather.tornado | st->weather.lightning | st->weather.rain | st->nzones | st->field.keep | st->goal.width) {
        art_compositor_on();
        if (!moves_enable()) return false;              /* the tackles' turn runs the storms (storms.c) */
    }
    if (!st->pitch[0]) return true;
    if (s_count == MAX_PITCH) { fprintf(stderr, "stadiums: more than %d pitch pictures\n", MAX_PITCH); return false; }
    Pitch *p = &s_pitch[s_count];
    p->rgba = art_load_png(st->pitch, &p->w, &p->h);
    if (!p->rgba || p->w > W + (st->more > 0 ? st->more : 0) || p->h > H) {
        fprintf(stderr, "stadiums: %s: cannot use %s (a PNG up to %d x %d)\n", st->key, st->pitch, W + (st->more > 0 ? st->more : 0), H);
        return false;
    }
    p->st = st;
    s_count++;
    art_compositor_on();
    return true;
}

static const Pitch *pitch_now(void)
{
    if (!s_count || !reg_peek(0x0329) || reg_peek(0xEE)) return NULL;
    const EngStadium *st = kunz_engine_match_stadium();
    for (int i = 0; st && i < s_count; i++)
        if (s_pitch[i].st == st) return &s_pitch[i];
    return NULL;
}

static int s_pan;
void stadium_art_pan(int columns) { s_pan = columns; }                      /* the picture is of a place this far to the right */

/* Pitch column of the picture's column 0: the scroll is known modulo 256 only. On a pitch of
 * another length the view is where its men were last drawn for. */
static int s_camera;
void stadium_art_camera(int x) { s_camera = x; }
static int line_x(int y)
{
    if (kunz_length_more()) return s_camera + s_pan;
    int cam = reg_peek(0xD9) | reg_peek(0xDA) << 8;
    int d = (cyc_render_line_scroll_x(y) - cam) & 0xFF;
    return cam + (d >= 128 ? d - 256 : d) + s_pan;
}
bool stadium_art_line(int y)
{
    return (cyc_render_line_mask(y) & 0x08) && cyc_render_line_scroll_x(y) == cyc_render_line_scroll_x(0) &&
           cyc_render_line_scroll_y(y) == (cyc_render_line_scroll_y(0) + y) % H;
}

static int s_shift_x, s_shift_y;
void stadium_art_shift(int x, int y) { s_shift_x = x; s_shift_y = y; }      /* the view between two steps (team_art.c) */

/* Where a place of the pitch is on the picture; false while no pitch is shown. */
bool stadium_art_screen(int wx, int wy, int *x, int *y)
{
    if (!reg_peek(0x0329) || reg_peek(0xEE)) return false;
    if (x) *x = wx - line_x(0) + s_shift_x;
    if (y) *y = H - wy - cyc_render_line_scroll_y(0) + s_shift_y;
    return true;
}

/* The game's ground $0507 as it is in the ROM (0E:C876, C30F, C254): eight screens, each with its
 * rows of tiles, its attributes and its own tile banks. Palette entries, 1024 x 480. */
static const uint8_t *ground(void)
{
    static uint8_t *map;
    static int of = -1;
    const uint8_t *rom = art_rom();
    int g = reg_peek(0x0507);
    if (!rom || g >= ENG_GROUNDS || (!map && !(map = malloc(W * H)))) return NULL;
    if (g == of) return map;
    const uint8_t *e = rom + 0x1C000 - 0xC000, *list = e + (e[0xC8FC + 2 * g] | e[0xC8FD + 2 * g] << 8);
    for (int s = 0; s < 8; s++) {
        const uint8_t *r = e + 0xC986 + 8 * (list[s] & 0x7F), *b = rom + r[7] * 0x4000 - 0x8000;      /* tiles and attributes: at $8000 */
        const uint8_t *rows = b + (r[0] | r[1] << 8), *attrs = b + (r[2] | r[3] << 8);
        for (int y = 0; y < 240; y++) {
            const uint8_t *row = b + (rows[y / 8 * 2] | rows[y / 8 * 2 + 1] << 8);
            uint8_t *out = map + ((s < 4 ? 240 : 0) + y) * W + s % 4 * 256;
            for (int x = 0; x < 256; x++) {
                uint8_t t = row[x / 8];
                const uint8_t *chr = rom + 0x20000 + r[t < 128 ? 5 : 6] * 0x400 + (t & 127) * 16 + y % 8;
                int v = (chr[0] >> (7 - x % 8) & 1) | (chr[8] >> (7 - x % 8) & 1) << 1;
                int a = attrs[y / 32 * 8 + x / 32] >> ((y / 16 & 1) * 4 + (x / 16 & 1) * 2) & 3;
                out[x] = (uint8_t)(v ? 4 * a + v : 0);
            }
        }
    }
    of = g;
    return map;
}

bool stadium_art_ground(uint32_t *out)
{
    const uint8_t *map = ground();
    const int more = kunz_length_more();
    for (int y = 0; map && y < 240; y++) {
        int wy = cyc_render_line_scroll_y(y) - s_shift_y, wx = line_x(y) - s_shift_x;
        for (int x = 0; x < 256 && stadium_art_line(y); x++)
            if (wx + x >= 0 && wx + x < W + more && wy >= 0 && wy < H)
                out[y * 256 + x] = cyc_render_color(map[wy * W + (more ? eng_length_column(more, wx + x) : wx + x)]);
    }
    return map != NULL;
}

bool stadium_art_active(void) { return pitch_now() != NULL; }

/* Paint the stadium over the background picture `out` (256 x 240). */
void stadium_art_draw(uint32_t *out)
{
    Pitch *p = (Pitch *)pitch_now();
    if (!p) return;
    if (!p->code) {                                     /* to the runtime's own colours, once */
        size_t n = (size_t)p->w * (size_t)p->h;
        if (!(p->code = malloc(n))) return;
        uint32_t last = 0;
        uint8_t code = art_snap(0);
        for (size_t i = 0; i < n; i++) {
            if ((p->rgba[i] >> 24) < 128) { p->code[i] = NATIVE; continue; }
            if ((p->rgba[i] & 0xFFFFFF) != last) { last = p->rgba[i] & 0xFFFFFF; code = art_snap(last); }
            p->code[i] = code;
        }
    }
    const int more = p->w > W ? 0 : kunz_length_more();          /* a picture of the whole longer pitch is drawn as it is */
    for (int y = 0; y < 240; y++) {
        if (!stadium_art_line(y)) continue;
        int wy = cyc_render_line_scroll_y(y), wx = line_x(y);
        if (wy >= p->h) continue;
        for (int x = (cyc_render_line_mask(y) & 0x02) ? 0 : 8; x < 256; x++) {
            int at = more ? eng_length_column(more, wx + x) : wx + x;
            if (at < 0 || at >= p->w) continue;
            uint8_t c = p->code[wy * p->w + at];
            if (c != NATIVE) out[y * 256 + x] = cyc_render_color_value(c);
        }
    }
}

/* ---- template ------------------------------------------------------------------------ */

static uint32_t *s_map;
static void write_map(void)
{
    FILE *f = fopen(getenv("KUNZ_PITCH_TEMPLATE"), "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) { fputc(s_map[i] >> 16 & 255, f); fputc(s_map[i] >> 8 & 255, f); fputc(s_map[i] & 255, f); }
    fclose(f);
}

void stadium_art_frame_end(void)
{
    static int on = -1;
    static uint32_t bg[256 * 240];
    if (on < 0) {
        on = getenv("KUNZ_PITCH_TEMPLATE") && (s_map = calloc(W * H, 4));
        if (on) { cyc_render_capture_background(true); atexit(write_map); }
    }
    if (!on || !reg_peek(0x0329) || reg_peek(0xEE) || !cyc_render_background(bg)) return;
    for (int y = 0; y < 240; y++) {
        if (!stadium_art_line(y)) continue;
        int wx = line_x(y), wy = cyc_render_line_scroll_y(y);
        for (int x = 16; x < 240; x++)                  /* the outer columns may hold tiles of the other edge */
            if (wx + x >= 0 && wx + x < W && !s_map[wy * W + wx + x]) s_map[wy * W + wx + x] = bg[y * 256 + x] | 0xFF000000u;
    }
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_stadium_art(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_stadium_art_constructor)(void) = register_stadium_art;
#pragma comment(linker, "/include:register_stadium_art_constructor")
static void __cdecl register_stadium_art(void)
#else
static void register_stadium_art(void) __attribute__((constructor));
static void register_stadium_art(void)
#endif
{
    if (!nes_mod_register_function_entry_plugin("kunz.stadium.palette", 0xD0C1, on_palette))
        fprintf(stderr, "kunz: stadium_art registration failed\n");
}

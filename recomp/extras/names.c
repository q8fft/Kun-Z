/* names.c - names in any script (`display` of a team and of its players).
 *
 * The game has 26 kanji and 46 kana for names. A name of a team file's `display` is
 * drawn over them, large and in the colour the game gives its own letters, so it fades
 * with the screen. The game still writes a name of its own letters in the nametable:
 * while they stand there, and only then, the other is shown.
 *
 * Also the words of every scene: Windows shapes and orders the letters of every
 * language it has a font for.
 */
#include "registry.h"
#include "cyc_core.h"
#include "cyc_overlay.h"
#include "cyc_render.h"
#include "kunz_extras.h"

#include <stdlib.h>
#include <string.h>

/* ---- words ----------------------------------------------------------------------------- */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#pragma comment(lib, "gdi32")
#pragma comment(lib, "user32")

KunzLines kunz_text(uint8_t *mask, int w, int h, int pad, int size, bool centre, const char *font, const char *say)
{
    wchar_t words[512], face[64];
    memset(mask, 0, (size_t)(w * h));
    if (!MultiByteToWideChar(CP_UTF8, 0, say, -1, words, 512) || !MultiByteToWideChar(CP_UTF8, 0, font[0] ? font : "Segoe UI", -1, face, 64)) return (KunzLines){ 0, h, false };
    bool rtl = false;                           /* the first letter decides, as in any text */
    for (const wchar_t *c = words; *c; c++)
        if (*c >= 0x0590 && *c < 0x0900) { rtl = true; break; }
        else if ((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z')) break;
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 }, { { 0, 0, 0, 0 } } };
    uint32_t *px;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    HFONT f = NULL;
    HGDIOBJ old_bmp = bmp ? SelectObject(dc, bmp) : NULL, old_font = NULL;
    RECT box;
    UINT how = DT_WORDBREAK | DT_NOPREFIX | (rtl ? DT_RTLREADING : 0) | (centre ? DT_CENTER : rtl ? DT_RIGHT : DT_LEFT);
    for (; bmp && size >= 12; size -= size > 24 ? 4 : 2) {      /* as large as fits */
        if (f) { SelectObject(dc, old_font); DeleteObject(f); }
        f = CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
        old_font = SelectObject(dc, f);
        SetRect(&box, 0, 0, w, 0);
        DrawTextW(dc, words, -1, &box, how | DT_CALCRECT);
        if (box.bottom <= h - 2 * pad && box.right - box.left <= w) break;
    }
    KunzLines lines = { 0, h, rtl };
    if (bmp) {
        TEXTMETRICW tm;
        GetTextMetricsW(dc, &tm);
        lines.top = (h - box.bottom) / 2; lines.high = tm.tmHeight;
        SetRect(&box, 0, lines.top, w, h);
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, words, -1, &box, how);
        GdiFlush();
        for (int i = 0; i < w * h; i++) mask[i] = (uint8_t)px[i];
        SelectObject(dc, old_font);
        SelectObject(dc, old_bmp);
        DeleteObject(bmp);
    }
    if (f) DeleteObject(f);
    DeleteDC(dc);
    return lines;
}
#else
/* ponytail: capitals only away from Windows; a font library when a second platform exists (P8). */
KunzLines kunz_text(uint8_t *mask, int w, int h, int pad, int size, bool centre, const char *font, const char *say)
{
    (void)pad; (void)size; (void)centre; (void)font;
    uint32_t *px = calloc((size_t)(w * h), sizeof *px);
    char line[128];
    for (int y = 0; px && *say && y < h - 8; y += 40) {
        size_t n = strcspn(say, "\n");
        snprintf(line, sizeof line, "%.*s", (int)n, say);
        cyc_overlay_text(px, w, h, 0, y, h < 80 ? 2 : 5, 0xFFFFFF, line);
        say += n + (say[n] == '\n');
    }
    for (int i = 0; px && i < w * h; i++) mask[i] = (uint8_t)px[i];
    free(px);
    return (KunzLines){ 0, h, false };
}
#endif

/* ---- names ----------------------------------------------------------------------------- */

enum { DETAIL = 4, MAX_W = 24, MAX_H = 3 };
typedef struct {
    const char *text;                           /* NULL: nothing here */
    size_t at;                                  /* in the nametable */
    int w, h;                                   /* tiles */
    uint8_t tiles[MAX_W * MAX_H];               /* what the game writes there */
    const char *inked;
    uint8_t ink[MAX_W * MAX_H * 64 * DETAIL * DETAIL];
} Name;
static Name s_name[NAMES_SLOTS];

void names_put(int slot, size_t at, int w, int h, const uint8_t *tiles, const char *text)
{
    Name *n = &s_name[slot];
    n->text = text && text[0] ? text : NULL;
    if (!n->text) return;
    if (n->w != w || n->h != h) n->inked = NULL;
    n->at = at; n->w = w; n->h = h;
    memcpy(n->tiles, tiles, (size_t)(w * h));
}

static bool shown(const Name *n, const uint8_t *ci)
{
    if (!n->text) return false;
    for (int r = 0; r < n->h; r++) if (memcmp(ci + n->at + 32 * r, n->tiles + r * n->w, (size_t)n->w)) return false;
    return true;
}

static void draw(Name *n, uint32_t *out, int width, int scale)
{
    int x0 = (int)(n->at % 32) * 8 * scale, y0 = (int)(n->at / 32) * 8 * scale, w = n->w * 8 * scale, h = n->h * 8 * scale;
    uint32_t *from = out + y0 * width + x0, back = from[0], letters = back;
    for (int i = 0; i < w * h && letters == back; i++) letters = from[i / w * width + i % w];
    if (letters == back) return;                /* faded out */
    if (n->inked != n->text) {
        kunz_text(n->ink, n->w * 8 * DETAIL, n->h * 8 * DETAIL, 0, n->h * 8 * DETAIL, n->w < 12, "", n->text);
        n->inked = n->text;
    }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t *d = &from[y * width + x];
            if (*d != letters && *d != back) continue;          /* a cursor over it */
            unsigned a = n->ink[y * DETAIL / scale * n->w * 8 * DETAIL + x * DETAIL / scale], c = 0xFF000000u;
            for (int s = 0; s < 24; s += 8) c |= (((letters >> s & 255) * a + (back >> s & 255) * (255 - a)) / 255) << s;
            *d = c;
        }
}

/* The card before a tournament match has its number between two words (tiles 01 02 03 and
 * 04 05 ..., three rows high): the opponent's place in the game's own tournament. In a
 * content tournament it is the round being played. */
static int s_round;
void names_round(int n) { s_round = n; }

static int card(const uint8_t *ci)              /* the number's width in tiles, or 0 */
{
    const uint8_t *at = ci + 4 * 32 + 10;
    if (!s_round || at[0] != 1 || at[1] != 2 || at[2] != 3 || at[32] != 0x11 || at[64] != 0x21) return 0;
    for (int w = 2; w < 6; w++) if (at[3 + w] == 4 && at[4 + w] == 5 && at[3 + w + 32] == 0x14) return w;
    return 0;
}

static void draw_card(uint32_t *out, int width, int scale, int tiles)
{
    uint32_t *from = out + 4 * 8 * scale * width + 13 * 8 * scale, back = from[0], letters = back;
    int w = tiles * 8 * scale, h = 24 * scale;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (from[y * width + x] != back) { letters = from[y * width + x]; from[y * width + x] = back; }
    if (letters == back) return;                /* faded out */
    static uint8_t ink[5 * 8 * DETAIL * 40 * DETAIL];
    static int inked, wide;
    char n[12];
    snprintf(n, sizeof n, "%d", s_round);
    if (inked != s_round || wide != tiles) kunz_text(ink, tiles * 8 * DETAIL, 40 * DETAIL, 0, 40 * DETAIL, true, "", n);
    inked = s_round;
    wide = tiles;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (ink[(8 * DETAIL + y * DETAIL / scale) * tiles * 8 * DETAIL + x * DETAIL / scale] > 127) from[y * width + x] = letters;
}

const uint32_t *kunz_names_present(int *width, int *height)
{
    size_t len = 0;
    const uint8_t *ci = cyc_ppu_ciram(&len);
    static uint32_t *out;
    static size_t size;
    int scale = 0;
    int number = ci && len >= 0x400 ? card(ci) : 0;
    for (int i = number ? -1 : 0; i < NAMES_SLOTS && ci && len >= 0x400; i++) {
        if (i >= 0 && !shown(&s_name[i], ci)) continue;
        if (!scale) {
            const uint32_t *pic = cyc_render_present(width, height);
            int w = *width, h = *height, by = h < 240 * DETAIL ? DETAIL * 240 / h : 1;
            size_t need = (size_t)(w * by) * (size_t)(h * by) * sizeof *out;
            if (need > size) {
                uint32_t *grown = realloc(out, need);
                if (!grown) return NULL;
                out = grown;
                size = need;
            }
            for (int y = 0; y < h * by; y++)
                for (int x = 0; x < w * by; x++) out[y * w * by + x] = pic[y / by * w + x / by];
            *width = w * by;
            *height = h * by;
            scale = *height / 240;
        }
        if (i < 0) draw_card(out, *width, scale, number);
        else draw(&s_name[i], out, *width, scale);
    }
    return scale ? out : NULL;
}

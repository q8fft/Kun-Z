/* team_select.c - the practice/VS team list with any number of teams.
 *
 * The original screen (8K bank 6) lists five teams in rows 0-4 (nametable
 * rows 7, 11, 15, 19, 23; names from col 8, cursors 3x3 tiles at col 2 for
 * side 1 and col 5 for side 2). Per side, $94B4 moves the cursor $0513,X with
 * UP/DOWN between 0 and the maximum in CMP #$04 at $94DB, erasing and drawing
 * it through $94F2; $95A8 maps cursors to team ids through $95B8.
 *
 * The list here has 5 + N entries (N registry teams), shown in pages of six
 * rows: page 0 is the original screen plus row 5 (nametable rows 27-29, free
 * in the original), page k >= 1 holds entries 6k .. 6k+5. The page shown is
 * the page of the cursor drawn last, so it follows whichever player moves; a
 * cursor is drawn only on its own page. The original code runs unchanged
 * while both the drawn cursor and the page are on rows 0-4 of page 0, so a
 * run that never leaves those rows is the stock machine.
 *
 *   $94DB  cursor maximum: PRG read override 4 -> 4 + N
 *   $9497  screen entry (draws both cursors): snapshot of the list area, page 0
 *   $94F2  cursor erase/draw: rows beyond 0-4 or another page; page switch
 *   $94A6  per-frame handler: keeps the shown page's names in the nametable;
 *          LEFT and RIGHT move a cursor by a page
 *   $95A8  cursor -> team id for entries 5 and above (registry ids)
 *
 * A list longer than a byte can count: the game's cursor stays within a window of
 * WINDOW rows, and s_base says which entry its row 0 is (rows 6-11 between moves).
 */
#include "registry.h"
#include "cyc_core.h"
#include "mod_function_hooks.h"
#include "kunz_extras.h"

#include <string.h>

#define ORIG_ROWS   5          /* original entries, cursor 0-4 */
#define PAGE_ROWS   6
#define ROW0        7          /* nametable row of list row 0 */
#define ROW_STEP    4
#define NAME_COL    8
#define NAME_W      16         /* tiles a `display` name can fill */
#define CUR_COL     2          /* side 1; side 2 at +3 */
#define CURSOR_PAT  0x958D     /* 3 patterns x 9 tiles: blank, side 1, side 2 */
#define TEAM_MAP    0x95B8     /* original cursor -> team id */
#define CURSOR_MAX_PRG 0xD4DC  /* operand of CMP #$04 at $94DB, 8K bank 6 */

static int     s_page;
#define WINDOW      18
static bool    s_window;                   /* the list is longer than a cursor byte */
static int     s_base[2];                  /* entry of cursor 0, per side */
static int     s_snap_ok;
static uint8_t s_snap[PAGE_ROWS][3][32];   /* list area of the original screen */

static int list_len(void) { return ORIG_ROWS + reg_count(); }

static int entry_of(int s) { return s_base[s] + reg_peek((uint16_t)(0x0513 + s)); }

static void set_entry(int s, int e)
{
    if (s_window) s_base[s] = e >= 2 * PAGE_ROWS ? (e / PAGE_ROWS - 1) * PAGE_ROWS : 0;
    reg_poke((uint16_t)(0x0513 + s), (uint8_t)(e - s_base[s]));
}

static const RegTeam *team_at(int entry)
{
    return entry >= ORIG_ROWS ? reg_team(entry - ORIG_ROWS) : NULL;
}

static uint8_t team_id_at(int entry)
{
    const RegTeam *t = team_at(entry);
    return t ? reg_lend(t) : reg_peek((uint16_t)(TEAM_MAP + entry));
}

static void snapshot(void)
{
    size_t len = 0;
    const uint8_t *ci = cyc_ppu_ciram(&len);
    if (!ci || len < 0x400) return;
    for (int r = 0; r < PAGE_ROWS; r++)
        for (int ty = 0; ty < 3; ty++)
            memcpy(s_snap[r][ty], ci + (ROW0 + ROW_STEP * r + ty) * 32, 32);
    s_snap_ok = 1;
}

/* Bring the shown page into the nametable: names always, cursor columns when
 * the page changed. Writes only rows that differ. */
static void compose(int cursors)
{
    size_t len = 0;
    const uint8_t *ci = cyc_ppu_ciram(&len);
    if (!ci || len < 0x400 || !s_snap_ok) return;
    int cur[2] = { entry_of(0), entry_of(1) };
    for (int r = 0; r < PAGE_ROWS; r++) {
        int entry = s_page * PAGE_ROWS + r;
        const RegTeam *t = team_at(entry);
        uint8_t shown[3][NAME_W];
        for (int ty = 0; ty < 3; ty++) {
            size_t at = (size_t)(ROW0 + ROW_STEP * r + ty) * 32;
            uint8_t row[32];
            memcpy(row, ci + at, 32);
            /* original names on page 0; the empty row 5 of the original as blank */
            const uint8_t *src = (s_page == 0 && r < ORIG_ROWS) ? s_snap[r][ty] : s_snap[ORIG_ROWS][ty];
            memcpy(row + NAME_COL, src + NAME_COL, 32 - NAME_COL);
            if (t)
                for (int g = 0; g < t->nglyphs; g++)
                    for (int tx = 0; tx < 3; tx++)
                        row[NAME_COL + g * 3 + tx] = reg_glyph_tile(t->glyphs[g], tx, ty);
            memcpy(shown[ty], row + NAME_COL, NAME_W);
            if (cursors)
                for (int s = 0; s < 2; s++) {
                    int on = cur[s] / PAGE_ROWS == s_page && cur[s] % PAGE_ROWS == r;
                    for (int c = 0; c < 3; c++)
                        row[CUR_COL + 3 * s + c] = reg_peek((uint16_t)(CURSOR_PAT + 9 * (on ? s + 1 : 0) + 3 * ty + c));
                }
            if (memcmp(row, ci + at, 32)) cyc_mod_ciram_upload(at, row, 32);
        }
        names_put(NAMES_LIST + r, (size_t)(ROW0 + ROW_STEP * r) * 32 + NAME_COL, NAME_W, 3, shown[0], t ? t->display : NULL);
    }
}

/* $9497 (via 06:8012): the screen was just set up; both cursors are drawn next. */
static int on_enter(uint16_t addr)
{
    (void)addr;
    snapshot();
    s_page = 0;
    REG_TRACE("team list entered");
    return 0;
}

/* $94F2: erase (A=0) or draw (A=1) side X's cursor. Same queue records
 * ($054C, index $0657), zero page and registers as the original leaves. */
static int on_cursor(uint16_t addr)
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    uint8_t x = r.x;
    int entry = entry_of(x);
    if (r.a && entry >= list_len()) set_entry(x, entry = list_len() - 1);   /* below the last: it stays */
    if (entry < ORIG_ROWS && s_page == 0) return 0;            /* the original */
    if (!s_snap_ok) snapshot();
    int page = entry / PAGE_ROWS, row = entry % PAGE_ROWS;
    if (r.a && page != s_page) {                               /* the page follows the drawn cursor */
        s_page = page;
        compose(1);
        REG_TRACE("team list page %d", page);
    }
    /* An erase of a cursor on another page lands in that side's own column of
     * the shown page, where its cursor is not: harmless, and keeps the queue
     * and zero page as the original would leave them. */
    uint8_t y = r.a ? (uint8_t)(x + 1) : 0;
    uint16_t pat = (uint16_t)(CURSOR_PAT + 9 * y);
    uint16_t ppu = (uint16_t)(0x2000 + (ROW0 + ROW_STEP * row) * 32 + CUR_COL + (x ? 3 : 0));
    uint8_t q = reg_peek(0x0657);
    for (int i = 0; i < 3; i++) {
        if (i) ppu = (uint16_t)(ppu + 0x20);
        reg_poke((uint16_t)(0x054C + q++), (uint8_t)(ppu >> 8));
        reg_poke((uint16_t)(0x054C + q++), (uint8_t)ppu);
        reg_poke((uint16_t)(0x054C + q++), 0x00);
        reg_poke((uint16_t)(0x054C + q++), 0x03);
        for (int c = 0; c < 3; c++) reg_poke((uint16_t)(0x054C + q++), reg_peek((uint16_t)(pat + i * 3 + c)));
    }
    reg_poke(0x0657, q);
    reg_poke(0x29, (uint8_t)pat); reg_poke(0x2A, (uint8_t)(pat >> 8));
    reg_poke(0x2B, (uint8_t)ppu); reg_poke(0x2C, (uint8_t)(ppu >> 8));
    r.a = x; r.y = 9;
    reg_set_nz(&r, x);
    cyc_mod_set_regs(&r);
    REG_TRACE("cursor side %d entry %d %s", x + 1, entry, y ? "draw" : "erase");
    return 1;
}

/* $95A8: $0508,X = team of cursor $0513,X for X = 1, 0. */
static int on_map(uint16_t addr)
{
    (void)addr;
    if (entry_of(0) < ORIG_ROWS && entry_of(1) < ORIG_ROWS) return 0;   /* the original */
    CycModRegs r;
    cyc_mod_regs(&r);
    uint8_t id = 0, cur = 0;
    for (int x = 1; x >= 0; x--) {
        cur = reg_peek((uint16_t)(0x0513 + x));
        id = entry_of(x) < list_len() ? team_id_at(entry_of(x)) : 0x00;
        reg_poke((uint16_t)(0x0508 + x), id);
    }
    r.a = id; r.y = cur; r.x = 0xFF;
    reg_set_nz(&r, 0xFF);
    cyc_mod_set_regs(&r);
    reg_update_policy();
    return 1;
}

/* $94A6: the screen's per-frame handler. */
static int on_select(uint16_t addr)
{
    (void)addr;
    if (!s_snap_ok) snapshot();
    int moved = 0;
    for (int s = 0; s < 2 && s_window; s++) {                  /* the game moves it a row: room both ways */
        int cur = reg_peek((uint16_t)(0x0513 + s));
        if (cur < PAGE_ROWS && s_base[s]) { s_base[s] -= PAGE_ROWS; cur += PAGE_ROWS; }
        else if (cur >= 2 * PAGE_ROWS) { s_base[s] += PAGE_ROWS; cur -= PAGE_ROWS; }
        reg_poke((uint16_t)(0x0513 + s), (uint8_t)cur);
    }
    for (int s = 0; s < 2 && list_len() > PAGE_ROWS; s++) {     /* LEFT and RIGHT, free here, turn the page */
        uint8_t keys = reg_peek((uint16_t)(0xD1 + s));
        int at = entry_of(s), to = at + (keys & 1 ? PAGE_ROWS : keys & 2 ? -PAGE_ROWS : 0);
        if (to >= list_len()) to = list_len() - 1;
        if (to < 0) to = 0;
        if (to == at) continue;
        set_entry(s, to);
        REG_TRACE("cursor side %d entry %d turn", s + 1, to);
        s_page = to / PAGE_ROWS;
        kunz_audio_play(0x39);
        moved = 1;
    }
    compose(moved);
    return 0;
}

bool team_select_enable(void)
{
    int n = list_len() - 1;
    s_window = n > 0xFF;
    if (s_window) n = WINDOW - 1;
    if (!cyc_mod_set_prg_read_override(CURSOR_MAX_PRG, 0x04, (uint8_t)n)) {
        fprintf(stderr, "teams: cursor maximum override refused\n");
        return false;
    }
    static const char *SITES[] = { "kunz.teams.list_enter", "kunz.teams.cursor",
                                   "kunz.teams.map", "kunz.teams.select" };
    for (size_t i = 0; i < sizeof SITES / sizeof SITES[0]; i++)
        if (!nes_mod_set_function_hook_enabled(SITES[i], 1)) return false;
    return true;
}

void team_select_report(FILE *f)
{
    for (int i = 0; i < reg_count(); i++) {
        int entry = ORIG_ROWS + i;
        fprintf(f, "list: %-16s page %d row %d\n", reg_team(i)->key, entry / PAGE_ROWS, entry % PAGE_ROWS + 1);
    }
}

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_team_select(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_team_select_constructor)(void) = register_team_select;
#pragma comment(linker, "/include:register_team_select_constructor")
static void __cdecl register_team_select(void)
#else
static void register_team_select(void) __attribute__((constructor));
static void register_team_select(void)
#endif
{
    if (!nes_mod_register_function_entry_plugin("kunz.teams.list_enter", 0x9497, on_enter) ||
        !nes_mod_register_function_entry_plugin("kunz.teams.cursor", 0x94F2, on_cursor) ||
        !nes_mod_register_function_entry_plugin("kunz.teams.map", 0x95A8, on_map) ||
        !nes_mod_register_function_entry_plugin("kunz.teams.select", 0x94A6, on_select))
        fprintf(stderr, "kunz: team_select registration failed\n");
}

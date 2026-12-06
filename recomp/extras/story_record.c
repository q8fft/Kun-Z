/* story_record.c - the game's own stories (bank 4 scene scripts), watched as they play.
 *
 *   KUNZ_STORY_TRACE=1      a `story:` line on stderr when a scene begins and ends:
 *                           its id ($0445 & 7F), drawing kind $B3, round $0506,
 *                           opponent $0509, score $050B-$050C, mode $DD and the
 *                           players its faces are chosen from ($0451-$0456);
 *                           and `cast` once the game's own script has loaded
 *                           its people ($0445 bit 7), with the script's place
 *                           and wait then ($043B, $043A): a frame the game
 *                           lags in may hold two of its steps.
 *   KUNZ_STORY_RECORD=FILE  every frame a scene runs, one JSON line: the script's
 *                           place ($043B index, $043A wait, $043C flags), the
 *                           message ($043D next, $06F3 shown, $06F4 state), the
 *                           sprite banks $052E-$0531, each actor (kind $B3,X,
 *                           picture $C0,X, motion $0409,X, x $51:$43, y $6D,
 *                           z $7B), the palette when it changes and the
 *                           nametable bytes that changed (CIRAM, as runs).
 *
 * It reads RAM and the PPU's memory at each frame's end and writes nothing to the
 * machine, so the game plays as it does without it.
 */
#include "kunz_extras.h"
#include "registry.h"
#include "cyc_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool s_trace, s_on, s_cast;
static FILE *s_rec;
static uint8_t s_id, s_pal[32], s_ciram[0x800];
static bool s_have;

static void begin(const uint8_t *ram)
{
    if (s_trace)
        fprintf(stderr, "story: frame %lu start %02X kind %02X round %02X opponent %02X score %02X-%02X mode %02X picks %02X %02X %02X %02X %02X %02X %02X %02X\n",
                reg_frame(), s_id, ram[0x00B3], ram[0x0506], ram[0x0509], ram[0x050B], ram[0x050C], ram[0x00DD],
                ram[0x0451], ram[0x0452], ram[0x0453], ram[0x0454], ram[0x0455], ram[0x0456], ram[0x0457], ram[0x0458]);   /* $0457/$0458: command 19 */
}

static void record(const uint8_t *ram)
{
    size_t clen = 0;
    const uint8_t *ciram = cyc_ppu_ciram(&clen), *pal = cyc_ppu_palette();
    if (clen > sizeof s_ciram) clen = sizeof s_ciram;
    fprintf(s_rec, "{\"f\":%lu,\"id\":%u,\"i\":%u,\"w\":%u,\"c\":%u,\"next\":%u,\"msg\":%u,\"say\":%u,\"banks\":[%u,%u,%u,%u],\"a\":[",
            reg_frame(), s_id, ram[0x043B], ram[0x043A], ram[0x043C], ram[0x043D], ram[0x06F3], ram[0x06F4],
            ram[0x052E], ram[0x052F], ram[0x0530], ram[0x0531]);
    unsigned n = ram[0x0439];
    if (n > 14) n = 14;
    for (unsigned x = 0; x < n; x++)
        fprintf(s_rec, "%s[%u,%u,%u,%u,%u,%u]", x ? "," : "", ram[0x00B3 + x], ram[0x00C0 + x], ram[0x0409 + x],
                ram[0x0051 + x] << 8 | ram[0x0043 + x], ram[0x006D + x], ram[0x007B + x]);
    fputs("]", s_rec);
    if (!s_have || memcmp(pal, s_pal, 32)) {
        fputs(",\"pal\":[", s_rec);
        for (int i = 0; i < 32; i++) fprintf(s_rec, "%s%u", i ? "," : "", pal[i]);
        fputs("]", s_rec);
        memcpy(s_pal, pal, 32);
    }
    bool any = false;
    for (size_t a = 0; a < clen;) {
        if (s_have && ciram[a] == s_ciram[a]) { a++; continue; }
        size_t b = a;
        while (b < clen && (!s_have || ciram[b] != s_ciram[b] || (b + 1 < clen && ciram[b + 1] != s_ciram[b + 1]))) b++;
        fprintf(s_rec, "%s[%u,\"", any ? "," : ",\"nt\":[", (unsigned)a);
        for (size_t k = a; k < b; k++) fprintf(s_rec, "%02x", ciram[k]);
        fputs("\"]", s_rec);
        any = true;
        a = b;
    }
    if (any) fputs("]", s_rec);
    fputs("}\n", s_rec);
    memcpy(s_ciram, ciram, clen);
    s_have = true;
}

void kunz_story_frame_end(void)
{
    static bool ready;
    if (!ready) {
        ready = true;
        s_trace = getenv("KUNZ_STORY_TRACE") != NULL;
        const char *f = getenv("KUNZ_STORY_RECORD");
        if (f && *f && !(s_rec = fopen(f, "w"))) fprintf(stderr, "kunz: cannot write %s\n", f);
    }
    if (!s_trace && !s_rec) return;
    const uint8_t *ram = cyc_cpu_ram();
    uint8_t id = ram[0x0445] & 0x7F;
    if (id != (s_on ? s_id : 0)) {
        if (s_on && s_trace) fprintf(stderr, "story: frame %lu end %02X\n", reg_frame(), s_id);
        s_on = id != 0;
        s_id = id;
        if (s_on) { s_have = false; begin(ram); }
        s_cast = false;
    }
    if (s_on && !s_cast && (ram[0x0445] & 0x80)) {      /* the game's own script runs: its cast is in */
        s_cast = true;
        if (s_trace) fprintf(stderr, "story: frame %lu cast %02X at %02X wait %02X\n", reg_frame(), s_id, ram[0x043B], ram[0x043A]);
    }
    if (s_on && s_rec) record(ram);
}

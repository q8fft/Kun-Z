/* native.c - the game's compiled code in a program that is given away without it.
 *
 * The program holds nothing of the cartridge: the machine interprets the player's own. Meanwhile launcher.c has
 * the cartridge compiled on his computer, into game/native-BUILD/ (object files, and `done` when all are there).
 * The next start takes them from here: a linker for exactly what that compiler writes (two kinds of relocation,
 * no libraries). Compiled or not, the machine does the same on every cycle (tests/release_check.py).
 */
#include "cyc_recomp.h"
#include "cyc_core.h"
#include "cyc_headroom.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "build.h"                      /* both by tools/release/facts.py */
#include "facts.inc"

#ifdef KUNZ_GAME_ONLY
const char    *cyc_native_display_name = "Nekketsu Soccer Recomp";
#else
const char    *cyc_native_display_name = "Kun-Z";
#endif
const char    *cyc_native_program_name = "game";
const uint32_t cyc_native_fds_bios_crc32 = 0;
const uint16_t cyc_native_observed_reads[1] = { 0 };
const unsigned cyc_native_observed_read_count = 0;
const char    *cyc_native_fds_bios_path = NULL;
const char    *cyc_native_fds_image_path = NULL;
const char    *cyc_native_fds_hle = NULL;
const uint8_t  cyc_native_console = 0;
const CycRamView *const cyc_native_ram_views[1] = { NULL };
const uint32_t cyc_native_ram_view_count = 0;

/* ---- what compiled code may use of this program ------------------------------------------ */

#define S(name) { #name, (void *)&name }
static const struct { const char *name; void *at; } HERE[] = {
    S(cpu), S(cpu_interrupt), S(cpu_jam), S(cyc_cpu_ram_read_policy), S(cyc_cpu_ram_write_policy), S(cyc_cpu_rts_observer),
    S(cyc_hook_hit), S(cyc_hook_passed), S(cyc_hooks_armed), S(cyc_trace_enabled), S(cyc_trace_instruction), S(hw_code_watch),
    S(hw_cycle_finish), S(hw_cycle_start), S(hw_dma_stalls), S(hw_frame_done), S(hw_irq_line), S(hw_native_end), S(hw_native_flush),
    S(hw_native_interval), S(hw_native_prepare), S(hw_native_rom_value), S(hw_prg_bank4), S(hw_prg_data_modified), S(hw_prg_guard_epoch),
    S(hw_prg_guard_image), S(hw_prg_guard_reference), S(hw_prg_is_rom), S(hw_prg_is_stable), S(hw_prg_modified), S(hw_read),
    S(hw_read_rom), S(hw_rom_reads_live), S(hw_write), S(hw_write_ram_view), S(hr_pc_active), S(hr_int_leave), S(hr_fetch_pc),
    S(memcpy), S(memset),
};

/* ---- object files ------------------------------------------------------------------------ */

#define MAX_OBJECTS 64
#define MAX_SYMBOLS 1024
typedef struct { uint8_t *b; IMAGE_FILE_HEADER *h; IMAGE_SECTION_HEADER *s; IMAGE_SYMBOL *sym; const char *names; uint8_t **at; } Object;
static Object s_obj[MAX_OBJECTS];
static int    s_objects, s_symbols;
static struct { char name[40]; void *at; } s_sym[MAX_SYMBOLS];

static bool writable(const IMAGE_SECTION_HEADER *s) { return (s->Characteristics & IMAGE_SCN_MEM_WRITE) != 0; }
static bool wanted(const IMAGE_SECTION_HEADER *s) { return !(s->Characteristics & (IMAGE_SCN_LNK_REMOVE | IMAGE_SCN_LNK_INFO | IMAGE_SCN_MEM_DISCARDABLE)); }

static void name_of(const Object *o, const IMAGE_SYMBOL *s, char out[40])
{
    if (s->N.Name.Short) snprintf(out, 40, "%.8s", (const char *)s->N.ShortName);
    else snprintf(out, 40, "%s", o->names + s->N.Name.Long);
}

static void *find(const char *name)
{
    for (int i = 0; i < s_symbols; i++) if (!strcmp(s_sym[i].name, name)) return s_sym[i].at;
    for (size_t i = 0; i < sizeof HERE / sizeof HERE[0]; i++) if (!strcmp(HERE[i].name, name)) return HERE[i].at;
    return NULL;
}

static bool read_object(const char *path)
{
    FILE *f = fopen(path, "rb");
    Object *o = &s_obj[s_objects];
    if (!f || s_objects == MAX_OBJECTS) { if (f) fclose(f); return false; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    o->b = malloc((size_t)n + 1);
    bool ok = o->b && n > (long)sizeof *o->h && fread(o->b, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    if (!ok) return false;
    s_objects++;
    o->h = (IMAGE_FILE_HEADER *)o->b;
    o->s = (IMAGE_SECTION_HEADER *)(o->h + 1);
    o->sym = (IMAGE_SYMBOL *)(o->b + o->h->PointerToSymbolTable);
    o->names = (const char *)(o->sym + o->h->NumberOfSymbols);
    return o->h->Machine == IMAGE_FILE_MACHINE_AMD64 && o->h->PointerToSymbolTable < (DWORD)n && (o->at = calloc(o->h->NumberOfSections, sizeof *o->at)) != NULL;
}

/* Memory this program's own variables can be reached from in 32 bits. */
static uint8_t *room(size_t size)
{
    uintptr_t base = (uintptr_t)GetModuleHandleA(NULL) & ~(uintptr_t)0xFFFFF;
    for (uintptr_t step = 0x100000; step < 0x60000000; step += 0x100000) {
        void *p = VirtualAlloc((void *)(base - size / 0x100000 * 0x100000 - 0x100000 - step), size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (p) return p;
    }
    return NULL;
}

static size_t lay(uint8_t *mem, size_t at, bool data)                           /* one kind of section after another */
{
    for (int i = 0; i < s_objects; i++)
        for (int k = 0; k < s_obj[i].h->NumberOfSections; k++) {
            const IMAGE_SECTION_HEADER *s = &s_obj[i].s[k];
            if (!wanted(s) || writable(s) != data) continue;
            at = (at + 63) & ~(size_t)63;
            if (mem) {
                s_obj[i].at[k] = mem + at;
                if (s->PointerToRawData) memcpy(mem + at, s_obj[i].b + s->PointerToRawData, s->SizeOfRawData);
            }
            at += s->SizeOfRawData;
        }
    return at;
}

static bool link_object(const Object *o)
{
    char name[40];
    for (int k = 0; k < o->h->NumberOfSections; k++) {
        const IMAGE_SECTION_HEADER *s = &o->s[k];
        IMAGE_RELOCATION *r = (IMAGE_RELOCATION *)(o->b + s->PointerToRelocations);
        DWORD n = s->NumberOfRelocations;
        if (!o->at[k]) continue;
        if (s->Characteristics & IMAGE_SCN_LNK_NRELOC_OVFL) n = r->RelocCount - 1, r++;
        for (; n--; r++) {
            const IMAGE_SYMBOL *y = &o->sym[r->SymbolTableIndex];
            uint8_t *to = y->SectionNumber > 0 && o->at[y->SectionNumber - 1] ? o->at[y->SectionNumber - 1] + y->Value : NULL, *p = o->at[k] + r->VirtualAddress;
            if (!to) { name_of(o, y, name); to = find(name); }
            if (!to) { fprintf(stderr, "native: %s is not here\n", name); return false; }
            if (r->Type == IMAGE_REL_AMD64_ADDR64) { uint64_t v; memcpy(&v, p, 8); v += (uint64_t)(uintptr_t)to; memcpy(p, &v, 8); continue; }
            int32_t add;
            memcpy(&add, p, 4);
            int64_t v = to + add - (p + 4);
            if (r->Type != IMAGE_REL_AMD64_REL32 || v != (int32_t)v) { fprintf(stderr, "native: relocation %u\n", r->Type); return false; }
            add = (int32_t)v;
            memcpy(p, &add, 4);
        }
    }
    return true;
}

static bool (*s_has)(uint16_t), (*s_guard)(void), (*s_code)(uint32_t);
static void (*s_run)(void);

static void load(void)
{
    char dir[MAX_PATH], path[MAX_PATH + 64];
    WIN32_FIND_DATAA fd;
    const char *given = getenv("KUNZ_NATIVE");
    snprintf(dir, sizeof dir, "%s", given ? given : "game/native-" KUNZ_BUILD);
    snprintf(path, sizeof path, "%s/done", dir);
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return;
    snprintf(path, sizeof path, "%s/*.o", dir);
    HANDLE h = FindFirstFileA(path, &fd);
    bool ok = h != INVALID_HANDLE_VALUE;
    if (ok) {
        do { snprintf(path, sizeof path, "%s/%s", dir, fd.cFileName); ok = read_object(path); } while (ok && FindNextFileA(h, &fd));
        FindClose(h);
    }
    size_t code = ok ? (lay(NULL, 0, false) + 4095) & ~(size_t)4095 : 0, all = ok ? lay(NULL, code, true) : 0;
    uint8_t *mem = ok ? room(all + 4096) : NULL;
    DWORD was;
    ok = mem != NULL;
    if (ok) lay(mem, 0, false), lay(mem, code, true);
    for (int i = 0; ok && i < s_objects; i++)
        for (DWORD k = 0; ok && k < s_obj[i].h->NumberOfSymbols; k += 1 + s_obj[i].sym[k].NumberOfAuxSymbols) {
            const IMAGE_SYMBOL *y = &s_obj[i].sym[k];
            if (y->StorageClass != IMAGE_SYM_CLASS_EXTERNAL || y->SectionNumber <= 0 || !s_obj[i].at[y->SectionNumber - 1]) continue;
            ok = s_symbols < MAX_SYMBOLS;
            if (ok) name_of(&s_obj[i], y, s_sym[s_symbols].name), s_sym[s_symbols++].at = s_obj[i].at[y->SectionNumber - 1] + y->Value;
        }
    for (int i = 0; ok && i < s_objects; i++) ok = link_object(&s_obj[i]);
    for (int i = 0; i < s_objects; i++) free(s_obj[i].b), free(s_obj[i].at);
    if (!ok || !VirtualProtect(mem, code, PAGE_EXECUTE_READ, &was)) { fprintf(stderr, "native: not used\n"); return; }
    FlushInstructionCache(GetCurrentProcess(), mem, code);
    *(void **)&s_guard = find("cyc_native_prg_guard_available");
    *(void **)&s_code = find("cyc_native_prg_code_byte");
    *(void **)&s_run = find("cyc_native_run");
    *(void **)&s_has = s_guard && s_code && s_run ? find("cyc_native_has") : NULL;
    fprintf(stderr, "native: the game compiled here, %u KB\n", (unsigned)(all / 1024));
}

static void once(void) { static bool done; if (!done) { done = true; load(); } }

bool cyc_native_has(uint16_t a) { once(); return s_has && s_has(a); }
bool cyc_native_prg_guard_available(void) { once(); return s_guard && s_guard(); }
bool cyc_native_prg_code_byte(uint32_t o) { once(); return s_code && s_code(o); }
void cyc_native_run(void) { s_run(); }

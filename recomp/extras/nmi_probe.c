/* nmi_probe.c - log which instruction every NMI interrupts.
 *
 * Hook site "kunz.nmi-probe" (game.toml) is the NMI vector target $FF7C. The
 * callback runs at that instruction boundary, after the CPU pushed PC and P,
 * so S+2/S+3 hold the interrupted PC. One line per NMI:
 *     <frame> <interrupted PC> <S after the push> <CPU cycle count>
 * Read-only: returns 0, touches no memory.
 */
#include "cyc_core.h"
#include "cyc_mod.h"
#include "kunz_extras.h"
#include "mod_function_hooks.h"

#include <stdio.h>
#include <stdlib.h>

static FILE *s_log;
static unsigned long s_frame;

static int on_nmi(uint16_t addr)
{
    (void)addr;
    CycModRegs r;
    cyc_mod_regs(&r);
    uint8_t lo = cyc_mod_peek((uint16_t)(0x100 + ((r.s + 2) & 0xFF)));
    uint8_t hi = cyc_mod_peek((uint16_t)(0x100 + ((r.s + 3) & 0xFF)));
    if (s_log) fprintf(s_log, "%lu %04X %02X %llu\n", s_frame, (unsigned)(hi << 8 | lo), r.s,
                       (unsigned long long)cyc_cycle_count());
    return 0;
}

static void close_log(void) { if (s_log) fclose(s_log); s_log = NULL; }

bool kunz_nmi_probe_open(const char *path)
{
    if (!(s_log = fopen(path, "w"))) return false;
    atexit(close_log);
    return nes_mod_set_function_hook_enabled("kunz.nmi-probe", 1) != 0;
}

void kunz_nmi_probe_frame_end(void) { s_frame++; }

#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
static void __cdecl register_nmi_probe(void);
__declspec(allocate(".CRT$XCU")) void (__cdecl *register_nmi_probe_constructor)(void) = register_nmi_probe;
#pragma comment(linker, "/include:register_nmi_probe_constructor")
static void __cdecl register_nmi_probe(void)
#else
static void register_nmi_probe(void) __attribute__((constructor));
static void register_nmi_probe(void)
#endif
{
    if (!nes_mod_register_function_entry_plugin("kunz.nmi-probe", 0xFF7C, on_nmi))
        fprintf(stderr, "kunz: nmi-probe registration failed\n");
}

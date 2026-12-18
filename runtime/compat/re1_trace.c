/* re1_trace.c - pcrecomp's function-entry hook for a RECOMP_TRACE=1 build on Android
 * (pcrecomp's own recomp_trace.c is for Windows hosts). Only the options this project uses:
 *
 *   --poison ADDR   report every change of one guest dword, with the function entered just
 *                   after it and the 160 functions entered before (oldest first)
 *   --firsthit LO HI  the first entry to each function in [LO, HI)
 *   --argtrace VA   each entry to VA (first 40): four stack arguments and the saved registers
 *   --history VA    at the first entry to VA, the 200 functions entered before it
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"

uint32_t g_enter_trace[RECOMP_ENTER_SIZE];
uint32_t g_enter_idx;
void (*recomp_trace_extra)(uint32_t va);

static uint32_t g_poison, g_poison_last;
static int g_poison_hits;
static uint32_t g_fh_lo, g_fh_hi;
static uint8_t *g_fh_seen;
static uint32_t g_hist_va, g_arg_va;
static int g_arg_hits;

void recomp_trace_enter(uint32_t va) {
    g_enter_trace[g_enter_idx++ & (RECOMP_ENTER_SIZE - 1)] = va;
    if (g_poison) {
        uint32_t v = MEM32(g_poison);
        if (v != g_poison_last && g_poison_hits < 200) {
            g_poison_hits++;
            fprintf(stderr, "[poison] %08X: %08X -> %08X on entry to %06X; before:", g_poison, g_poison_last, v, va);
            for (int i = 161; i >= 2; i--) fprintf(stderr, " %06X", g_enter_trace[(g_enter_idx - (uint32_t)i) & (RECOMP_ENTER_SIZE - 1)]);
            fprintf(stderr, "\n");
            g_poison_last = v;
        }
    }
    if (g_fh_seen && va >= g_fh_lo && va < g_fh_hi && !g_fh_seen[va - g_fh_lo]) {
        g_fh_seen[va - g_fh_lo] = 1;
        fprintf(stderr, "[firsthit] %06X\n", va);
    }
    if (g_hist_va && va == g_hist_va) {
        g_hist_va = 0;
        fprintf(stderr, "[history] before %06X (oldest first):", va);
        for (int i = 201; i >= 2; i--) fprintf(stderr, " %06X", g_enter_trace[(g_enter_idx - (uint32_t)i) & (RECOMP_ENTER_SIZE - 1)]);
        fputc('\n', stderr);
    }
    if (g_arg_va && va == g_arg_va && g_arg_hits < 40) {
        g_arg_hits++;
        fprintf(stderr, "[argtrace] %06X from %06X: %08X %08X %08X %08X; ebx %08X esi %08X edi %08X ebp %08X\n", va,
                MEM32(g_esp), MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12), MEM32(g_esp + 16), g_ebx, g_esi, g_edi, g_ebp);
    }
    if (recomp_trace_extra) recomp_trace_extra(va);
}

void recomp_dump_trace(const char *why) {
    fprintf(stderr, "[trace] %s; last functions:", why ? why : "");
    for (int i = 1; i <= 32; i++) fprintf(stderr, " %06X", g_enter_trace[(g_enter_idx - (uint32_t)i) & (RECOMP_ENTER_SIZE - 1)]);
    fprintf(stderr, "\n");
}

int recomp_trace_arg(int argc, char **argv, int i) {
    if (!strcmp(argv[i], "--poison") && i + 1 < argc) {
        g_poison = (uint32_t)strtoul(argv[i + 1], NULL, 16);
        fprintf(stderr, "[trace] watching %08X\n", g_poison);
        return 2;
    }
    if (!strcmp(argv[i], "--firsthit") && i + 2 < argc) {
        g_fh_lo = (uint32_t)strtoul(argv[i + 1], NULL, 16), g_fh_hi = (uint32_t)strtoul(argv[i + 2], NULL, 16);
        if (g_fh_hi > g_fh_lo) g_fh_seen = calloc(g_fh_hi - g_fh_lo, 1);
        return 3;
    }
    if (!strcmp(argv[i], "--argtrace") && i + 1 < argc) {
        g_arg_va = (uint32_t)strtoul(argv[i + 1], NULL, 16);
        return 2;
    }
    if (!strcmp(argv[i], "--history") && i + 1 < argc) {
        g_hist_va = (uint32_t)strtoul(argv[i + 1], NULL, 16);
        return 2;
    }
    return 0;
}

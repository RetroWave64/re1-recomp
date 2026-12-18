/* re1_shims.c - the Windows calls Resident Evil makes that pcrecomp's win32hle does not answer.
 *
 * For a first boot: small answers for OpenFileMappingA, DebugBreak, SystemParametersInfoA and
 * acmMetrics, and MCI (the movies) answered "no device" for now, so the game skips its movies.
 */
#include <stdio.h>
#include <string.h>
#include "win32hle.h"

/* OpenFileMappingA(access, inherit, name): no other copy of the game has one. */
static void s_OpenFileMappingA(void) {
    fprintf(stderr, "[re1] OpenFileMappingA(%s)\n", A32(2) ? (const char *)APTR(2) : "-");
    RET(0, 3);
}

static void s_DebugBreak(void) {
    fprintf(stderr, "[re1] DebugBreak from %06X\n", g_cur_func);
    RET(0, 0);
}

/* SystemParametersInfoA(action, param, pv, winini): the work area is the 640x480 desktop. */
static void s_SystemParametersInfoA(void) {
    uint32_t action = A32(0), pv = A32(2);
    if (action == 0x30 && pv) {                     /* SPI_GETWORKAREA */
        MEM32(pv) = 0, MEM32(pv + 4) = 0, MEM32(pv + 8) = 640, MEM32(pv + 12) = 480;
    } else if (pv && (action == 0x10 || action == 0x72 || action == 0x26)) {
        MEM32(pv) = 0;                              /* SCREENSAVEACTIVE, SCREENSAVERRUNNING, ... off */
    }
    RET(1, 4);
}

/* acmMetrics(hao, uMetric, pMetric) */
static void s_acmMetrics(void) {
    uint32_t metric = A32(1), out = A32(2);
    fprintf(stderr, "[re1] acmMetrics(%u)\n", metric);
    if (out) MEM32(out) = metric == 0x32 ? 50 : 1;
    RET(0, 3);
}

const win32hle_shim re1_shims[] = {   /* the movies' MCI is re1_movie.c */
    { "OpenFileMappingA", s_OpenFileMappingA },
    { "DebugBreak", s_DebugBreak },
    { "SystemParametersInfoA", s_SystemParametersInfoA },
    { "acmMetrics", s_acmMetrics },
    { NULL, NULL },
};

/* RE1_MSGTRACE=1: at each MessageBoxA, the game function and the code addresses on the guest
 * stack (return addresses: where the message came from), then the box is answered OK. */
static void d_MessageBoxA(void) {
    fprintf(stderr, "[re1] MessageBoxA \"%s\" in %06X; stack:", A32(1) ? (const char *)APTR(1) : "", g_cur_func);
    for (uint32_t i = 0, n = 0; i < 256 && n < 16; i++) {
        uint32_t v = MEM32(g_esp + 4 * i);
        if (v >= 0x401000 && v < 0x4AF000) fprintf(stderr, " %06X", v), n++;
    }
    uint32_t m = MEM32(0xAC4028);                   /* the game's renderer (MarniSystem) */
    fprintf(stderr, "\n[re1] renderer %08X", m);
    if (m) fprintf(stderr, " ready %u mode %u +74 %u", MEM32(m + 0x3C), MEM32(m + 0x30C), MEM32(m + 0x74));
    fprintf(stderr, "\n");
    RET(1, 4);
}

/* Diagnostics, registered ahead of win32hle's own when asked for. */
const win32hle_shim re1_diag_shims[] = {
    { "MessageBoxA", d_MessageBoxA },
    { NULL, NULL },
};

/* Registered ahead of win32hle's own (the first registered name wins). */
const win32hle_shim re1_early_shims[] = {
    { NULL, NULL },
};

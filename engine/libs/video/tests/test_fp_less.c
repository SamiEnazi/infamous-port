/*
 * The pixel programs' cheaper forms that must give the same picture (rsx_fp_decompiler.c, rsx_shader_spirv.cpp): one small
 * program (a filtered shadow lookup, saturate, MIN, MAX) as text and as the SPIR-V the Vulkan backend gets.
 *   RSX_FP_SHADOW_GATHER  0: four samples; 1: one gather; 2: both and the look whether they agree
 *   RSX_FP_NAN_NCLAMP     with RSX_FP_NAN_MODE=rsx: NClamp, NMin and NMax in the three helpers, and in them alone
 * and its bindless twin in every PS3_VK_FP_WAVE mode. The switches are read once, so one run is one setting:
 *     test_fp_less <gather 0|1|2> <old|rsx> <nclamp 0|1> [file for the text]
 * No GPU, no game.
 *     python -I test_fp_less_win.py
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rsx_fp_decompiler.h"
#include "rsx_shader_spirv.h"
#include "../vk_bindless_hlsl.h"

static int s_fail, s_pass;
static void ok(const char* what, int cond, const char* text)
{
    if (cond) { s_pass++; return; }
    s_fail++;
    printf("[FAIL] %s\n", what);
    if (text) printf("---- HLSL ----\n%s\n--------------\n", text);
}

/* a host word in the guest's order (rsx_fp_read_word: big-endian load, halves swapped) */
static void put(u8* p, u32 h)
{
    const u32 v = (h << 16) | (h >> 16);
    p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v;
}
#define OPC(x)   ((u32)(x) << 24)
#define ALL      (0xFu << 9)
#define SAT      (1u << 31)
#define REG(i)   ((u32)(i) << 1)
#define TC0      (4u << 13)
#define SWZ      ((0u << 9) | (1u << 11) | (2u << 13) | (3u << 15))
#define ALWAYS   ((7u << 18) | (0u << 21) | (1u << 23) | (2u << 25) | (3u << 27))
#define TEMP(i)  ((u32)(i) << 2)
static u32 ins(u8* p, u32 w0, u32 a, u32 b) { put(p, w0); put(p + 4, a | SWZ | ALWAYS); put(p + 8, b | SWZ); put(p + 12, 0); return 16; }

static u32 s_spv[1 << 18];
/* how often each thing stands in a module; -1 words: it did not compile */
typedef struct { int words; u32 version; int gather, sample, first, ballot, ext[96]; } counts;
static counts compile(const char* hlsl, const char* what)
{
    counts c;
    u32 n = 0;
    char log[4096] = { 0 };
    memset(&c, 0, sizeof c);
    if (rsx_hlsl_to_spirv(hlsl, RSX_SHADER_STAGE_FRAGMENT, s_spv, (u32)(sizeof s_spv / sizeof s_spv[0]), &n, log, sizeof log) || !n) {
        printf("  %s: glslang: %s\n", what, log);
        c.words = -1;
        return c;
    }
    c.words = (int)n; c.version = s_spv[1];
    for (u32 i = 5; i < n && s_spv[i] >> 16; i += s_spv[i] >> 16) {
        const u32 op = s_spv[i] & 0xFFFFu;
        if (op == 96) c.gather++;
        if (op == 88) c.sample++;
        if (op == 338) c.first++;                                  /* OpGroupNonUniformBroadcastFirst */
        if (op == 17 && s_spv[i + 1] == 64) c.ballot = 1;          /* GroupNonUniformBallot */
        if (op == 12 && s_spv[i + 4] < 96) c.ext[s_spv[i + 4]]++;
    }
    return c;
}

int main(int argc, char** argv)
{
    if (argc < 4) return 2;
    const int gather = atoi(argv[1]), rsx = !strcmp(argv[2], "rsx"), ncl = rsx && atoi(argv[3]);
    static char e[3][64];
    snprintf(e[0], sizeof e[0], "RSX_FP_SHADOW_GATHER=%s", argv[1]);
    snprintf(e[1], sizeof e[1], "RSX_FP_NAN_MODE=%s", argv[2]);
    snprintf(e[2], sizeof e[2], "RSX_FP_NAN_NCLAMP=%s", argv[3]);
    for (int i = 0; i < 3; i++) putenv(e[i]);

    u8 uc[256];
    u32 at = 0, nc = 0;
    memset(uc, 0, sizeof uc);
    at += ins(uc + at, OPC(0x17) | ALL | REG(1) | TC0, 1u, 0);                              /* TEX r1, tc0, unit 0 */
    at += ins(uc + at, OPC(0x08) | ALL | REG(2) | TC0, TEMP(1), 1u);                        /* MIN r2, r1, tc0 */
    at += ins(uc + at, OPC(0x09) | ALL | REG(3) | TC0, TEMP(2), 1u);                        /* MAX r3, r2, tc0 */
    at += ins(uc + at, OPC(0x03) | ALL | REG(0) | TC0 | SAT | 1u, TEMP(3), TEMP(1));        /* ADD_sat r0, r3, r1, end */
    rsx_fp_shadow_desc sh[16];
    memset(sh, 0, sizeof sh);
    rsx_fp_shadow_desc_from_texture(&sh[0], 0xB0, 2, 0, 1, 0x02020000, 3u << 28, 0x80000000u);
    ok("the unit is a filtered shadow lookup", sh[0].enabled == 1 && sh[0].linear, NULL);
    static char fs[65536];
    ok("decompiles", rsx_fp_decompile_buffered_shadow_ex(uc, at, 0x40u, 0, sh, fs, sizeof fs, &nc) > 0, NULL);
    if (argc > 4) { FILE* f = fopen(argv[4], "wb"); if (f) { fputs(fs, f); fclose(f); } }

    const counts c = compile(fs, "program");
    printf("gather %d, NaN rules %s%s: %d words, %d gathers, %d samples, FClamp/FMin/FMax %d/%d/%d, NClamp/NMin/NMax %d/%d/%d\n", gather, argv[2],
           ncl ? " with NClamp" : "", c.words, c.gather, c.sample, c.ext[43], c.ext[37], c.ext[40], c.ext[81], c.ext[79], c.ext[80]);
    ok("compiles", c.words > 0, fs);
    ok("SPIR-V 1.0", c.version == 0x00010000u, NULL);
    ok("gathers", c.gather == (gather != 0), fs);
    ok("point samples", c.sample == (gather == 1 ? 0 : 4), fs);
    ok("the check's mark only in mode 2", (strstr(fs, "(float4)8.0") != NULL) == (gather == 2), fs);
    ok("the filter is the same", strstr(fs, "lerp(lerp(c0, c1, fraction.x), lerp(c2, c3, fraction.x), fraction.y)") != NULL, fs);
    ok("NClamp, NMin and NMax once each, or none", c.ext[81] == ncl && c.ext[79] == ncl && c.ext[80] == ncl, fs);
    ok("the lookup's own saturate stays a plain one", c.ext[43] == (ncl ? 1 : 2) && c.ext[37] == !ncl && c.ext[40] == !ncl, fs);
    ok("no bit tests left with NClamp", (strstr(fs, "_rsx_nan4") != NULL) == (rsx && !ncl), fs);

    /* the bindless twin, constants by pixel and by wave */
    char* first = NULL;
    for (int w = 0; w < 4; w++) {
        char t[64];
        s_bl_wave = w;
        char* tw = vk_bl_fs_hlsl(fs, 16384u, 2048u);
        snprintf(t, sizeof t, "bindless twin, wave mode %d", w);
        ok(t, tw != NULL, fs);
        if (!tw) continue;
        const counts k = compile(tw, t);
        ok(t, k.words > 0 && k.gather == c.gather && k.sample == c.sample && k.ext[81] == c.ext[81], tw);
        ok("SPIR-V 1.3 and ballot only with a wave mode", w ? k.version == 0x00010300u && k.ballot && k.first == 2 : k.version == 0x00010000u && !k.ballot && !k.first, tw);
        ok("another text for another mode", !w || strcmp(tw, first), tw);
        if (!w) first = tw; else free(tw);
    }
    free(first);
    printf("%d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}

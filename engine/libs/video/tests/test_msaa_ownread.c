/*
 * PS3RECOMP_MSAA_OWNREAD: a program that reads its own target at its own pixel, in its multisampled form (vk_msaa_own_hlsl.h).
 * The engine's own rewrites make the text (framebuffer fetch, alpha test, alpha to coverage, depth export), glslang makes SPIR-V
 * of it as the Vulkan backend does, and the SPIR-V must say what vk_msaa.inc's descriptor set and render pass offer: run once
 * a sample, the target at set 1 and binding 16 + K, a multisampled texture (mode 1) or a multisampled input attachment (mode 2).
 * No GPU, no game.
 *     python -I test_msaa_ownread_win.py
 */
#include "rsx_fp_decompiler.h"
#include "rsx_shader_spirv.h"
#include "vk_msaa_own_hlsl.h"

static int s_fail, s_pass;
static void ok(const char* what, int cond, const char* hlsl)
{
    if (cond) { s_pass++; printf("[PASS] %s\n", what); return; }
    s_fail++;
    printf("[FAIL] %s\n", what);
    if (hlsl) printf("---- HLSL ----\n%s\n--------------\n", hlsl);
}

/* a program as the decompiler writes one: unit 0 a texture, unit 3 (and 5) the picture it draws into, at the pixel it draws */
static void build(char* out, size_t cap, int targets, int own2)
{
    size_t n = (size_t)snprintf(out, cap,
        "struct PSInput {\n    float4 position : SV_POSITION; float4 col0 : COLOR0; float4 tc0 : TEXCOORD0; float4 tc1 : TEXCOORD1;\n};\n"
        "#define _rsx_inv_w(p) ((p).w)\n"
        "Texture2D    rsx_tex[16] : register(t0);\nSamplerState rsx_samp[16] : register(s0);\n"
        "cbuffer PSConstants : register(b1) {\n    float4 fp_constants[2];\n    float4 fp_alpha;\n};\n"
        "#define _rsx_wpos(p) float4((p).x * fp_alpha.w, (p).y * fp_alpha.w, (p).zw)\n");
    if (targets > 1) {
        n += (size_t)snprintf(out + n, cap - n, "struct PSOutput {\n");
        for (int t = 0; t < targets; t++) n += (size_t)snprintf(out + n, cap - n, "    float4 t%d : SV_TARGET%d;\n", t, t);
        n += (size_t)snprintf(out + n, cap - n, "};\nPSOutput main(PSInput input) {\n");
    } else n += (size_t)snprintf(out + n, cap - n, "float4 main(PSInput input) : SV_TARGET {\n");
    n += (size_t)snprintf(out + n, cap - n,
        "    float4 r[4];\n"
        "    r[1] = (float4)0; r[2] = (float4)0;\n"
        "    r[0] = rsx_tex[0].Sample(rsx_samp[0], (input.tc0).xy);\n"
        "    r[1] = rsx_tex[3].Sample(rsx_samp[3], (((input.tc1 * _rsx_inv_w(input.position))).xyzw).xy);\n");
    if (own2) n += (size_t)snprintf(out + n, cap - n, "    r[2] = rsx_tex[5].Sample(rsx_samp[5], (((input.tc1 * _rsx_inv_w(input.position))).xyzw).xy);\n");
    n += (size_t)snprintf(out + n, cap - n, "    r[0] = r[0] * r[1] + r[2] + rsx_tex[6].Load(int3(int2(input.position.xy), 0)) + _rsx_wpos(input.position);\n");
    if (targets > 1) {
        n += (size_t)snprintf(out + n, cap - n, "    PSOutput _out;\n");
        for (int t = 0; t < targets; t++) n += (size_t)snprintf(out + n, cap - n, "    float4 _o%d = r[%d];\n    _out.t%d = (_o%d == _o%d) ? _o%d : (float4)0;\n", t, t, t, t, t, t);
        snprintf(out + n, cap - n, "    return _out;\n}\n");
    } else snprintf(out + n, cap - n, "    float4 _o = r[0];\n    return (_o == _o) ? _o : (float4)0;\n}\n");
}

typedef struct { int persample, sampleid, sampled, input, bad_ms, mask, depth; unsigned at; } facts;     /* at: bit K = attachment K is at set 1, binding 16 + K */
static int look(const char* hlsl, const char* what, facts* f)
{
    static u32 w[1 << 18];
    static struct { u32 set, bind, idx; int has_set, has_idx; u32 type, ptr, dim, ms, smp; int image; } id[1 << 16];
    u32 n = 0;
    char log[4096] = { 0 };
    memset(f, 0, sizeof *f); memset(id, 0, sizeof id);
    if (rsx_hlsl_to_spirv(hlsl, RSX_SHADER_STAGE_FRAGMENT, w, (u32)(sizeof w / 4), &n, log, sizeof log) || n < 6) { printf("  %s: glslang: %s\n", what, log); return 0; }
    for (u32 i = 5; i < n; i += w[i] >> 16) {
        const u32 op = w[i] & 0xFFFFu, len = w[i] >> 16, *a = w + i + 1;
        if (!len) return 0;
        if (op == 17 && a[0] == 35) f->persample = 1;                       /* OpCapability SampleRateShading */
        if (op == 71 && a[0] < 65536u) {                                    /* OpDecorate */
            if (a[1] == 34) { id[a[0]].set = a[2]; id[a[0]].has_set = 1; }
            if (a[1] == 33) id[a[0]].bind = a[2];
            if (a[1] == 43) { id[a[0]].idx = a[2]; id[a[0]].has_idx = 1; }
            if (a[1] == 11 && a[2] == 18) f->sampleid = 1;
            if (a[1] == 11 && a[2] == 20) f->mask = 1;
            if (a[1] == 11 && a[2] == 22) f->depth = 1;
        }
        if (op == 25 && a[0] < 65536u) { id[a[0]].image = 1; id[a[0]].dim = a[2]; id[a[0]].ms = a[5]; id[a[0]].smp = a[6]; }     /* OpTypeImage */
        if (op == 32 && a[0] < 65536u) id[a[0]].ptr = a[2];                 /* OpTypePointer */
        if (op == 59 && a[1] < 65536u && a[0] < 65536u && id[a[1]].has_set && id[a[1]].set == 1u) {      /* OpVariable */
            const u32 t = id[a[0]].ptr;
            if (t >= 65536u || !id[t].image) return 0;
            if (!id[t].ms) f->bad_ms = 1;
            if (id[t].dim == 6u && id[t].smp == 2u) { f->input++; if (!id[a[1]].has_idx || id[a[1]].idx != id[a[1]].bind - RSX_SPIRV_TEXTURE_BINDING) f->bad_ms = 1; }
            else if (id[t].dim == 1u && id[t].smp == 1u) f->sampled++;
            else f->bad_ms = 1;
            if (id[a[1]].bind >= RSX_SPIRV_TEXTURE_BINDING && id[a[1]].bind < RSX_SPIRV_TEXTURE_BINDING + 4u) f->at |= 1u << (id[a[1]].bind - RSX_SPIRV_TEXTURE_BINDING);
        }
    }
    return 1;
}

int main(void)
{
    static char h[65536];
    static const char* const form[4] = { "plain", "alpha test", "alpha to coverage", "depth export" };
    for (int targets = 1; targets <= 3; targets += 2)
        for (int own2 = 0; own2 <= (targets > 1); own2++)
            for (int fm = 0; fm < 4; fm++) {
                char t[160];
                u8 att[16] = { 0 }, sel[16][4];
                u32 applied = 0;
                const u32 units = own2 ? 0x28u : 0x08u;
                for (int u = 0; u < 16; u++) for (int c = 0; c < 4; c++) sel[u][c] = (u8)c;
                att[3] = targets > 1 ? 2 : 0; att[5] = 0;
                build(h, sizeof h, targets, own2);
                /* (the engine's order: the tests of the output, then the fetch) */
                rsx_fp_alpha_aa_set(0, fm == 2);
                if (fm == 1 || fm == 2) rsx_fp_apply_alpha_test_buffered(h, sizeof h, 0x0206u);
                if (fm == 2) ok("alpha to coverage applied", rsx_fp_apply_alpha_aa(h, sizeof h, 0x0206u, 0) == 1, h);
                if (fm == 3) ok("depth export applied", rsx_fp_apply_depth_export(h, sizeof h) >= 0, h);
                rsx_fp_apply_fbfetch(h, sizeof h, units, att, sel, &applied);
                snprintf(t, sizeof t, "%d target(s), %d read, %s: the engine's fetch form", targets, own2 + 1, form[fm]);
                if (targets == 1 && fm == 3) { ok("one target and its own depth: the engine makes no fetch form of it", !applied, h); continue; }
                ok(t, applied == units && strstr(h, "SubpassInput<"), h);
                const u32 at = (1u << att[3]) | (own2 ? 1u << att[5] : 0u);
                for (int mode = 1; mode <= 2; mode++) {
                    facts f;
                    char* const o = vk_ms_own_hlsl(h, mode);
                    snprintf(t, sizeof t, "%d target(s), %d read, %s, mode %d: has a form", targets, own2 + 1, form[fm], mode);
                    ok(t, o != NULL, h);
                    if (!o) continue;
                    snprintf(t, sizeof t, "%d target(s), %d read, %s, mode %d", targets, own2 + 1, form[fm], mode);
                    const int made = look(o, t, &f);
                    printf("  sample rate %d, sample id %d, textures %d, input attachments %d, set 1 mask %X, sample mask %d, depth %d\n",
                           f.persample, f.sampleid, f.sampled, f.input, f.at, f.mask, f.depth);
                    ok(t, made && f.persample && f.sampleid && !f.bad_ms && f.at == at && (mode == 1 ? f.sampled == own2 + 1 && !f.input : f.input == own2 + 1 && !f.sampled) &&
                          f.mask == (fm == 2) && f.depth == (fm == 3), o);
                    if (targets == 1 && fm == 2) printf("---- sample (mode %d) ----\n%s\n", mode, o);
                    free(o);
                }
            }
    /* what has no such form is said so */
    build(h, sizeof h, 1, 0);
    ok("a program that reads no target of its own: none", vk_ms_own_hlsl(h, 1) == NULL, h);
    ok("no such mode: none", vk_ms_own_hlsl("SubpassInput<float4>", 0) == NULL && vk_ms_own_hlsl(NULL, 1) == NULL, NULL);
    printf("%d passed, %d failed\n", s_pass, s_fail);
    return s_fail != 0;
}

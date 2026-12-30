/* PS3RECOMP_MSAA_OWNREAD: the multisampled form of a program that reads its own target at its own pixel.
 *
 * The engine writes such a program with a subpass input (rsx_fp_apply_fbfetch: "SubpassInput<float4> _rsx_attK", read by
 * "_rsx_attK.SubpassLoad()"). In a multisampled pass the target's picture is in its twin, one value a sample, and the draw's
 * program has to run once a sample and read its own: the mean of a pixel's samples would mix in what the other side of an edge
 * holds, and two triangles of one draw that share a pixel would read each other's half-written mean. A sample belongs to one
 * triangle at a time, so nothing is read there that another part of the same draw may be writing.
 *
 *   mode 1: the twin as a multisampled texture, in the layout for reading what is drawn into (VK_EXT_attachment_feedback_loop_layout);
 *   mode 2: the twin as a multisampled input attachment (Vulkan 1.0, the images in the general layout).
 *
 * A program that asks for its sample's number is run once a sample, and then the pixel's position is that of the sample. What the
 * program does with the position (reads other pictures of the screen's size, the guest's WPOS) means the pixel: its centre is put back.
 *
 * No Vulkan and no state here: vk_msaa.inc uses it and tests/test_msaa_ownread.c feeds it the engine's texts and looks at the SPIR-V. */
#ifndef VK_MSAA_OWN_HLSL_H
#define VK_MSAA_OWN_HLSL_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* malloc'd; NULL: not a text of that form (its draws read copies, as before) */
static char* vk_ms_own_hlsl(const char* hlsl, int mode)
{
    static const char entry[] = " main(PSInput input";
    static const char decl[] = "[[vk::input_attachment_index(%u)]] SubpassInput<float4> _rsx_att%u;\n";
    if (!hlsl || (mode != 1 && mode != 2) || strstr(hlsl, "_rsx_own_") || strstr(hlsl, "SV_SampleIndex")) return NULL;
    const char* const m = strstr(hlsl, entry);
    if (!m) return NULL;
    const char* const args = m + sizeof entry - 1;
    const char* const body = strchr(args, '{');
    if ((*args != ')' && *args != ',') || !body || strstr(args, entry)) return NULL;
    char d[4][96], l[4][32];
    const char* first = NULL;
    for (unsigned k = 0; k < 4u; k++) {
        snprintf(d[k], sizeof d[k], decl, k, k);
        snprintf(l[k], sizeof l[k], "_rsx_att%u.SubpassLoad()", k);
        const char* const at = strstr(hlsl, d[k]);
        if (at && (!first || at < first)) first = at;
    }
    if (!first || first > m) return NULL;
    size_t loads = 0;
    for (const char* q = hlsl; (q = strstr(q, ".SubpassLoad()")) != NULL; q += 14) loads++;
    if (!loads) return NULL;
    char* const out = (char*)malloc(strlen(hlsl) + loads * 32u + 1024u);     /* (a load grows by less than 32, all the rest by less than 1024) */
    if (!out) return NULL;
    size_t o = 0;
    for (const char* q = hlsl; *q; ) {
        if (q == first) o += (size_t)sprintf(out + o, "static int2 _rsx_own_p;\nstatic int _rsx_own_s;\n");
        if (q == args) o += (size_t)sprintf(out + o, ", uint _rsx_own_i : SV_SampleIndex");
        unsigned k = 4;
        if (*q == '[')      { for (k = 0; k < 4u && strncmp(q, d[k], strlen(d[k])); k++) { } }
        if (k < 4u) {
            o += (size_t)(mode == 1 ? sprintf(out + o, "[[vk::binding(%u, 1)]] Texture2DMS<float4> _rsx_att%u;\n", k, k)
                                    : sprintf(out + o, "[[vk::input_attachment_index(%u)]] [[vk::binding(%u, 1)]] SubpassInputMS<float4> _rsx_att%u;\n", k, k, k));
            q += strlen(d[k]);
            continue;
        }
        if (*q == '_') for (k = 0; k < 4u && strncmp(q, l[k], strlen(l[k])); k++) { }
        if (k < 4u) {
            o += (size_t)sprintf(out + o, mode == 1 ? "_rsx_att%u.Load(_rsx_own_p, _rsx_own_s)" : "_rsx_att%u.SubpassLoad(_rsx_own_s)", k);
            q += strlen(l[k]);
            continue;
        }
        out[o++] = *q;
        if (q++ == body)
            o += (size_t)sprintf(out + o, "\n    _rsx_own_s = (int)_rsx_own_i; _rsx_own_p = int2(input.position.xy);\n"
                                          "    input.position.xy = floor(input.position.xy) + 0.5;");
    }
    out[o] = 0;
    if (strstr(out, "SubpassInput<") || strstr(out, "SubpassLoad()")) { free(out); return NULL; }   /* a form not known here */
    return out;
}

#endif

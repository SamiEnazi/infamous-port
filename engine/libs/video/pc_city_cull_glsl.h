/* pc_city_cull_glsl.h -- the city culling's compute shaders (pc_city_cull.c; tests/test_pc_city_cull.c). Vulkan 1.0
 * GLSL: no subgroups, no extensions, groups of 64 (one wave on GCN, two to four on Intel, two on NVIDIA).
 *
 * THE COMPACTION. The pass's slots are sorted by draw group. CULL writes one bit per slot, in one bit array per distance
 * band. SUM and BLOCKS turn the bits into ranks (how many are set before a word). GROUPS reads each group's counts off
 * the ranks at its two ends. EMIT gives a visible slot the place  group start + nearer bands + its rank in its band .
 * No atomic append: the same visible set always gives the same order, so surfaces at equal depth never flicker. */
#ifndef PC_CITY_CULL_GLSL_H
#define PC_CITY_CULL_GLSL_H

/* WORK, PYR: "coherent " where one dispatch reads what another invocation of it wrote there */
#define CITY_GLSL_HEAD_Q(WORK, PYR) \
"#version 450\n" \
"struct Mesh { uint first_index, index_count; int vertex_offset; uint material; vec4 sphere; vec3 box_min; uint lod_group; vec3 box_max; uint flags; };\n" \
"struct Inst { vec4 r0, r1, r2; uint mesh, flags; float fade_near, fade_far; };\n" \
"layout(std140, set = 0, binding = 0) uniform V_ { vec4 row[4]; vec4 plane[12]; vec4 cam, eye, port, misc, band; uvec4 a, b, c, p; uvec4 lvl[4]; uvec4 o; } V;\n" \
"layout(std430, set = 0, binding = 1) readonly buffer B1 { Mesh mesh[]; };\n" \
"layout(std430, set = 0, binding = 2) readonly buffer B2 { Inst inst[]; };\n" \
"layout(std430, set = 0, binding = 3) readonly buffer B3 { uvec2 slot[]; };\n" \
"layout(std430, set = 0, binding = 4) readonly buffer B4 { uvec4 grp[]; };\n" \
"layout(std430, set = 0, binding = 5) " WORK "buffer B5 { uint work[]; };\n" \
"layout(std430, set = 0, binding = 6) writeonly buffer B6 { uint cmd[]; };\n" \
"layout(std430, set = 0, binding = 7) writeonly buffer B7 { uint vis[]; };\n" \
"layout(std430, set = 0, binding = 8) writeonly buffer B8 { uint cnt[]; };\n" \
"layout(std430, set = 0, binding = 9) buffer B9 { uint seen[]; };\n" \
"layout(std430, set = 0, binding = 10) " PYR "buffer B10 { float pyr[]; };\n" \
"layout(set = 1, binding = 0) uniform sampler2D dep;\n" \
"layout(push_constant) uniform PC_ { uint round, base; } pc;\n" \
"const uint BANDS = 4u;\n"
#define CITY_GLSL_HEAD CITY_GLSL_HEAD_Q("", "")

/* city_cull_one (pc_city_cull.c) is this test() in C: keep them the same. FIRST: what is known before anything of the part
 * is read; HIDE: when it is held against the pyramid. It ends with its band known, what a round makes of that follows */
#define CITY_CULL_TEST(FIRST, HIDE) \
"layout(local_size_x = 64) in;\n" \
"shared uint s_bits[8];\n" \
"uint level_at(uint l) { return V.lvl[l >> 2u][l & 3u]; }\n" \
"bool hidden(vec2 lo, vec2 hi, float znear) {\n" \
"    ivec2 top = ivec2(V.p.zw) - 1;\n" \
"    ivec2 t0 = clamp(ivec2(floor(clamp(lo - V.misc.y, vec2(-1.0), vec2(65535.0)))), ivec2(0), top) >> 2;\n" \
"    ivec2 t1 = clamp(ivec2(floor(clamp(hi + V.misc.y, vec2(-1.0), vec2(65535.0)))), ivec2(0), top) >> 2;\n" \
"    int ext = max(t1.x - t0.x, t1.y - t0.y);\n" \
"    int l = ext <= 1 ? 0 : findMSB(uint(ext));\n" \
"    if ((t1.x >> l) - (t0.x >> l) > 1 || (t1.y >> l) - (t0.y >> l) > 1) l++;\n" \
"    if (l >= int(V.c.w)) return false;\n" \
"    t0 >>= l; t1 >>= l;\n" \
"    int w = int((V.p.x + (1u << l) - 1u) >> l), at = int(level_at(uint(l)));\n" \
"    float f = max(max(pyr[at + t0.y * w + t0.x], pyr[at + t0.y * w + t1.x]), max(pyr[at + t1.y * w + t0.x], pyr[at + t1.y * w + t1.x]));\n" \
"    return znear > f + 5e-7;\n" \
"}\n" \
"int test(uint id) {\n" \
"    if (id >= V.b.w) return -1;\n" FIRST \
"    Inst I = inst[id];\n" \
/* the list says what is in the pass (a record that left the registry since is still this generation's); only the game's \
 * own hiding is read here */ \
"    if ((I.flags & 2u) != 0u || I.mesh >= V.b.z) return -1;\n" \
"    Mesh M = mesh[I.mesh];\n" \
"    if (M.index_count == 0u) return -1;\n" \
"    vec3 org = vec3(I.r0.w, I.r1.w, I.r2.w);\n" \
/* the distance range */ \
"    vec3 S = vec3(dot(I.r0.xyz, M.sphere.xyz), dot(I.r1.xyz, M.sphere.xyz), dot(I.r2.xyz, M.sphere.xyz)) + (org - V.eye.xyz);\n" \
"    S.z *= V.cam.w;\n" \
"    float d2 = dot(S, S), fn = I.fade_near < V.band.w ? 0.0 : I.fade_near * V.eye.w, ff = I.fade_far < V.band.w ? 0.0 : I.fade_far * V.eye.w;\n" \
"    if ((fn > 0.0 && d2 < fn * fn) || (ff < 1e18 && d2 >= ff * ff)) return -1;\n" \
/* the box, relative to the camera: centre C, half axes A0 A1 A2 */ \
"    vec3 c = 0.5 * (M.box_min + M.box_max), h = 0.5 * (M.box_max - M.box_min);\n" \
"    vec3 C = vec3(dot(I.r0.xyz, c), dot(I.r1.xyz, c), dot(I.r2.xyz, c)) + (org - V.cam.xyz);\n" \
"    vec3 A0 = vec3(I.r0.x, I.r1.x, I.r2.x) * h.x, A1 = vec3(I.r0.y, I.r1.y, I.r2.y) * h.y, A2 = vec3(I.r0.z, I.r1.z, I.r2.z) * h.z;\n" \
/* the pass's smallest size: by the object's class, else by this box's own diagonal in the world */ \
"    uint size = (I.flags >> 3u) & 31u;\n" \
"    vec3 e = abs(A0) + abs(A1) + abs(A2);\n" \
"    if (size != 0u ? size <= V.o.w : 4.0 * dot(e, e) < V.misc.w) return -1;\n" \
"    float pad = 1e-6 * (abs(C.x) + abs(C.y) + abs(C.z));\n" \
"    for (uint k = 0u; k < V.b.x; k++) {\n" \
"        vec4 n = V.plane[k];\n" \
"        if (dot(n.xyz, C) + n.w + abs(dot(n.xyz, A0)) + abs(dot(n.xyz, A1)) + abs(dot(n.xyz, A2)) + pad < 0.0) return -1;\n" \
"    }\n" \
/* its corners on screen */ \
"    vec4 cc = vec4(dot(V.row[0], vec4(C, 1.0)), dot(V.row[1], vec4(C, 1.0)), dot(V.row[2], vec4(C, 1.0)), dot(V.row[3], vec4(C, 1.0)));\n" \
"    vec4 a0 = vec4(dot(V.row[0].xyz, A0), dot(V.row[1].xyz, A0), dot(V.row[2].xyz, A0), dot(V.row[3].xyz, A0));\n" \
"    vec4 a1 = vec4(dot(V.row[0].xyz, A1), dot(V.row[1].xyz, A1), dot(V.row[2].xyz, A1), dot(V.row[3].xyz, A1));\n" \
"    vec4 a2 = vec4(dot(V.row[0].xyz, A2), dot(V.row[1].xyz, A2), dot(V.row[2].xyz, A2), dot(V.row[3].xyz, A2));\n" \
"    float wmin = cc.w - abs(a0.w) - abs(a1.w) - abs(a2.w), key = max(wmin, 0.0);\n" \
"    bool occluded = false;\n" \
"    if (wmin > 1e-4) {\n" \
"        vec3 mn = vec3(1e30), mx = vec3(-1e30);\n" \
"        for (uint k = 0u; k < 8u; k++) {\n" \
"            vec4 q = cc + ((k & 1u) != 0u ? a0 : -a0) + ((k & 2u) != 0u ? a1 : -a1) + ((k & 4u) != 0u ? a2 : -a2);\n" \
"            vec3 s = q.xyz / max(q.w, 1e-4);\n" \
"            mn = min(mn, s); mx = max(mx, s);\n" \
"        }\n" \
"        if (V.b.y != 0u) key = mn.z;\n" \
"        vec2 lo = V.port.xy + (mn.xy * 0.5 + 0.5) * V.port.zw - 0.01, hi = V.port.xy + (mx.xy * 0.5 + 0.5) * V.port.zw + 0.01;\n" \
/* a triangle colours a pixel only over one of its sample points: a box between the sample lines draws nothing */ \
"        vec2 l0 = V.misc.z > 1.0 ? lo * V.misc.z : lo - 0.5, l1 = V.misc.z > 1.0 ? hi * V.misc.z : hi - 0.5;\n" \
"        if (floor(l1.x) < ceil(l0.x) || floor(l1.y) < ceil(l0.y)) return -1;\n" \
"        if (max(hi.x - lo.x, hi.y - lo.y) < V.misc.x) return -1;\n" \
"        if (" HIDE ") occluded = hidden(lo, hi, mn.z);\n" \
"    }\n" \
"    int band = key >= V.band.z ? 3 : key >= V.band.y ? 2 : key >= V.band.x ? 1 : 0;\n"

/* THE FIRST WAY (PS3_PC_CITY_CULL3=0, PS3_PC_CITY_ONECULL=0): five steps, a cull for each mark */
static const char CITY_CULL_GLSL[] = CITY_GLSL_HEAD
CITY_CULL_TEST("", "pc.round == 2u")
"    if (pc.round == 0u) return band;\n"
"    uint was = seen[id];\n"
"    if (pc.round == 1u) return was != 0u ? band : -1;\n"
"    uint now = occluded ? 0u : 1u;\n"
"    if (now != was) seen[id] = now;\n"
"    return (now != 0u && was == 0u) ? band : -1;\n"
"}\n"
"void main() {\n"
"    uint i = gl_LocalInvocationIndex, s = gl_GlobalInvocationID.x;\n"
"    if (i < 8u) s_bits[i] = 0u;\n"
"    barrier();\n"
"    if (s < V.a.y) {\n"
"        int b = test(slot[V.a.x + s].x);\n"
"        if (b >= 0) atomicOr(s_bits[uint(b) * 2u + (i >> 5u)], 1u << (i & 31u));\n"
"    }\n"
"    barrier();\n"
"    if (i < 8u) work[(i >> 1u) * V.c.x + gl_WorkGroupID.x * 2u + (i & 1u)] = s_bits[i];\n"
"    if (i == 8u && gl_WorkGroupID.x == 0u) work[BANDS * V.c.x] = 0u;\n"     /* the end mark: the last group's end rank */
"}\n";

/* ONE CULL FOR ALL MARKS of a picture (V.c.z: 0 = no, 1, 2 = PS3_PC_CITY_ONECULL). They have one view; what is drawn at a further one
 * (its group's bit 2, CITY_GROUP_ELSEWHERE) is not looked at in round 1, and round 2 lets all of it through that is in the view: what
 * the further mark's own cull would find, and at most some that the depth test then rejects. 2 = without what the pyramid of
 * the first mark hides: right as long as no depth in the picture gets farther between the marks.
 * And in round 1 what was not seen last is done with before anything of it is read. */
#define CITY_CULL_FAR \
CITY_CULL_TEST("    if (pc.round == 1u && (g_far || seen[id] == 0u)) return -1;\n", "pc.round == 2u && (!g_far || V.c.z == 2u)") \
"    if (pc.round != 2u) return band;\n" \
"    if (g_far) return occluded ? -1 : band;\n" \
"    uint was = seen[id], now = occluded ? 0u : 1u;\n" \
"    if (now != was) seen[id] = now;\n" \
"    return (now != 0u && was == 0u) ? band : -1;\n" \
"}\n" \
"void main() {\n" \
"    uint i = gl_LocalInvocationIndex, s = gl_GlobalInvocationID.x;\n" \
"    if (i < 8u) s_bits[i] = 0u;\n" \
"    barrier();\n" \
"    if (s < V.a.y) {\n" \
"        uvec2 S = slot[V.a.x + s];\n" \
"        g_far = V.c.z != 0u && (grp[V.a.z + S.y].w & 4u) != 0u;\n" \
"        int b = test(S.x);\n" \
"        if (b >= 0) atomicOr(s_bits[uint(b) * 2u + (i >> 5u)], 1u << (i & 31u));\n" \
"    }\n" \
"    barrier();\n"
static const char CITY_CULL_ONE_GLSL[] = CITY_GLSL_HEAD "bool g_far;\n"
CITY_CULL_FAR
"    if (i < 8u) work[(i >> 1u) * V.c.x + gl_WorkGroupID.x * 2u + (i & 1u)] = s_bits[i];\n"
"    if (i == 8u && gl_WorkGroupID.x == 0u) work[BANDS * V.c.x] = 0u;\n"
"}\n";

/* THREE STEPS (PS3_PC_CITY_CULL3): the same commands in the same places, with two dispatches and two waits fewer. A block is 64
 * slots, one group of CULL: work[] holds 8 words of bits for each (band * 2 + half), then at V.o.x how many of each band are set
 * before each block and behind the last one, then at V.o.z each draw group's bases. RANK is a single group: its 64 lanes add
 * up a share of the blocks each, six steps make running sums of the shares, and the draw groups read their ends off them. */
static const char CITY_CULL3_GLSL[] = CITY_GLSL_HEAD "bool g_far;\n"
CITY_CULL_FAR
"    if (i < 8u) work[gl_WorkGroupID.x * 8u + i] = s_bits[i];\n"
"}\n";

static const char CITY_RANK3_GLSL[] = CITY_GLSL_HEAD_Q("coherent ", "")
"layout(local_size_x = 64) in;\n"
"shared uvec4 s_n[64];\n"
"uvec4 block(uint w) {\n"
"    uvec4 n; uint at = w * 8u;\n"
"    for (uint b = 0u; b < BANDS; b++) n[b] = uint(bitCount(work[at + b * 2u]) + bitCount(work[at + b * 2u + 1u]));\n"
"    return n;\n"
"}\n"
"void put(uint w, uvec4 r) { for (uint b = 0u; b < BANDS; b++) work[V.o.x + w * BANDS + b] = r[b]; }\n"
"uvec4 rank(uint s) {\n"                               /* each band's bits before slot s */
"    uint w = s >> 6u, k = s & 63u; uvec4 r;\n"
"    for (uint b = 0u; b < BANDS; b++) r[b] = work[V.o.x + w * BANDS + b];\n"
"    if (k != 0u) for (uint b = 0u; b < BANDS; b++) {\n"
"        uint lo = work[w * 8u + b * 2u];\n"
"        r[b] += k < 32u ? uint(bitCount(lo & ((1u << k) - 1u))) : uint(bitCount(lo) + bitCount(work[w * 8u + b * 2u + 1u] & ((1u << (k - 32u)) - 1u)));\n"
"    }\n"
"    return r;\n"
"}\n"
"void main() {\n"
"    uint i = gl_LocalInvocationIndex, n = V.c.x, m = (n + 63u) >> 6u, w0 = min(i * m, n), w1 = min(w0 + m, n);\n"
"    uvec4 sum = uvec4(0u);\n"
"    for (uint w = w0; w < w1; w++) sum += block(w);\n"
"    s_n[i] = sum;\n"
/* step d: whoever has bit d set takes the sum of the 2^d in front of its own 2^d; that one has the bit clear and stays as it is */
"    for (uint d = 0u; d < 6u; d++) { barrier(); if (((i >> d) & 1u) != 0u) s_n[i] += s_n[((i >> d) << d) - 1u]; }\n"
"    barrier();\n"
"    uvec4 r = i != 0u ? s_n[i - 1u] : uvec4(0u);\n"
"    for (uint w = w0; w < w1; w++) { put(w, r); r += block(w); }\n"
"    if (i == 63u) put(n, r);\n"                       /* (its own sum: the end) */
"    memoryBarrierBuffer(); barrier();\n"
"    for (uint g = i; g < V.a.w; g += 64u) {\n"
"        uvec4 G = grp[V.a.z + g], r0 = rank(G.x), c = rank(G.x + G.y) - r0;\n"
"        uint at = 0u, near = 0u;\n"
"        for (uint b = 0u; b < BANDS; b++) {\n"
"            work[V.o.z + g * BANDS + b] = G.x + at - r0[b];\n"
"            at += c[b];\n"
"            if (b == 1u) near = at;\n"
"        }\n"
"        cnt[g] = at; cnt[V.a.w + g] = near;\n"
"    }\n"
"}\n";

static const char CITY_EMIT3_GLSL[] = CITY_GLSL_HEAD
"layout(local_size_x = 64) in;\n"
"void main() {\n"
"    uint s = gl_GlobalInvocationID.x;\n"
"    if (s >= V.a.y) return;\n"
"    uint w = s >> 6u, h = (s >> 5u) & 1u, bit = 1u << (s & 31u);\n"
"    for (uint b = 0u; b < BANDS; b++) {\n"
"        uint v = work[w * 8u + b * 2u + h];\n"
"        if ((v & bit) == 0u) continue;\n"
"        uvec2 S = slot[V.a.x + s];\n"
"        uint at = work[V.o.z + S.y * BANDS + b] + work[V.o.x + w * BANDS + b] + uint(bitCount(v & (bit - 1u)));\n"
"        if (h != 0u) at += uint(bitCount(work[w * 8u + b * 2u]));\n"
"        if (at >= V.a.y) return;\n"
"        uint m = inst[S.x].mesh;\n"
"        cmd[at * 5u] = mesh[m].index_count; cmd[at * 5u + 1u] = 1u; cmd[at * 5u + 2u] = mesh[m].first_index;\n"
"        cmd[at * 5u + 3u] = uint(mesh[m].vertex_offset); cmd[at * 5u + 4u] = at;\n"
"        vis[at] = S.x;\n"
"        return;\n"
"    }\n"
"}\n";

/* each word's rank inside its block of 64 words, and the block's sum */
static const char CITY_SUM_GLSL[] = CITY_GLSL_HEAD
"layout(local_size_x = 64) in;\n"
"shared uint s_n[64];\n"
"void main() {\n"
"    uint i = gl_LocalInvocationIndex, w = gl_GlobalInvocationID.x;\n"
"    s_n[i] = w < V.c.y ? uint(bitCount(work[w])) : 0u;\n"
"    barrier();\n"
"    uint r = 0u;\n"
"    for (uint k = 0u; k < i; k++) r += s_n[k];\n"
"    if (w < V.c.y) work[V.o.x + w] = r;\n"
"    if (i == 63u) work[V.o.y + gl_WorkGroupID.x] = r + s_n[63];\n"
"}\n";

/* the blocks' ranks: one short loop (128 blocks for 65,536 slots) */
static const char CITY_BLOCKS_GLSL[] = CITY_GLSL_HEAD
"layout(local_size_x = 1) in;\n"
"void main() {\n"
"    uint n = (V.c.y + 63u) >> 6u, acc = 0u;\n"
"    for (uint k = 0u; k < n; k++) { uint t = work[V.o.y + k]; work[V.o.y + k] = acc; acc += t; }\n"
"}\n";

static const char CITY_GROUPS_GLSL[] = CITY_GLSL_HEAD
"layout(local_size_x = 64) in;\n"
"uint rank(uint band, uint s) {\n"
"    uint w = band * V.c.x + (s >> 5u);\n"
"    return work[V.o.x + w] + work[V.o.y + (w >> 6u)] + uint(bitCount(work[w] & ((1u << (s & 31u)) - 1u)));\n"
"}\n"
"void main() {\n"
"    uint g = gl_GlobalInvocationID.x;\n"
"    if (g >= V.a.w) return;\n"
"    uvec4 G = grp[V.a.z + g];\n"
"    uint at = 0u, near = 0u;\n"
"    for (uint b = 0u; b < BANDS; b++) {\n"
"        uint r0 = rank(b, G.x), n = rank(b, G.x + G.y) - r0;\n"
"        work[V.o.z + g * BANDS + b] = G.x + at - r0;\n"     /* + a slot's rank in the band = its place (modulo 2^32) */
"        at += n;\n"
"        if (b == 1u) near = at;\n"
"    }\n"
"    cnt[g] = at; cnt[V.a.w + g] = near;\n"
"}\n";

static const char CITY_EMIT_GLSL[] = CITY_GLSL_HEAD
"layout(local_size_x = 64) in;\n"
"void main() {\n"
"    uint s = gl_GlobalInvocationID.x;\n"
"    if (s >= V.a.y) return;\n"
"    uint bit = 1u << (s & 31u);\n"
"    for (uint b = 0u; b < BANDS; b++) {\n"
"        uint w = b * V.c.x + (s >> 5u), v = work[w];\n"
"        if ((v & bit) == 0u) continue;\n"
"        uvec2 S = slot[V.a.x + s];\n"
"        uint at = work[V.o.z + S.y * BANDS + b] + work[V.o.x + w] + work[V.o.y + (w >> 6u)] + uint(bitCount(v & (bit - 1u)));\n"
"        if (at >= V.a.y) return;\n"
"        uint m = inst[S.x].mesh;\n"
"        cmd[at * 5u] = mesh[m].index_count; cmd[at * 5u + 1u] = 1u; cmd[at * 5u + 2u] = mesh[m].first_index;\n"
"        cmd[at * 5u + 3u] = uint(mesh[m].vertex_offset); cmd[at * 5u + 4u] = at;\n"
"        vis[at] = S.x;\n"
"        return;\n"
"    }\n"
"}\n";

/* THE PYRAMID: each texel the FARTHEST depth of its square (level 0: 4x4 pixels, then halves, sizes rounded up), in a
 * buffer: no mip views, no layouts. One group makes four levels; three dispatches do a 4K target. */
#define CITY_PYR_REDUCE \
"shared float s_d[64];\n" \
"uvec2 size_at(uint l) { return (V.p.xy + (1u << l) - 1u) >> l; }\n" \
"uint level_at(uint l) { return V.lvl[l >> 2u][l & 3u]; }\n" \
"void put(uint l, uvec2 t, float d) { uvec2 z = size_at(l); if (l < V.c.w && t.x < z.x && t.y < z.y) pyr[level_at(l) + t.y * z.x + t.x] = d; }\n" \
"void reduce(uint l0, float d) {\n" \
"    uint i = gl_LocalInvocationIndex; uvec2 e = gl_LocalInvocationID.xy;\n" \
"    put(l0, gl_GlobalInvocationID.xy, d);\n" \
"    s_d[i] = d;\n" \
"    for (uint k = 1u; k <= 3u; k++) {\n" \
"        barrier();\n" \
"        uint m = (1u << k) - 1u, q = 1u << (k - 1u);\n" \
"        if (((e.x | e.y) & m) == 0u) {\n" \
"            d = max(max(s_d[i], s_d[i + q]), max(s_d[i + q * 8u], s_d[i + q * 9u]));\n" \
"            s_d[i] = d; put(l0 + k, gl_GlobalInvocationID.xy >> k, d);\n" \
"        }\n" \
"    }\n" \
"}\n"

static const char CITY_PYR0_GLSL[] = CITY_GLSL_HEAD
"layout(local_size_x = 8, local_size_y = 8) in;\n"
CITY_PYR_REDUCE
"void main() {\n"
"    uvec2 t = gl_GlobalInvocationID.xy; float d = 0.0;\n"
"    if (t.x < V.p.x && t.y < V.p.y) {\n"
"        ivec2 b = ivec2(t) * 4, top = ivec2(V.p.zw) - 1;\n"
"        for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) d = max(d, texelFetch(dep, min(b + ivec2(x, y), top), 0).r);\n"
"    }\n"
"    reduce(0u, d);\n"
"}\n";

static const char CITY_PYRN_GLSL[] = CITY_GLSL_HEAD     /* from level pc.base: the next four */
"layout(local_size_x = 8, local_size_y = 8) in;\n"
CITY_PYR_REDUCE
"void main() {\n"
"    uvec2 t = gl_GlobalInvocationID.xy, z = size_at(pc.base), n = size_at(pc.base + 1u); float d = 0.0;\n"
"    if (t.x < n.x && t.y < n.y) {\n"
"        uvec2 q0 = t * 2u, q1 = min(q0 + 1u, z - 1u); uint at = level_at(pc.base);\n"
"        d = max(max(pyr[at + q0.y * z.x + q0.x], pyr[at + q0.y * z.x + q1.x]), max(pyr[at + q1.y * z.x + q0.x], pyr[at + q1.y * z.x + q1.x]));\n"
"    }\n"
"    reduce(pc.base + 1u, d);\n"
"}\n";

/* THE SAME PYRAMID FOR LESS (PS3_PC_CITY_PYR): four gathers instead of sixteen reads for a square that lies in the target. A gather
 * takes the four texels round a point: the point is the corner they share, half a texel from every other choice. At the target's
 * edge as before (the depth buffer may be larger than the target, so the sampler's own clamping is not the target's). */
static const char CITY_PYR0G_GLSL[] = CITY_GLSL_HEAD
"layout(local_size_x = 8, local_size_y = 8) in;\n"
CITY_PYR_REDUCE
"void main() {\n"
"    uvec2 t = gl_GlobalInvocationID.xy; float d = 0.0;\n"
"    if (t.x < V.p.x && t.y < V.p.y) {\n"
"        ivec2 b = ivec2(t) * 4, top = ivec2(V.p.zw) - 1;\n"
"        if (b.x + 3 <= top.x && b.y + 3 <= top.y) {\n"
"            vec2 k = 1.0 / vec2(textureSize(dep, 0)), q = vec2(b) + 1.0;\n"
"            vec4 e = max(max(textureGather(dep, q * k), textureGather(dep, (q + vec2(2.0, 0.0)) * k)),\n"
"                         max(textureGather(dep, (q + vec2(0.0, 2.0)) * k), textureGather(dep, (q + 2.0) * k)));\n"
"            d = max(max(e.x, e.y), max(e.z, e.w));\n"
"        } else\n"
"            for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) d = max(d, texelFetch(dep, min(b + ivec2(x, y), top), 0).r);\n"
"    }\n"
"    reduce(0u, d);\n"
"}\n";
/* all levels behind pc.base in one group, one behind the other: they are small (CC_PYR_TAIL texels at most in the first) */
static const char CITY_PYRT_GLSL[] = CITY_GLSL_HEAD_Q("", "coherent ")
"layout(local_size_x = 64) in;\n"
"uvec2 size_at(uint l) { return (V.p.xy + (1u << l) - 1u) >> l; }\n"
"uint level_at(uint l) { return V.lvl[l >> 2u][l & 3u]; }\n"
"void main() {\n"
"    for (uint l = pc.base + 1u; l < V.c.w; l++) {\n"
"        uvec2 z = size_at(l - 1u), n = size_at(l); uint at = level_at(l - 1u), to = level_at(l);\n"
"        for (uint k = gl_LocalInvocationIndex; k < n.x * n.y; k += 64u) {\n"
"            uvec2 q0 = uvec2(k % n.x, k / n.x) * 2u, q1 = min(q0 + 1u, z - 1u);\n"
"            pyr[to + k] = max(max(pyr[at + q0.y * z.x + q0.x], pyr[at + q0.y * z.x + q1.x]), max(pyr[at + q1.y * z.x + q0.x], pyr[at + q1.y * z.x + q1.x]));\n"
"        }\n"
"        memoryBarrierBuffer(); barrier();\n"
"    }\n"
"}\n";

#endif

/*
 * (2026-12-29) PS3_VK_CLEAR_LOAD: a clear that waits for the pass behind it is never seen by anything recorded in between.
 * Random clears, passes, copies and uploads go through the backend's own functions; the test's few Vulkan calls keep what
 * each image holds as the card would see it, a second list keeps what it must hold when every clear happens where it is
 * called. No GPU. Built and run by test_vk_clear_load_win.py. Exit 0 = ok.
 */
#define PC_TEST_REAL_BACKEND
#include "../rsx_vulkan_backend.c"
#include "ps3emu/pc_skin.h"

u8* vm_base;
u32 ppu_vm_size;
volatile u32 g_gcm_xlate_gen = 1;
u32 cellGcmResolveLocated(int local, u32 offset) { (void)local; (void)offset; return 0; }
u32 cellGcmResolveIO(u32 offset) { (void)offset; return 0; }
u64 g_po_test_fp, g_po_test_vp; int g_po_test_mode = -1, g_po_test_cls = -1;
uint32_t pc_skin_pool_bytes(void) { return 0; }
void pc_skin_pool(void* mapped, uint32_t first_row, uint32_t bytes) { (void)mapped; (void)first_row; (void)bytes; }
void pc_skin_frame_done(void) { }
int pc_skin_on(void) { return 0; }

/* objects 1..6 colour targets (6 is smaller), 7 and 8 depth (8 is larger) */
enum { NC = 6, NO = 8 };
static u64 is_z[NO + 1], is_s[NO + 1], must_z[NO + 1], must_s[NO + 1];     /* a colour target uses the first of the two */
static int t_pass, t_bad, t_clears; static u64 t_op;
#define CHECK(c, ...) do { if (!(c)) { if (t_bad++ < 20) { printf("FAIL line %d, step %llu: ", __LINE__, (unsigned long long)t_op); printf(__VA_ARGS__); printf("\n"); } } } while (0)
static u32 rnd(u32 n) { static u64 x = 88172645463325252ull; x ^= x << 13; x ^= x >> 7; x ^= x << 17; return (u32)((x >> 20) % n); }
static u64 h2(u64 a, u64 b) { a = (a ^ b) * 0x9E3779B97F4A7C15ull; return a ^ (a >> 29); }
static u64 val_c(const VkClearColorValue* v) { u64 h = 1; for (int i = 0; i < 4; i++) h = h2(h, v->uint32[i]); return h; }
static u64 val_z(float z) { u32 b; memcpy(&b, &z, 4); return h2(2, b); }
static u64 val_s(u32 s) { return h2(3, s); }
static u32 obj_of(VkImage i) { return (u32)((uintptr_t)i - 0x1000u); }
static void look(u32 o, const char* what) { CHECK(is_z[o] == must_z[o] && is_s[o] == must_s[o], "%s sees target %u as it must not be", what, o); }

static void VKAPI_PTR t_barrier(VkCommandBuffer c, VkPipelineStageFlags a, VkPipelineStageFlags b, VkDependencyFlags f, uint32_t n, const VkMemoryBarrier* m, uint32_t bn, const VkBufferMemoryBarrier* bm, uint32_t in, const VkImageMemoryBarrier* im)
{ (void)c; (void)a; (void)b; (void)f; (void)n; (void)m; (void)bn; (void)bm; (void)in; (void)im; CHECK(!t_pass, "a barrier inside a pass"); }
static void VKAPI_PTR t_clearc(VkCommandBuffer c, VkImage i, VkImageLayout l, const VkClearColorValue* v, uint32_t n, const VkImageSubresourceRange* r)
{ (void)c; (void)l; (void)n; (void)r; t_clears++; CHECK(!t_pass, "a clear inside a pass"); is_z[obj_of(i)] = val_c(v); }
static void VKAPI_PTR t_clearz(VkCommandBuffer c, VkImage i, VkImageLayout l, const VkClearDepthStencilValue* v, uint32_t n, const VkImageSubresourceRange* r)
{
    (void)c; (void)l; (void)n; t_clears++; CHECK(!t_pass, "a clear inside a pass");
    if (r->aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) is_z[obj_of(i)] = val_z(v->depth);
    if (r->aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) is_s[obj_of(i)] = val_s(v->stencil);
}
static void VKAPI_PTR t_copy(VkCommandBuffer c, VkImage a, VkImageLayout la, VkImage b, VkImageLayout lb, uint32_t n, const VkImageCopy* r)
{ (void)c; (void)la; (void)lb; (void)n; (void)r; CHECK(!t_pass, "a copy inside a pass"); is_z[obj_of(b)] = is_z[obj_of(a)]; }
static void VKAPI_PTR t_upload(VkCommandBuffer c, VkBuffer a, VkImage b, VkImageLayout l, uint32_t n, const VkBufferImageCopy* r)
{ (void)c; (void)a; (void)l; (void)n; (void)r; CHECK(!t_pass, "an upload inside a pass"); const u32 o = obj_of(b); if (o <= NO) is_z[o] = h2(is_z[o], 77); }
static void VKAPI_PTR t_end(VkCommandBuffer c) { (void)c; CHECK(t_pass, "no pass to end"); t_pass = 0; }
/* a render pass is its load operations: 2 bits an attachment (clear, stencil clear) and their number */
static VkResult VKAPI_PTR t_rp(VkDevice d, const VkRenderPassCreateInfo* i, const VkAllocationCallbacks* a, VkRenderPass* o)
{
    (void)d; (void)a; uintptr_t k = 0x100u | (i->attachmentCount << 12);
    for (u32 n = 0; n < i->attachmentCount; n++) {
        if (i->pAttachments[n].loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR) k |= 1u << (2u * n + 16u);
        if (i->pAttachments[n].stencilLoadOp == VK_ATTACHMENT_LOAD_OP_CLEAR) k |= 2u << (2u * n + 16u);
    }
    *o = (VkRenderPass)k; return VK_SUCCESS;
}

/* an engine pass, begun as vk_eng_draw_ex_body begins one */
static void pass(void)
{
    static const u32 nn[4] = { 1, 1, 2, 3 };
    const u32 n = nn[rnd(4)], first = 1u + rnd(NC); u32 k = 0;
    memset(&s_eng_bound, 0, sizeof s_eng_bound);
    for (; k < n; k++) s_eng_bound.rt[k] = 1u + (first - 1u + k) % NC;
    s_eng_bound.nrt = n; s_eng_bound.depth = 7u + rnd(2);
    const u32 w = s_eobj[s_eng_bound.rt[0]].w, h = s_eobj[s_eng_bound.rt[0]].h;
    for (k = 1; k < n; k++) if (s_eobj[s_eng_bound.rt[k]].w != w) return;       /* (the engine binds targets of one size) */
    const vk_eng_obj* const zo = &s_eobj[s_eng_bound.depth];
    const vk_eng_obj* const zfit = rnd(8) && zo->w >= w && zo->h >= h ? zo : NULL;
    s_e2.tex_mask = 0;
    const u32 t = rnd(3) ? 0u : 1u + rnd(NC);
    if (t) { s_e2.tex_mask = 4u; s_e2.tex[2] = t; }
    if (vk_begin_keep()) { CHECK(0, "no command buffer"); return; }
    VkClearValue cv[RSX_BE_MAX_COLOR_TARGETS + 1];
    const VkRenderPass rp = s_pclr_n ? vk_pclr_take(n, zfit, w, h, rnd(10) != 0, cv) : VK_NULL_HANDLE;
    CHECK(!s_pclr_n, "a clear waits while a pass is open");
    const uintptr_t ops = (uintptr_t)rp >> 16;
    if (t && ops) for (k = 0; k < n; k++) CHECK(s_eng_bound.rt[k] != t || !((ops >> (2u * k)) & 1u), "a pass clears what its first draw samples");
    for (k = 0; k <= n; k++) {
        const u32 o = k < n ? s_eng_bound.rt[k] : zfit ? s_eng_bound.depth : 0u;
        const u32 c = (u32)(ops >> (2u * k)) & 3u;
        if (!o) { CHECK(!c, "a pass clears a depth that is not the bound one"); continue; }
        if (c) CHECK(s_eobj[o].w == w && s_eobj[o].h == h, "a pass clears a part of target %u", o);
        if (c & 1u) is_z[o] = k < n ? val_c(&cv[k].color) : val_z(cv[k].depthStencil.depth);
        if (c & 2u) is_s[o] = val_s(cv[k].depthStencil.stencil);
        look(o, "a pass");
        is_z[o] = must_z[o] = h2(is_z[o], t_op);                                /* its draws */
    }
    if (t) look(t, "a sampling draw");
    t_pass = 1; s_batch.rp_open = 1;
}

int main(void)
{
    static u8 arena[1u << 16];
    pvkCmdPipelineBarrier = t_barrier; pvkCmdClearColorImage = t_clearc; pvkCmdClearDepthStencilImage = t_clearz; pvkCmdCopyImage = t_copy;
    pvkCmdCopyBufferToImage = t_upload; pvkCmdEndRenderPass = t_end; pvkCreateRenderPass = t_rp;
    s_vk.device = (VkDevice)(uintptr_t)16; s_vk.cmd = (VkCommandBuffer)(uintptr_t)17; s_vk.depth_format = VK_FORMAT_D32_SFLOAT_S8_UINT;
    s_vk_ds_aspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    s_batch.on = 1; s_batch.recording = 1; s_batch.sarena.buf = (VkBuffer)(uintptr_t)20; s_batch.sarena.ptr = arena; s_batch.sarena.size = sizeof arena;
    for (u32 o = 1; o <= NO; o++) {
        s_eobj[o].kind = o <= NC ? VK_ENG_COLOR : VK_ENG_DEPTH; s_eobj[o].fmt = o <= NC ? VK_FORMAT_R8G8B8A8_UNORM : s_vk.depth_format;
        s_eobj[o].w = s_eobj[o].gw = s_eobj[o].h = s_eobj[o].gh = o == 6u ? 128u : o == 8u ? 512u : 256u;
        s_eobj[o].im.img = (VkImage)(uintptr_t)(0x1000u + o); s_eobj[o].im.view = (VkImageView)(uintptr_t)(0x2000u + o);
    }
    static const float z[5] = { 1.0f, 0.0f, 0.5f, 0.123456f, 1.0f };
    const char* e = getenv("PS3_VK_CLEAR_LOAD");
    const int off = e && *e == '0';
    for (t_op = 1; t_op <= 400000u; t_op++) {
        const u32 what = rnd(100);
        if (what < 40u) {                                               /* a clear, seldom of a value the two ways may round apart */
            const u32 o = 1u + rnd(NC);
            VkClearColorValue v;
            for (u32 i = 0; i < 4u; i++) v.float32[i] = (float)rnd(256) / 255.0f;
            if (!rnd(10)) v.float32[1] = 0.3337f;
            vk_eng_clear_color(NULL, o, v.float32);
            must_z[o] = val_c(&v);
        } else if (what < 55u) {
            const u32 o = 7u + rnd(2), f = 1u + rnd(3), st = rnd(256); const float d = z[rnd(5)];
            vk_eng_clear_depth_stencil(NULL, o, (f & 1u ? RSX_BE_CLEAR_DEPTH : 0u) | (f & 2u ? RSX_BE_CLEAR_STENCIL : 0u), d, (u8)st);
            if (f & 1u) must_z[o] = val_z(d);
            if (f & 2u) must_s[o] = val_s(st);
        } else if (what < 80u) pass();
        else if (what < 88u) {
            const u32 a = 1u + rnd(5), b = 1u + rnd(5);
            vk_eng_color_target_copy(NULL, a, b);
            if (a != b) must_z[a] = must_z[b];
        } else if (what < 94u) {                                        /* an upload, mostly into something else */
            const u32 o = rnd(4) ? 100u : 1u + rnd(NC);
            s_batch.scur = 0;
            if (vk_eng_upload_rows((VkImage)(uintptr_t)(0x1000u + o), 0, 0, 4, 1, 16, 1, z, 16, 0)) CHECK(0, "no upload");
            if (o <= NO) must_z[o] = h2(must_z[o], 77);
        } else if (what < 99u) {                                        /* anything else that is recorded */
            if (vk_begin()) CHECK(0, "no command buffer");
            CHECK(!s_pclr_n, "a clear waits behind other work");
            for (u32 o = 1; o <= NO; o++) look(o, "other work");
        } else {                                                        /* a target goes and comes back */
            const u32 o = 1u + rnd(NO);
            vk_begin_keep(); vk_pclr_drop(o);
            is_z[o] = must_z[o] = h2(t_op, 5); is_s[o] = must_s[o] = o > NC ? h2(t_op, 6) : 0u;
        }
        CHECK(!(s_batch.rp_open && s_pclr_n), "a clear waits while a pass is open");
    }
    CHECK(off ? !s_pz.clr_load : s_pz.clr_load * 20u > s_pz.clr, "%llu of %llu clears done by a pass", (unsigned long long)s_pz.clr_load, (unsigned long long)s_pz.clr);
    printf("%s: %llu clears, %llu done by the pass behind them, %d commands\n", t_bad ? "FAILED" : "ok", (unsigned long long)s_pz.clr, (unsigned long long)s_pz.clr_load, t_clears);
    fflush(stdout);
    _exit(t_bad ? 1 : 0);
}

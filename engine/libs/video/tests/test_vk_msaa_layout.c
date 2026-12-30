/*
 * (2026-12-29) PS3RECOMP_MSAA_LAYOUT: every use of a multisampled image names the layout the image is in. Random clears, passes
 * into the twins, passes past them (which make the copies back into a twin) and new targets go through the functions of vk_msaa.inc
 * and the engine's clears; the test's few Vulkan calls follow each image's layout. No GPU. Built and run by
 * test_vk_msaa_layout_win.py. Exit 0 = ok.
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

#define MAXI 60000u
static struct { VkImageLayout l; u8 ms, z, begun; } im[MAXI];             /* by the image's number */
static u32 n_im = 1, view_im[MAXI], n_view = 1;
typedef struct { u32 n; VkImageLayout a[12], b[12], use[12]; u8 ms[12]; } rpd;
static rpd rps[64]; static u32 n_rp = 1;
static struct { u32 n, v[12]; } fbs[MAXI]; static u32 n_fb = 1;
static const rpd* cur; static u32 cur_fb;
static int t_bad, t_pass_n, t_ms_n, t_copy_n; static u64 t_op;
#define CHECK(c, ...) do { if (!(c)) { if (t_bad++ < 20) { printf("FAIL line %d, step %llu: ", __LINE__, (unsigned long long)t_op); printf(__VA_ARGS__); printf("\n"); } } } while (0)
static u32 rnd(u32 n) { static u64 x = 88172645463325252ull; x ^= x << 13; x ^= x >> 7; x ^= x << 17; return (u32)((x >> 20) % n); }
static u32 num(const void* h) { return (u32)(uintptr_t)h; }
#define OK_(name, ...) static VkResult VKAPI_PTR name(__VA_ARGS__)

OK_(t_image, VkDevice d, const VkImageCreateInfo* i, const VkAllocationCallbacks* a, VkImage* o)
{
    (void)d; (void)a; if (n_im >= MAXI) { printf("FAIL too many images\n"); exit(1); }
    im[n_im].l = VK_IMAGE_LAYOUT_UNDEFINED; im[n_im].ms = i->samples != VK_SAMPLE_COUNT_1_BIT; im[n_im].z = i->format == s_vk.depth_format;
    *o = (VkImage)(uintptr_t)n_im++; return VK_SUCCESS;
}
static void VKAPI_PTR t_req(VkDevice d, VkImage i, VkMemoryRequirements* r) { (void)d; (void)i; r->size = 256; r->alignment = 256; r->memoryTypeBits = 1; }
OK_(t_alloc, VkDevice d, const VkMemoryAllocateInfo* i, const VkAllocationCallbacks* a, VkDeviceMemory* o) { (void)d; (void)i; (void)a; *o = (VkDeviceMemory)(uintptr_t)1; return VK_SUCCESS; }
OK_(t_bind, VkDevice d, VkImage i, VkDeviceMemory m, VkDeviceSize o) { (void)d; (void)i; (void)m; (void)o; return VK_SUCCESS; }
OK_(t_view, VkDevice d, const VkImageViewCreateInfo* i, const VkAllocationCallbacks* a, VkImageView* o)
{ (void)d; (void)a; if (n_view >= MAXI) { printf("FAIL too many views\n"); exit(1); } view_im[n_view] = num(i->image); *o = (VkImageView)(uintptr_t)n_view++; return VK_SUCCESS; }
OK_(t_rp, VkDevice d, const VkRenderPassCreateInfo* i, const VkAllocationCallbacks* a, VkRenderPass* o)
{
    (void)d; (void)a; rpd* const r = &rps[n_rp]; r->n = i->attachmentCount;
    for (u32 k = 0; k < r->n; k++) { r->a[k] = i->pAttachments[k].initialLayout; r->b[k] = i->pAttachments[k].finalLayout; r->ms[k] = i->pAttachments[k].samples != VK_SAMPLE_COUNT_1_BIT; }
    const VkSubpassDescription* const s = i->pSubpasses;
    for (u32 k = 0; k < s->colorAttachmentCount; k++) r->use[s->pColorAttachments[k].attachment] = s->pColorAttachments[k].layout;
    if (s->pDepthStencilAttachment) r->use[s->pDepthStencilAttachment->attachment] = s->pDepthStencilAttachment->layout;
    *o = (VkRenderPass)(uintptr_t)n_rp++; return VK_SUCCESS;
}
OK_(t_rp2, VkDevice d, const VkRenderPassCreateInfo2* i, const VkAllocationCallbacks* a, VkRenderPass* o)
{
    (void)d; (void)a; rpd* const r = &rps[n_rp]; r->n = i->attachmentCount;
    for (u32 k = 0; k < r->n; k++) { r->a[k] = i->pAttachments[k].initialLayout; r->b[k] = i->pAttachments[k].finalLayout; r->ms[k] = i->pAttachments[k].samples != VK_SAMPLE_COUNT_1_BIT; }
    const VkSubpassDescription2* const s = i->pSubpasses;
    for (u32 k = 0; k < s->colorAttachmentCount; k++) {
        r->use[s->pColorAttachments[k].attachment] = s->pColorAttachments[k].layout;
        r->use[s->pResolveAttachments[k].attachment] = s->pResolveAttachments[k].layout;
    }
    r->use[s->pDepthStencilAttachment->attachment] = s->pDepthStencilAttachment->layout;
    const VkSubpassDescriptionDepthStencilResolve* const z = (const VkSubpassDescriptionDepthStencilResolve*)s->pNext;
    r->use[z->pDepthStencilResolveAttachment->attachment] = z->pDepthStencilResolveAttachment->layout;
    *o = (VkRenderPass)(uintptr_t)n_rp++; return VK_SUCCESS;
}
OK_(t_fb, VkDevice d, const VkFramebufferCreateInfo* i, const VkAllocationCallbacks* a, VkFramebuffer* o)
{
    (void)d; (void)a; if (n_fb >= MAXI) { printf("FAIL too many framebuffers\n"); exit(1); }
    fbs[n_fb].n = i->attachmentCount;
    for (u32 k = 0; k < i->attachmentCount; k++) fbs[n_fb].v[k] = view_im[num(i->pAttachments[k])];
    *o = (VkFramebuffer)(uintptr_t)n_fb++; return VK_SUCCESS;
}
OK_(t_dsl, VkDevice d, const VkDescriptorSetLayoutCreateInfo* i, const VkAllocationCallbacks* a, VkDescriptorSetLayout* o) { (void)d; (void)i; (void)a; *o = (VkDescriptorSetLayout)(uintptr_t)1; return VK_SUCCESS; }
OK_(t_pl, VkDevice d, const VkPipelineLayoutCreateInfo* i, const VkAllocationCallbacks* a, VkPipelineLayout* o) { (void)d; (void)i; (void)a; *o = (VkPipelineLayout)(uintptr_t)1; return VK_SUCCESS; }
OK_(t_pool, VkDevice d, const VkDescriptorPoolCreateInfo* i, const VkAllocationCallbacks* a, VkDescriptorPool* o) { (void)d; (void)i; (void)a; *o = (VkDescriptorPool)(uintptr_t)1; return VK_SUCCESS; }
OK_(t_sets, VkDevice d, const VkDescriptorSetAllocateInfo* i, VkDescriptorSet* o) { (void)d; (void)i; *o = (VkDescriptorSet)(uintptr_t)1; return VK_SUCCESS; }
static void VKAPI_PTR t_upd(VkDevice d, uint32_t n, const VkWriteDescriptorSet* w, uint32_t c, const VkCopyDescriptorSet* p) { (void)d; (void)n; (void)w; (void)c; (void)p; }
OK_(t_mod, VkDevice d, const VkShaderModuleCreateInfo* i, const VkAllocationCallbacks* a, VkShaderModule* o) { (void)d; (void)i; (void)a; *o = (VkShaderModule)(uintptr_t)1; return VK_SUCCESS; }
OK_(t_pipe, VkDevice d, VkPipelineCache c, uint32_t n, const VkGraphicsPipelineCreateInfo* i, const VkAllocationCallbacks* a, VkPipeline* o) { (void)d; (void)c; (void)n; (void)i; (void)a; *o = (VkPipeline)(uintptr_t)1; return VK_SUCCESS; }

static PFN_vkVoidFunction VKAPI_PTR t_none(VkInstance i, const char* n) { (void)i; (void)n; return NULL; }
static void VKAPI_PTR t_barrier(VkCommandBuffer c, VkPipelineStageFlags sa, VkPipelineStageFlags sb, VkDependencyFlags f, uint32_t n, const VkMemoryBarrier* m, uint32_t bn, const VkBufferMemoryBarrier* bm, uint32_t in, const VkImageMemoryBarrier* i)
{
    (void)c; (void)f; (void)n; (void)m; (void)bn; (void)bm; CHECK(!cur, "a barrier inside a pass");
    for (u32 k = 0; k < in; k++) {
        const u32 q = num(i[k].image);
        CHECK(i[k].oldLayout == im[q].l || i[k].oldLayout == VK_IMAGE_LAYOUT_UNDEFINED, "a barrier takes image %u from layout %d, it is in %d", q, (int)i[k].oldLayout, (int)im[q].l);
        CHECK(i[k].oldLayout != VK_IMAGE_LAYOUT_UNDEFINED || !im[q].begun, "a barrier throws image %u away", q);
        CHECK(i[k].subresourceRange.aspectMask == (im[q].z ? VK_DS_ASPECT : VK_IMAGE_ASPECT_COLOR_BIT), "a barrier names a part of image %u", q);
        CHECK(sa && sb && i[k].srcAccessMask && i[k].dstAccessMask, "a barrier that waits for nothing");
        im[q].l = i[k].newLayout; im[q].begun = 1;
    }
}
static void clr(VkImage i, VkImageLayout l)
{
    const u32 q = num(i);
    CHECK(!cur, "a clear inside a pass");
    CHECK(im[q].l == l && (l == VK_IMAGE_LAYOUT_GENERAL || l == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL), "a clear names layout %d for image %u, it is in %d", (int)l, q, (int)im[q].l);
}
static void VKAPI_PTR t_clearc(VkCommandBuffer c, VkImage i, VkImageLayout l, const VkClearColorValue* v, uint32_t n, const VkImageSubresourceRange* r) { (void)c; (void)v; (void)n; (void)r; clr(i, l); }
static void VKAPI_PTR t_clearz(VkCommandBuffer c, VkImage i, VkImageLayout l, const VkClearDepthStencilValue* v, uint32_t n, const VkImageSubresourceRange* r) { (void)c; (void)v; (void)n; (void)r; clr(i, l); }
static void VKAPI_PTR t_begin(VkCommandBuffer c, const VkRenderPassBeginInfo* i, VkSubpassContents s)
{
    (void)c; (void)s; CHECK(!cur, "a pass inside a pass");
    cur = &rps[num(i->renderPass)]; cur_fb = num(i->framebuffer);
    CHECK(cur->n == fbs[cur_fb].n, "a framebuffer of %u images for a pass of %u", fbs[cur_fb].n, cur->n);
    if (cur->n == 1u) t_copy_n++;
    for (u32 k = 0; k < cur->n; k++) {
        const u32 q = fbs[cur_fb].v[k];
        CHECK(im[q].l == cur->a[k] && cur->ms[k] == im[q].ms, "a pass takes image %u (%d samples kind) in layout %d, it is in %d", q, im[q].ms, (int)cur->a[k], (int)im[q].l);
        const int gen = im[q].ms && s_ms.n > 1u && vk_ms_layout(im[q].z) != VK_IMAGE_LAYOUT_GENERAL;
        CHECK(cur->use[k] == (!gen ? VK_IMAGE_LAYOUT_GENERAL : im[q].z ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL), "image %u is drawn into in layout %d", q, (int)cur->use[k]);
    }
}
static void VKAPI_PTR t_end(VkCommandBuffer c)
{ (void)c; CHECK(cur != NULL, "no pass to end"); if (cur) for (u32 k = 0; k < cur->n; k++) im[fbs[cur_fb].v[k]].l = cur->b[k]; cur = NULL; }
static void VKAPI_PTR t_bpipe(VkCommandBuffer c, VkPipelineBindPoint p, VkPipeline q) { (void)c; (void)p; (void)q; }
static void VKAPI_PTR t_bset(VkCommandBuffer c, VkPipelineBindPoint p, VkPipelineLayout l, uint32_t f, uint32_t n, const VkDescriptorSet* s, uint32_t dn, const uint32_t* d) { (void)c; (void)p; (void)l; (void)f; (void)n; (void)s; (void)dn; (void)d; }
static void VKAPI_PTR t_vp(VkCommandBuffer c, uint32_t f, uint32_t n, const VkViewport* v) { (void)c; (void)f; (void)n; (void)v; }
static void VKAPI_PTR t_sc(VkCommandBuffer c, uint32_t f, uint32_t n, const VkRect2D* v) { (void)c; (void)f; (void)n; (void)v; }
static void VKAPI_PTR t_draw(VkCommandBuffer c, uint32_t a, uint32_t b, uint32_t d, uint32_t e) { (void)c; (void)a; (void)b; (void)d; (void)e; CHECK(cur != NULL, "a draw outside a pass"); }
static void VKAPI_PTR t_push(VkCommandBuffer c, VkPipelineLayout l, VkShaderStageFlags s, uint32_t o, uint32_t n, const void* p) { (void)c; (void)l; (void)s; (void)o; (void)n; (void)p; }

/* objects 1..4 colour targets, 5 and 6 depth: made as the engine makes them (in GENERAL, eligible) */
static void target(u32 h)
{
    vk_eng_obj* const o = &s_eobj[h]; const int z = h > 4u;
    vk_ms_drop_framebuffers(); vk_pclr_drop(h);
    memset(o, 0, sizeof *o);
    o->kind = z ? VK_ENG_DEPTH : VK_ENG_COLOR; o->fmt = z ? s_vk.depth_format : VK_FORMAT_R8G8B8A8_UNORM;
    o->w = o->gw = 1280; o->h = o->gh = 720; o->ms_elig = 1;
    if (vk_create_image(&o->im, o->fmt, 1280, 720, 0, z ? VK_DS_ASPECT : VK_IMAGE_ASPECT_COLOR_BIT)) CHECK(0, "no image");
    im[num(o->im.img)].l = VK_IMAGE_LAYOUT_GENERAL; im[num(o->im.img)].begun = 1;
    if (z) vk_z_views(o);
}

int main(void)
{
    pvkCreateImage = t_image; pvkGetImageMemoryRequirements = t_req; pvkAllocateMemory = t_alloc; pvkBindImageMemory = t_bind; pvkCreateImageView = t_view;
    pvkCreateRenderPass = t_rp; pvkCreateFramebuffer = t_fb; pvkCreateDescriptorSetLayout = t_dsl; pvkCreatePipelineLayout = t_pl; pvkCreateDescriptorPool = t_pool;
    pvkAllocateDescriptorSets = t_sets; pvkUpdateDescriptorSets = t_upd; pvkCreateShaderModule = t_mod; pvkCreateGraphicsPipelines = t_pipe;
    pvkCmdPipelineBarrier = t_barrier; pvkCmdClearColorImage = t_clearc; pvkCmdClearDepthStencilImage = t_clearz; pvkCmdBeginRenderPass = t_begin; pvkCmdEndRenderPass = t_end;
    pvkCmdBindPipeline = t_bpipe; pvkCmdBindDescriptorSets = t_bset; pvkCmdSetViewport = t_vp; pvkCmdSetScissor = t_sc; pvkCmdDraw = t_draw; pvkCmdPushConstants = t_push;
    s_vk.device = (VkDevice)(uintptr_t)16; s_vk.cmd = (VkCommandBuffer)(uintptr_t)17; s_vk.depth_format = VK_FORMAT_D32_SFLOAT_S8_UINT;
    s_vk_ds_aspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    s_vk.memprops.memoryTypeCount = 1; s_vk.memprops.memoryHeapCount = 1; s_vk.memprops.memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    s_batch.on = 1; s_batch.recording = 1; s_ropt.zdirect = 1;
    s_ms.want = s_ms.n = 4u; s_ms.bits = VK_SAMPLE_COUNT_4_BIT; s_ms.crp2 = t_rp2; s_ms.exts = 1; pvkGetInstanceProcAddr = t_none;       /* (the depth resolves by sample 0) */
    for (u32 h = 1; h <= 6u; h++) target(h);
    for (t_op = 1; t_op <= 60000u && !t_bad; t_op++) {
        const u32 what = rnd(100);
        if (what < 20u) { const float v[4] = { rnd(2) ? 1.0f : 0.25f, 0, 0, 1.0f }; vk_eng_clear_color(NULL, 1u + rnd(4), v); }
        else if (what < 30u) vk_eng_clear_depth_stencil(NULL, 5u + rnd(2), 1u + rnd(3), rnd(2) ? 1.0f : 0.5f, (u8)rnd(256));
        else if (what < 97u) {                                          /* a pass, into the twins or past them */
            const u32 n = 1u + rnd(3), first = rnd(4);
            for (u32 k = 0; k < n; k++) s_eng_bound.rt[k] = 1u + (first + k) % 4u;
            s_eng_bound.nrt = n; s_eng_bound.depth = 5u + rnd(2);
            vk_eng_obj* const z = &s_eobj[s_eng_bound.depth];
            const int past = !rnd(4);
            const u32 msn = vk_ms_pass(past, n, z, 1280, 720);
            CHECK(msn == (past ? 1u : 4u), "a pass of %u samples (past the twins: %d)", msn, past);
            const VkRenderPass rp = msn > 1u ? vk_ms_render_pass(n) : vk_eng_render_pass(n);
            if (msn == 1u) {
                rsx_be_render_state rs; memset(&rs, 0, sizeof rs); rs.color_mask = 1; rs.depth_test = rs.depth_write = 1;
                vk_ms_note_1x(&rs, n, z, 1u + rnd(1280), 1u + rnd(720));
            }
            const VkFramebuffer fb = msn > 1u ? vk_ms_framebuffer(rp, s_eng_bound.rt, n, z, s_eng_bound.depth, 1280, 720) : VK_NULL_HANDLE;
            if (vk_begin()) CHECK(0, "no command buffer");
            t_pass_n++;
            if (msn > 1u) {
                if (!rnd(3)) vk_barrier_all(); else for (u32 k = 0; k < n; k++) vk_ms_barrier(s_eobj[s_eng_bound.rt[k]].ms.img);
                const VkRenderPassBeginInfo b = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb };
                pvkCmdBeginRenderPass(s_vk.cmd, &b, VK_SUBPASS_CONTENTS_INLINE);
                s_batch.rp_open = 1; t_ms_n++;
            }
        } else if (what < 98u) (void)vk_ms_scratch(1280u + rnd(400), 720u + rnd(200));
        else if (t_op % 7u == 0) target(1u + rnd(6));
        s_ms.usets = s_mz.sets = 0; s_batch.n_dead_fb = 0; s_batch.n_dead_img = 0;
    }
    CHECK(t_ms_n > 1000 && t_copy_n > 1000, "too little was tried");
    printf("%s: %s, %d passes, %d of them multisampled, %d copies into a twin, %u images\n", t_bad ? "FAILED" : "ok",
           vk_ms_layout(0) == VK_IMAGE_LAYOUT_GENERAL ? "general layout" : "layouts of targets", t_pass_n, t_ms_n, t_copy_n, n_im - 1u);
    fflush(stdout);
    _exit(t_bad ? 1 : 0);
}

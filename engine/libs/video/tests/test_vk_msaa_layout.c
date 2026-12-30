/*
 * (2026-12-29) PS3RECOMP_MSAA_LAYOUT: every use of a multisampled image names the layout the image is in. Random clears, passes
 * into the twins, passes past them (which make the copies back into a twin) and new targets go through the functions of vk_msaa.inc
 * and the engine's clears; the test's few Vulkan calls follow each image's layout. PS3RECOMP_MSAA_OWNREAD=0, 1, 2: with 1 and 2 some
 * passes hold draws that read their own targets: the set they bind names the pass's own images in the pass's layouts, the barrier in
 * front of them is the pass's dependency on itself, and the draws behind them stay in the pass. No GPU. Built and run by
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
static struct { VkImageLayout l; VkImageUsageFlags u; u8 ms, z, begun; } im[MAXI];             /* by the image's number */
static u32 n_im = 1, view_im[MAXI], n_view = 1;
typedef struct { u32 n, nin, ndep; VkImageLayout a[12], b[12], use[12]; u8 ms[12]; VkSubpassDependency2 dep; } rpd;
static struct { u32 n, im[12]; VkImageLayout l[12]; VkDescriptorType t[12]; } sets[MAXI]; static u32 n_set = 1, t_read_n;
static int t_wait;                                                         /* a draw that reads: 1 = its barrier was there, 2 = and its set */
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
    im[n_im].l = VK_IMAGE_LAYOUT_UNDEFINED; im[n_im].u = i->usage; im[n_im].ms = i->samples != VK_SAMPLE_COUNT_1_BIT; im[n_im].z = i->format == s_vk.depth_format;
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
    r->nin = s->inputAttachmentCount; r->ndep = i->dependencyCount;
    if (r->ndep) r->dep = i->pDependencies[0];
    CHECK(r->ndep == (s_ms.own ? 1u : 0u) && r->nin == (s_ms.own == VK_MS_OWN_INPUT ? s->colorAttachmentCount : 0u), "a pass with %u dependencies and %u inputs", r->ndep, r->nin);
    for (u32 k = 0; k < r->nin; k++)
        CHECK(s->pInputAttachments[k].attachment == k && s->pInputAttachments[k].layout == VK_IMAGE_LAYOUT_GENERAL && s->pInputAttachments[k].aspectMask == VK_IMAGE_ASPECT_COLOR_BIT, "input attachment %u", k);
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
OK_(t_sets, VkDevice d, const VkDescriptorSetAllocateInfo* i, VkDescriptorSet* o) { (void)d; (void)i; if (n_set >= MAXI) { printf("FAIL too many sets\n"); exit(1); } *o = (VkDescriptorSet)(uintptr_t)n_set++; return VK_SUCCESS; }
static void VKAPI_PTR t_upd(VkDevice d, uint32_t n, const VkWriteDescriptorSet* w, uint32_t c, const VkCopyDescriptorSet* p)
{
    (void)d; (void)c; (void)p;
    for (u32 k = 0; k < n; k++) {
        const u32 s = num(w[k].dstSet), b = w[k].dstBinding;
        if (b < RSX_SPIRV_TEXTURE_BINDING || b >= RSX_SPIRV_TEXTURE_BINDING + 12u) continue;      /* (a copy's set) */
        sets[s].n = n; sets[s].im[b - RSX_SPIRV_TEXTURE_BINDING] = view_im[num(w[k].pImageInfo->imageView)];
        sets[s].l[b - RSX_SPIRV_TEXTURE_BINDING] = w[k].pImageInfo->imageLayout; sets[s].t[b - RSX_SPIRV_TEXTURE_BINDING] = w[k].descriptorType;
    }
}
OK_(t_mod, VkDevice d, const VkShaderModuleCreateInfo* i, const VkAllocationCallbacks* a, VkShaderModule* o) { (void)d; (void)i; (void)a; *o = (VkShaderModule)(uintptr_t)1; return VK_SUCCESS; }
OK_(t_pipe, VkDevice d, VkPipelineCache c, uint32_t n, const VkGraphicsPipelineCreateInfo* i, const VkAllocationCallbacks* a, VkPipeline* o) { (void)d; (void)c; (void)n; (void)i; (void)a; *o = (VkPipeline)(uintptr_t)1; return VK_SUCCESS; }

static PFN_vkVoidFunction VKAPI_PTR t_none(VkInstance i, const char* n) { (void)i; (void)n; return NULL; }
static void VKAPI_PTR t_barrier(VkCommandBuffer c, VkPipelineStageFlags sa, VkPipelineStageFlags sb, VkDependencyFlags f, uint32_t n, const VkMemoryBarrier* m, uint32_t bn, const VkBufferMemoryBarrier* bm, uint32_t in, const VkImageMemoryBarrier* i)
{
    (void)c; (void)bn; (void)bm;
    if (cur) {                                                             /* only what the pass says about itself */
        CHECK(!in && !bn && n == 1u && cur->ndep == 1u, "a barrier inside a pass");
        CHECK(f == cur->dep.dependencyFlags && sa == cur->dep.srcStageMask && sb == cur->dep.dstStageMask && m[0].srcAccessMask == cur->dep.srcAccessMask &&
              m[0].dstAccessMask == cur->dep.dstAccessMask && !cur->dep.srcSubpass && !cur->dep.dstSubpass, "a barrier inside a pass that is not the pass's");
        t_wait |= 1;
        return;
    }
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
        const int read = s_ms.own == VK_MS_OWN_LOOP && im[q].ms && !im[q].z && cur->n > 1u && cur->a[k] == VK_IMAGE_LAYOUT_ATTACHMENT_FEEDBACK_LOOP_OPTIMAL_EXT;
        CHECK(cur->a[k] == cur->use[k] && cur->b[k] == cur->use[k], "image %u changes its layout in a pass", q);
        CHECK(cur->use[k] == (read ? VK_IMAGE_LAYOUT_ATTACHMENT_FEEDBACK_LOOP_OPTIMAL_EXT : !gen ? VK_IMAGE_LAYOUT_GENERAL : im[q].z ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL), "image %u is drawn into in layout %d", q, (int)cur->use[k]);
    }
}
static void VKAPI_PTR t_end(VkCommandBuffer c)
{ (void)c; CHECK(cur != NULL, "no pass to end"); if (cur) for (u32 k = 0; k < cur->n; k++) im[fbs[cur_fb].v[k]].l = cur->b[k]; cur = NULL; }
static void VKAPI_PTR t_bpipe(VkCommandBuffer c, VkPipelineBindPoint p, VkPipeline q) { (void)c; (void)p; (void)q; }
static void VKAPI_PTR t_bset(VkCommandBuffer c, VkPipelineBindPoint p, VkPipelineLayout l, uint32_t f, uint32_t n, const VkDescriptorSet* s, uint32_t dn, const uint32_t* d)
{
    (void)c; (void)p; (void)l; (void)n; (void)dn; (void)d;
    if (f != 1u) return;
    const u32 q = num(s[0]);
    CHECK(cur && sets[q].n * 2u + 2u == cur->n, "set 1 names %u images", sets[q].n);
    if (!cur) return;
    for (u32 k = 0; k < sets[q].n; k++) {
        const VkImageUsageFlags u = im[sets[q].im[k]].u;
        CHECK(sets[q].im[k] == fbs[cur_fb].v[k] && im[sets[q].im[k]].ms, "set 1 names image %u, the pass draws into %u", sets[q].im[k], fbs[cur_fb].v[k]);
        CHECK(sets[q].l[k] == cur->use[k], "a draw reads image %u in layout %d, the pass has it in %d", sets[q].im[k], (int)sets[q].l[k], (int)cur->use[k]);
        if (s_ms.own == VK_MS_OWN_LOOP) CHECK(sets[q].t[k] == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && (u & VK_IMAGE_USAGE_SAMPLED_BIT) && (u & VK_IMAGE_USAGE_ATTACHMENT_FEEDBACK_LOOP_BIT_EXT) &&
                                               sets[q].l[k] == VK_IMAGE_LAYOUT_ATTACHMENT_FEEDBACK_LOOP_OPTIMAL_EXT, "image %u cannot be read as a texture", sets[q].im[k]);
        else CHECK(sets[q].t[k] == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT && (u & VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT) && k < cur->nin, "image %u is no input attachment", sets[q].im[k]);
    }
    t_wait |= 2;
}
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
    s_ms.srs = s_ms.fbl = 1; s_g.on = 1; s_g.set_layout = (VkDescriptorSetLayout)(uintptr_t)1;
    { const char* e = getenv("PS3RECOMP_MSAA_OWNREAD"); const int want = e && *e == '0' ? 0 : e && *e == '2' ? VK_MS_OWN_INPUT : VK_MS_OWN_LOOP;
      CHECK(vk_ms_own_init() == want && s_ms.own == want, "the way is %d, not %d", s_ms.own, want); }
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
            const int past = !rnd(4), reads = past ? -1 : s_ms.own && !rnd(3);
            const u32 msn = vk_ms_pass(reads, n, z, 1280, 720);
            CHECK(msn == (past ? 1u : 4u), "a pass of %u samples (past the twins: %d)", msn, past);
            const VkDescriptorSet own = msn > 1u && reads ? vk_ms_own_set(s_eng_bound.rt, n) : VK_NULL_HANDLE;
            const VkRenderPass rp = msn > 1u ? vk_ms_draw_pass(n, reads) : vk_eng_render_pass(n);
            if (msn == 1u) {
                rsx_be_render_state rs; memset(&rs, 0, sizeof rs); rs.color_mask = 1; rs.depth_test = rs.depth_write = 1;
                vk_ms_note_1x(&rs, n, z, 1u + rnd(1280), 1u + rnd(720));
            }
            const VkFramebuffer fb = msn > 1u ? vk_ms_framebuffer(rp, s_eng_bound.rt, n, z, s_eng_bound.depth, 1280, 720) : VK_NULL_HANDLE;
            if (vk_begin()) CHECK(0, "no command buffer");
            t_pass_n++;
            if (msn > 1u) {
                const int all = !rnd(3);
                if (all) vk_barrier_all();
                vk_ms_ready(n, rp, !all);
                const VkRenderPassBeginInfo b = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb };
                pvkCmdBeginRenderPass(s_vk.cmd, &b, VK_SUBPASS_CONTENTS_INLINE);
                s_batch.rp_open = 1; t_ms_n++;
                for (int k = 0; k < 2 && reads; k++) {
                    t_wait = 0; vk_ms_own_bind(own); t_read_n++;
                    CHECK(t_wait == 3, "a draw that reads its target has no %s", t_wait & 1 ? "set" : "barrier");
                    pvkCmdDraw(s_vk.cmd, 3, 1, 0, 0);
                    CHECK(vk_ms_draw_pass(n, 0) == rp && vk_ms_draw_pass(n, 1) == rp, "the draws behind it are in another pass");
                }
            }
        } else if (what < 98u) (void)vk_ms_scratch(1280u + rnd(400), 720u + rnd(200));
        else if (t_op % 7u == 0) target(1u + rnd(6));
        if (s_ms.one > VK_MS_OWN_SETS - 2u) s_ms.one = 0;
        s_ms.usets = s_mz.sets = 0; s_batch.n_dead_fb = 0; s_batch.n_dead_img = 0;
    }
    CHECK(t_ms_n > 1000 && t_copy_n > 1000 && (!s_ms.own || t_read_n > 1000u), "too little was tried");
    printf("%s: %s, %d passes, %d of them multisampled, %d copies into a twin, %u draws read their target (way %d), %u images\n", t_bad ? "FAILED" : "ok",
           vk_ms_layout(0) == VK_IMAGE_LAYOUT_GENERAL ? "general layout" : "layouts of targets", t_pass_n, t_ms_n, t_copy_n, t_read_n, s_ms.own, n_im - 1u);
    fflush(stdout);
    _exit(t_bad ? 1 : 0);
}

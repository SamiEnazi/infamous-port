/* vk_guard.inc -- PS3_VK_GUARD=1 (a test switch, off by default): is anything freed while the card's commands still name it?
 * (included by rsx_vulkan_backend.c, installed before the device's functions are loaded)
 *
 * A picture or a buffer that goes while a recorded command names it ends as "device lost", as a crash inside the driver some
 * frames later, or as nothing at all, by the card, the driver and luck. So a run that ends well proves nothing. This looks at the
 * calls themselves, on any card:
 *   NOT SENT YET  it is freed, and a command list that was not submitted yet uses it;
 *   STILL DRAWN   it is freed, and the card has not finished the last submit that uses it (no fence said so);
 *   GONE          a command uses something that was freed before (also through a descriptor set or a framebuffer that kept it);
 *   REWRITTEN     a descriptor set is written while a command list that was not submitted yet uses it;
 *   BEGUN AGAIN   a command list is begun or reset while the card has not finished it.
 * Each with who made it and who freed it, as places in the program (tools: addr2line, or the .pdb). Every pair of places is said
 * three times at most, with a sum at the end of the run.
 *
 * The hooks sit in vkGetDeviceProcAddr, below all others, so the city's, the upscalers' and the overlay's calls are seen as well.
 * Not seen: a second queue (all submits count as one line), texel buffer views, what a library asks the loader for itself, and
 * the rows of the table of all textures (vk_bindless.inc): a row nobody reads may name a view that is gone. A driver that walks
 * them all the same is found with a listener under the driver only. */
#ifdef _WIN32
#include <windows.h>
#else
#include <execinfo.h>
#include <dlfcn.h>
#endif
enum { GD_MEM = 1, GD_IMG, GD_VIEW, GD_BUF, GD_FB, GD_SET, GD_SC, GD_PIPE, GD_QP, GD_LIST, GD_KINDS };
#define GD_OBJS  (1u << 17)
#define GD_CBS   512u
#define GD_STACK 9
#define GD_PARTS 12u                       /* a framebuffer's views */
#define GD_SAID  256u
typedef struct { u32 obj, gen, binding, elem; } vk_gd_ref;
typedef struct {
    u64 h; u32 gen; u8 kind, alive, big, pad;
    u32 w, ht, fmt;                         /* a buffer: its size in w */
    u32 cb, cbser;                          /* the command list that named it last */
    u64 sent;                               /* the last submit that uses it */
    u64 pool;                               /* a set's */
    vk_gd_ref* ref; u32 nref, cref;         /* what it stands on: a view's image, an image's memory, a set's pictures */
    void *made[GD_STACK], *freed[GD_STACK];
} vk_gd_obj;
typedef struct { VkCommandBuffer h; u32 ser, n, cap; int open; u64 sent; vk_gd_ref* use; } vk_gd_cb;   /* open: recorded, not submitted */
static struct {
    int on;
    volatile int lock;
    vk_gd_obj* o; u32 nobj;
    vk_gd_cb cb[GD_CBS]; u32 ncb;
    u64 sent, done;                         /* submits: made, known to be finished */
    struct { u64 fence, sent; } fence[64];
    struct { void* a; void* b; u32 what, n; } said[GD_SAID]; u32 nsaid;
    u32 count[6];
    PFN_vkGetDeviceProcAddr gdpa;
#define GD_FNS(X) \
    X(vkCreateImage) X(vkDestroyImage) X(vkBindImageMemory) X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateBuffer) X(vkDestroyBuffer) \
    X(vkBindBufferMemory) X(vkAllocateMemory) X(vkFreeMemory) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) X(vkAllocateDescriptorSets) \
    X(vkUpdateDescriptorSets) X(vkResetDescriptorPool) X(vkDestroyDescriptorPool) X(vkBeginCommandBuffer) X(vkResetCommandBuffer) X(vkQueueSubmit) \
    X(vkWaitForFences) X(vkGetFenceStatus) X(vkDeviceWaitIdle) X(vkCmdBeginRenderPass) X(vkCmdBindDescriptorSets) X(vkCmdBindVertexBuffers) \
    X(vkCmdBindIndexBuffer) X(vkCmdCopyImage) X(vkCmdBlitImage) X(vkCmdCopyBuffer) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) \
    X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage) X(vkCmdDrawIndexedIndirect) X(vkCmdDrawIndexedIndirectCountKHR) \
    X(vkCmdDispatchIndirect) X(vkCmdFillBuffer) X(vkCmdUpdateBuffer) X(vkCmdPipelineBarrier) \
    X(vkGetSwapchainImagesKHR) X(vkDestroySwapchainKHR) X(vkCreateGraphicsPipelines) X(vkCreateComputePipelines) X(vkDestroyPipeline) \
    X(vkCmdBindPipeline) X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkCmdWriteTimestamp) X(vkCmdResetQueryPool)
#define X(n) PFN_##n n;
    GD_FNS(X)
#undef X
} s_gd;
static const char* const s_gd_kind[GD_KINDS] = { "?", "memory", "image", "view", "buffer", "framebuffer", "descriptor set", "swapchain", "pipeline", "query pool", "command list" };
static const char* const s_gd_what[6] = { "", "NOT SENT YET", "STILL DRAWN", "GONE", "REWRITTEN", "BEGUN AGAIN" };

static void vk_gd_in(void)  { while (__atomic_exchange_n(&s_gd.lock, 1, __ATOMIC_ACQUIRE)) __builtin_ia32_pause(); }
static void vk_gd_out(void) { __atomic_store_n(&s_gd.lock, 0, __ATOMIC_RELEASE); }
static __attribute__((noinline)) void vk_gd_stack(void** out)       /* the first is the hook's own place, or its helper's */
{
    memset(out, 0, GD_STACK * sizeof *out);
#ifdef _WIN32
    CaptureStackBackTrace(1, GD_STACK, out, NULL);
#else
    void* a[GD_STACK + 1];
    const int n = backtrace(a, GD_STACK + 1);
    for (int k = 1; k < n; k++) out[k - 1] = a[k];
#endif
}
static int vk_gd_place(char* out, size_t n, void* p)
{
    if (!p) return 0;
#ifdef _WIN32
    HMODULE m = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const char*)p, &m);
    return snprintf(out, n, " %s0x%llX", m == GetModuleHandleA(NULL) ? "+" : "other+", (unsigned long long)((char*)p - (char*)m));
#else
    Dl_info i;
    memset(&i, 0, sizeof i);
    if (!dladdr(p, &i)) return snprintf(out, n, " %p", p);
    const char* f = i.dli_fname ? strrchr(i.dli_fname, '/') : NULL;
    return snprintf(out, n, " %s+0x%llX", f ? f + 1 : "", (unsigned long long)((char*)p - (char*)i.dli_fbase));
#endif
}
static void vk_gd_places(char* out, size_t n, void* const* s)
{
    size_t k = 0;
    out[0] = 0;
    for (int i = 0; i < GD_STACK && k + 48 < n; i++) k += (size_t)vk_gd_place(out + k, n - k, s[i]);
}

/* ---- the objects (all below: locked) ---- */
static u32 vk_gd_find(int kind, u64 h, int make)
{
    if (!h) return 0;
    u32 k = (u32)((h ^ h >> 29) * 0x9E3779B97F4A7C15ull >> 40) + (u32)kind * 7919u;
    for (u32 t = 0; t < GD_OBJS; t++, k++) {
        vk_gd_obj* o = &s_gd.o[k & (GD_OBJS - 1u)];
        if (!(k & (GD_OBJS - 1u))) continue;                    /* (0 = none) */
        if (o->h == h && o->kind == kind) return k & (GD_OBJS - 1u);
        if (!o->h) {
            if (!make || s_gd.nobj > GD_OBJS / 4u * 3u) return 0;
            s_gd.nobj++;
            o->h = h; o->kind = (u8)kind;
            return k & (GD_OBJS - 1u);
        }
    }
    return 0;
}
static vk_gd_obj* vk_gd_new(int kind, u64 h, u32 w, u32 ht, u32 fmt)
{
    const u32 i = vk_gd_find(kind, h, 1);
    if (!i) return NULL;
    vk_gd_obj* o = &s_gd.o[i];
    o->gen++; o->alive = 1; o->nref = 0; o->big = 0; o->cb = o->cbser = 0; o->sent = 0; o->w = w; o->ht = ht; o->fmt = fmt;
    vk_gd_stack(o->made);
    memset(o->freed, 0, sizeof o->freed);
    return o;
}
static void vk_gd_ref_add(vk_gd_obj* o, u32 to, u32 binding, u32 elem)
{
    if (!o || !to) return;
    const vk_gd_ref r = { to, s_gd.o[to].gen, binding, elem };
    if (o->kind == GD_SET)
        for (u32 k = 0; k < o->nref; k++) if (o->ref[k].binding == binding && o->ref[k].elem == elem) { o->ref[k] = r; return; }
    if (o->nref == o->cref) {
        const u32 c = o->cref ? o->cref * 2u : 4u;
        vk_gd_ref* n = (vk_gd_ref*)realloc(o->ref, c * sizeof *n);
        if (!n) return;
        o->ref = n; o->cref = c;
    }
    o->ref[o->nref++] = r;
}
static void vk_gd_say(int what, const vk_gd_obj* o, const vk_gd_obj* through, void* const* now)
{
    s_gd.count[what]++;
    void* const key = what >= 4 ? now[1] : o->freed[2] ? o->freed[2] : now[2];
    void* const key2 = o->made[2];
    u32 k = 0;
    while (k < s_gd.nsaid && !(s_gd.said[k].a == key && s_gd.said[k].b == key2 && s_gd.said[k].what == (u32)what)) k++;
    if (k == s_gd.nsaid) {
        if (k == GD_SAID) return;
        s_gd.said[k].a = key; s_gd.said[k].b = key2; s_gd.said[k].what = (u32)what; s_gd.said[k].n = 0; s_gd.nsaid++;
    }
    if (++s_gd.said[k].n > 3u) return;
    char a[480], b[480], c[480], t[80];
    vk_gd_places(a, sizeof a, o->made); vk_gd_places(b, sizeof b, o->freed); vk_gd_places(c, sizeof c, now);
    t[0] = 0;
    if (through && through != o) snprintf(t, sizeof t, " (through a %s)", s_gd_kind[through->kind]);
    fprintf(stderr, "[guard] %s: %s %ux%u format %u%s, picture %u | made by%s | freed by%s | now%s\n", s_gd_what[what], s_gd_kind[o->kind],
            o->w, o->ht, o->fmt, t, s_vk.presented, a, b[0] ? b : " -", c);
}

/* ---- the command lists ---- */
static vk_gd_cb* vk_gd_cb_of(VkCommandBuffer h)
{
    for (u32 k = 0; k < s_gd.ncb; k++) if (s_gd.cb[k].h == h) return &s_gd.cb[k];
    if (s_gd.ncb >= GD_CBS) return NULL;
    s_gd.cb[s_gd.ncb].h = h;
    return &s_gd.cb[s_gd.ncb++];
}
static void vk_gd_use(vk_gd_cb* c, u32 i, u32 gen, const vk_gd_obj* through, int depth)
{
    if (!c || !i) return;
    vk_gd_obj* o = &s_gd.o[i];
    const u32 id = (u32)(c - s_gd.cb) + 1u;
    if (o->gen != gen || !o->alive) {
        void* now[GD_STACK];
        vk_gd_stack(now);
        vk_gd_say(3, o, through, now);
        return;
    }
    if (o->cb == id && o->cbser == c->ser) return;
    o->cb = id; o->cbser = c->ser;
    if (c->n == c->cap) {
        const u32 cap = c->cap ? c->cap * 2u : 256u;
        vk_gd_ref* n = (vk_gd_ref*)realloc(c->use, cap * sizeof *n);
        if (!n) return;
        c->use = n; c->cap = cap;
    }
    c->use[c->n++] = (vk_gd_ref){ i, gen, 0, 0 };
    if (depth < 4 && !o->big) for (u32 k = 0; k < o->nref; k++) vk_gd_use(c, o->ref[k].obj, o->ref[k].gen, o, depth + 1);
}
static void vk_gd_name(VkCommandBuffer cb, int kind, u64 h)
{
    const u32 i = vk_gd_find(kind, h, 0);
    if (i) vk_gd_use(vk_gd_cb_of(cb), i, s_gd.o[i].gen, NULL, 0);
}
/* used by a list that was not submitted? */
static int vk_gd_open(u32 i)
{
    const u32 gen = s_gd.o[i].gen;
    for (u32 k = 0; k < s_gd.ncb; k++) {
        const vk_gd_cb* c = &s_gd.cb[k];
        if (c->open) for (u32 n = 0; n < c->n; n++) if (c->use[n].obj == i && c->use[n].gen == gen) return 1;
    }
    return 0;
}
static void vk_gd_gone(int kind, u64 h)
{
    if (!h) return;
    vk_gd_in();
    const u32 i = vk_gd_find(kind, h, 0);
    if (i && s_gd.o[i].alive) {
        vk_gd_obj* o = &s_gd.o[i];
        vk_gd_stack(o->freed);
        if (vk_gd_open(i)) vk_gd_say(1, o, NULL, o->freed);
        else if (o->sent > s_gd.done) vk_gd_say(2, o, NULL, o->freed);
        o->alive = 0;
    }
    vk_gd_out();
}
static void vk_gd_done(u64 n) { if (n > s_gd.done) s_gd.done = n; }

/* ---- the hooks ---- */
#define GD(ret) static VKAPI_ATTR ret VKAPI_CALL
GD(VkResult) gd_vkCreateImage(VkDevice d, const VkImageCreateInfo* i, const VkAllocationCallbacks* a, VkImage* x)
{ const VkResult r = s_gd.vkCreateImage(d, i, a, x); if (r == VK_SUCCESS) { vk_gd_in(); vk_gd_new(GD_IMG, (u64)*x, i->extent.width, i->extent.height, (u32)i->format); vk_gd_out(); } return r; }
GD(void) gd_vkDestroyImage(VkDevice d, VkImage x, const VkAllocationCallbacks* a) { vk_gd_gone(GD_IMG, (u64)x); s_gd.vkDestroyImage(d, x, a); }
GD(VkResult) gd_vkCreateBuffer(VkDevice d, const VkBufferCreateInfo* i, const VkAllocationCallbacks* a, VkBuffer* x)
{ const VkResult r = s_gd.vkCreateBuffer(d, i, a, x); if (r == VK_SUCCESS) { vk_gd_in(); vk_gd_new(GD_BUF, (u64)*x, (u32)i->size, 1, 0); vk_gd_out(); } return r; }
GD(void) gd_vkDestroyBuffer(VkDevice d, VkBuffer x, const VkAllocationCallbacks* a) { vk_gd_gone(GD_BUF, (u64)x); s_gd.vkDestroyBuffer(d, x, a); }
GD(VkResult) gd_vkAllocateMemory(VkDevice d, const VkMemoryAllocateInfo* i, const VkAllocationCallbacks* a, VkDeviceMemory* x)
{ const VkResult r = s_gd.vkAllocateMemory(d, i, a, x); if (r == VK_SUCCESS) { vk_gd_in(); vk_gd_new(GD_MEM, (u64)*x, (u32)(i->allocationSize >> 10), 0, i->memoryTypeIndex); vk_gd_out(); } return r; }
GD(void) gd_vkFreeMemory(VkDevice d, VkDeviceMemory x, const VkAllocationCallbacks* a) { vk_gd_gone(GD_MEM, (u64)x); s_gd.vkFreeMemory(d, x, a); }
static void vk_gd_bind(int kind, u64 h, VkDeviceMemory m)
{ vk_gd_in(); const u32 i = vk_gd_find(kind, h, 0); if (i) { s_gd.o[i].nref = 0; vk_gd_ref_add(&s_gd.o[i], vk_gd_find(GD_MEM, (u64)m, 0), 0, 0); } vk_gd_out(); }
GD(VkResult) gd_vkBindImageMemory(VkDevice d, VkImage x, VkDeviceMemory m, VkDeviceSize o) { vk_gd_bind(GD_IMG, (u64)x, m); return s_gd.vkBindImageMemory(d, x, m, o); }
GD(VkResult) gd_vkBindBufferMemory(VkDevice d, VkBuffer x, VkDeviceMemory m, VkDeviceSize o) { vk_gd_bind(GD_BUF, (u64)x, m); return s_gd.vkBindBufferMemory(d, x, m, o); }
GD(VkResult) gd_vkCreateImageView(VkDevice d, const VkImageViewCreateInfo* i, const VkAllocationCallbacks* a, VkImageView* x)
{
    const VkResult r = s_gd.vkCreateImageView(d, i, a, x);
    if (r != VK_SUCCESS) return r;
    vk_gd_in();
    const u32 im = vk_gd_find(GD_IMG, (u64)i->image, 0);
    vk_gd_obj* o = vk_gd_new(GD_VIEW, (u64)*x, im ? s_gd.o[im].w : 0, im ? s_gd.o[im].ht : 0, (u32)i->format);
    vk_gd_ref_add(o, im, 0, 0);
    vk_gd_out();
    return r;
}
GD(void) gd_vkDestroyImageView(VkDevice d, VkImageView x, const VkAllocationCallbacks* a) { vk_gd_gone(GD_VIEW, (u64)x); s_gd.vkDestroyImageView(d, x, a); }
GD(VkResult) gd_vkCreateFramebuffer(VkDevice d, const VkFramebufferCreateInfo* i, const VkAllocationCallbacks* a, VkFramebuffer* x)
{
    const VkResult r = s_gd.vkCreateFramebuffer(d, i, a, x);
    if (r != VK_SUCCESS) return r;
    vk_gd_in();
    vk_gd_obj* o = vk_gd_new(GD_FB, (u64)*x, i->width, i->height, 0);
    if (!(i->flags & VK_FRAMEBUFFER_CREATE_IMAGELESS_BIT))
        for (u32 k = 0; k < i->attachmentCount && k < GD_PARTS; k++) vk_gd_ref_add(o, vk_gd_find(GD_VIEW, (u64)i->pAttachments[k], 0), k, 0);
    vk_gd_out();
    return r;
}
GD(void) gd_vkDestroyFramebuffer(VkDevice d, VkFramebuffer x, const VkAllocationCallbacks* a) { vk_gd_gone(GD_FB, (u64)x); s_gd.vkDestroyFramebuffer(d, x, a); }
GD(VkResult) gd_vkAllocateDescriptorSets(VkDevice d, const VkDescriptorSetAllocateInfo* i, VkDescriptorSet* x)
{
    const VkResult r = s_gd.vkAllocateDescriptorSets(d, i, x);
    if (r != VK_SUCCESS) return r;
    vk_gd_in();
    for (u32 k = 0; k < i->descriptorSetCount; k++) { vk_gd_obj* o = vk_gd_new(GD_SET, (u64)x[k], k, 0, 0); if (o) o->pool = (u64)i->descriptorPool; }
    vk_gd_out();
    return r;
}
static void vk_gd_pool(VkDescriptorPool p)
{
    vk_gd_in();
    for (u32 i = 1; i < GD_OBJS; i++) if (s_gd.o[i].kind == GD_SET && s_gd.o[i].alive && s_gd.o[i].pool == (u64)p) {
        vk_gd_stack(s_gd.o[i].freed);
        if (vk_gd_open(i)) vk_gd_say(1, &s_gd.o[i], NULL, s_gd.o[i].freed);
        else if (s_gd.o[i].sent > s_gd.done) vk_gd_say(2, &s_gd.o[i], NULL, s_gd.o[i].freed);
        s_gd.o[i].alive = 0; s_gd.o[i].nref = 0;
    }
    vk_gd_out();
}
GD(VkResult) gd_vkResetDescriptorPool(VkDevice d, VkDescriptorPool p, VkDescriptorPoolResetFlags f) { vk_gd_pool(p); return s_gd.vkResetDescriptorPool(d, p, f); }
GD(void) gd_vkDestroyDescriptorPool(VkDevice d, VkDescriptorPool p, const VkAllocationCallbacks* a) { vk_gd_pool(p); s_gd.vkDestroyDescriptorPool(d, p, a); }
GD(void) gd_vkUpdateDescriptorSets(VkDevice d, u32 nw, const VkWriteDescriptorSet* w, u32 nc, const VkCopyDescriptorSet* c)
{
    vk_gd_in();
    for (u32 k = 0; k < nw; k++) {
        const u32 i = vk_gd_find(GD_SET, (u64)w[k].dstSet, 0);
        if (!i) continue;
        vk_gd_obj* o = &s_gd.o[i];
        if (w[k].dstArrayElement + w[k].descriptorCount > 64u) o->big = 1;      /* the table of all textures: its rows come and go */
        if (o->big) continue;
        if (vk_gd_open(i)) { void* now[GD_STACK]; vk_gd_stack(now); vk_gd_say(4, o, NULL, now); }
        for (u32 e = 0; e < w[k].descriptorCount; e++) {
            u32 to = 0;
            if (w[k].descriptorType <= VK_DESCRIPTOR_TYPE_STORAGE_IMAGE || w[k].descriptorType == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT)
                to = w[k].pImageInfo && w[k].descriptorType != VK_DESCRIPTOR_TYPE_SAMPLER ? vk_gd_find(GD_VIEW, (u64)w[k].pImageInfo[e].imageView, 0) : 0;
            else if (w[k].pBufferInfo && w[k].descriptorType >= VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER && w[k].descriptorType <= VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC)
                to = vk_gd_find(GD_BUF, (u64)w[k].pBufferInfo[e].buffer, 0);
            vk_gd_ref_add(o, to, w[k].dstBinding, w[k].dstArrayElement + e);
        }
        o->cb = 0;                              /* (new contents: named again at its next bind) */
    }
    vk_gd_out();
    s_gd.vkUpdateDescriptorSets(d, nw, w, nc, c);
}
static void vk_gd_begin(VkCommandBuffer h, int open)
{
    vk_gd_in();
    vk_gd_cb* c = vk_gd_cb_of(h);
    if (c) {
        if (c->sent > s_gd.done) {
            void* now[GD_STACK];
            vk_gd_stack(now);
            const u32 i = vk_gd_find(GD_LIST, (u64)(uintptr_t)h, 1);
            if (i) { s_gd.o[i].w = c->n; vk_gd_say(5, &s_gd.o[i], NULL, now); }
        }
        c->n = 0; c->ser++; c->open = open; c->sent = 0;
    }
    vk_gd_out();
}
GD(VkResult) gd_vkBeginCommandBuffer(VkCommandBuffer h, const VkCommandBufferBeginInfo* i) { vk_gd_begin(h, 1); return s_gd.vkBeginCommandBuffer(h, i); }
GD(VkResult) gd_vkResetCommandBuffer(VkCommandBuffer h, VkCommandBufferResetFlags f) { vk_gd_begin(h, 0); return s_gd.vkResetCommandBuffer(h, f); }
GD(VkResult) gd_vkQueueSubmit(VkQueue q, u32 n, const VkSubmitInfo* s, VkFence f)
{
    vk_gd_in();
    s_gd.sent++;
    for (u32 k = 0; k < n; k++) for (u32 b = 0; b < s[k].commandBufferCount; b++) {
        vk_gd_cb* c = vk_gd_cb_of(s[k].pCommandBuffers[b]);
        if (!c) continue;
        c->open = 0; c->sent = s_gd.sent;
        for (u32 u = 0; u < c->n; u++) if (s_gd.o[c->use[u].obj].gen == c->use[u].gen) s_gd.o[c->use[u].obj].sent = s_gd.sent;
    }
    if (f) {
        u32 at = 0;
        for (u32 k = 0; k < 64u; k++) { if (s_gd.fence[k].fence == (u64)f) { at = k; break; } if (s_gd.fence[k].sent < s_gd.fence[at].sent) at = k; }
        s_gd.fence[at].fence = (u64)f; s_gd.fence[at].sent = s_gd.sent;
    }
    vk_gd_out();
    return s_gd.vkQueueSubmit(q, n, s, f);
}
static void vk_gd_fence(const VkFence* f, u32 n)
{ vk_gd_in(); for (u32 i = 0; i < n; i++) for (u32 k = 0; k < 64u; k++) if (s_gd.fence[k].fence == (u64)f[i]) vk_gd_done(s_gd.fence[k].sent); vk_gd_out(); }
GD(VkResult) gd_vkWaitForFences(VkDevice d, u32 n, const VkFence* f, VkBool32 all, u64 t)
{ const VkResult r = s_gd.vkWaitForFences(d, n, f, all, t); if (r == VK_SUCCESS && (all || n == 1u)) vk_gd_fence(f, n); return r; }
GD(VkResult) gd_vkGetFenceStatus(VkDevice d, VkFence f) { const VkResult r = s_gd.vkGetFenceStatus(d, f); if (r == VK_SUCCESS) vk_gd_fence(&f, 1); return r; }
GD(VkResult) gd_vkDeviceWaitIdle(VkDevice d)
{ const u64 n = __atomic_load_n(&s_gd.sent, __ATOMIC_ACQUIRE); const VkResult r = s_gd.vkDeviceWaitIdle(d); vk_gd_in(); vk_gd_done(n); vk_gd_out(); return r; }
#define GD_USE(...) { vk_gd_in(); __VA_ARGS__; vk_gd_out(); }
GD(void) gd_vkCmdBeginRenderPass(VkCommandBuffer h, const VkRenderPassBeginInfo* i, VkSubpassContents c)
{ GD_USE(vk_gd_name(h, GD_FB, (u64)i->framebuffer)) s_gd.vkCmdBeginRenderPass(h, i, c); }
GD(void) gd_vkCmdBindDescriptorSets(VkCommandBuffer h, VkPipelineBindPoint p, VkPipelineLayout l, u32 f, u32 n, const VkDescriptorSet* s, u32 nd, const u32* o)
{ GD_USE(for (u32 k = 0; k < n; k++) vk_gd_name(h, GD_SET, (u64)s[k])) s_gd.vkCmdBindDescriptorSets(h, p, l, f, n, s, nd, o); }
GD(void) gd_vkCmdBindVertexBuffers(VkCommandBuffer h, u32 f, u32 n, const VkBuffer* b, const VkDeviceSize* o)
{ GD_USE(for (u32 k = 0; k < n; k++) vk_gd_name(h, GD_BUF, (u64)b[k])) s_gd.vkCmdBindVertexBuffers(h, f, n, b, o); }
GD(void) gd_vkCmdBindIndexBuffer(VkCommandBuffer h, VkBuffer b, VkDeviceSize o, VkIndexType t) { GD_USE(vk_gd_name(h, GD_BUF, (u64)b)) s_gd.vkCmdBindIndexBuffer(h, b, o, t); }
GD(void) gd_vkCmdCopyImage(VkCommandBuffer h, VkImage a, VkImageLayout la, VkImage b, VkImageLayout lb, u32 n, const VkImageCopy* r)
{ GD_USE(vk_gd_name(h, GD_IMG, (u64)a); vk_gd_name(h, GD_IMG, (u64)b)) s_gd.vkCmdCopyImage(h, a, la, b, lb, n, r); }
GD(void) gd_vkCmdBlitImage(VkCommandBuffer h, VkImage a, VkImageLayout la, VkImage b, VkImageLayout lb, u32 n, const VkImageBlit* r, VkFilter f)
{ GD_USE(vk_gd_name(h, GD_IMG, (u64)a); vk_gd_name(h, GD_IMG, (u64)b)) s_gd.vkCmdBlitImage(h, a, la, b, lb, n, r, f); }
GD(void) gd_vkCmdCopyBuffer(VkCommandBuffer h, VkBuffer a, VkBuffer b, u32 n, const VkBufferCopy* r)
{ GD_USE(vk_gd_name(h, GD_BUF, (u64)a); vk_gd_name(h, GD_BUF, (u64)b)) s_gd.vkCmdCopyBuffer(h, a, b, n, r); }
GD(void) gd_vkCmdCopyBufferToImage(VkCommandBuffer h, VkBuffer a, VkImage b, VkImageLayout l, u32 n, const VkBufferImageCopy* r)
{ GD_USE(vk_gd_name(h, GD_BUF, (u64)a); vk_gd_name(h, GD_IMG, (u64)b)) s_gd.vkCmdCopyBufferToImage(h, a, b, l, n, r); }
GD(void) gd_vkCmdCopyImageToBuffer(VkCommandBuffer h, VkImage a, VkImageLayout l, VkBuffer b, u32 n, const VkBufferImageCopy* r)
{ GD_USE(vk_gd_name(h, GD_IMG, (u64)a); vk_gd_name(h, GD_BUF, (u64)b)) s_gd.vkCmdCopyImageToBuffer(h, a, l, b, n, r); }
GD(void) gd_vkCmdClearColorImage(VkCommandBuffer h, VkImage a, VkImageLayout l, const VkClearColorValue* c, u32 n, const VkImageSubresourceRange* r)
{ GD_USE(vk_gd_name(h, GD_IMG, (u64)a)) s_gd.vkCmdClearColorImage(h, a, l, c, n, r); }
GD(void) gd_vkCmdClearDepthStencilImage(VkCommandBuffer h, VkImage a, VkImageLayout l, const VkClearDepthStencilValue* c, u32 n, const VkImageSubresourceRange* r)
{ GD_USE(vk_gd_name(h, GD_IMG, (u64)a)) s_gd.vkCmdClearDepthStencilImage(h, a, l, c, n, r); }
GD(void) gd_vkCmdDrawIndexedIndirect(VkCommandBuffer h, VkBuffer b, VkDeviceSize o, u32 n, u32 s) { GD_USE(vk_gd_name(h, GD_BUF, (u64)b)) s_gd.vkCmdDrawIndexedIndirect(h, b, o, n, s); }
GD(void) gd_vkCmdDrawIndexedIndirectCountKHR(VkCommandBuffer h, VkBuffer b, VkDeviceSize o, VkBuffer c, VkDeviceSize co, u32 n, u32 s)
{ GD_USE(vk_gd_name(h, GD_BUF, (u64)b); vk_gd_name(h, GD_BUF, (u64)c)) s_gd.vkCmdDrawIndexedIndirectCountKHR(h, b, o, c, co, n, s); }
GD(void) gd_vkCmdDispatchIndirect(VkCommandBuffer h, VkBuffer b, VkDeviceSize o) { GD_USE(vk_gd_name(h, GD_BUF, (u64)b)) s_gd.vkCmdDispatchIndirect(h, b, o); }
GD(void) gd_vkCmdFillBuffer(VkCommandBuffer h, VkBuffer b, VkDeviceSize o, VkDeviceSize n, u32 v) { GD_USE(vk_gd_name(h, GD_BUF, (u64)b)) s_gd.vkCmdFillBuffer(h, b, o, n, v); }
GD(void) gd_vkCmdUpdateBuffer(VkCommandBuffer h, VkBuffer b, VkDeviceSize o, VkDeviceSize n, const void* v) { GD_USE(vk_gd_name(h, GD_BUF, (u64)b)) s_gd.vkCmdUpdateBuffer(h, b, o, n, v); }
GD(void) gd_vkCmdPipelineBarrier(VkCommandBuffer h, VkPipelineStageFlags a, VkPipelineStageFlags b, VkDependencyFlags f, u32 nm, const VkMemoryBarrier* m,
                                 u32 nb, const VkBufferMemoryBarrier* bb, u32 ni, const VkImageMemoryBarrier* ib)
{
    if (nb | ni) GD_USE(for (u32 k = 0; k < nb; k++) vk_gd_name(h, GD_BUF, (u64)bb[k].buffer); for (u32 k = 0; k < ni; k++) vk_gd_name(h, GD_IMG, (u64)ib[k].image))
    s_gd.vkCmdPipelineBarrier(h, a, b, f, nm, m, nb, bb, ni, ib);
}
/* the window's pictures: they go with their swapchain */
GD(VkResult) gd_vkGetSwapchainImagesKHR(VkDevice d, VkSwapchainKHR s, u32* n, VkImage* x)
{
    const VkResult r = s_gd.vkGetSwapchainImagesKHR(d, s, n, x);
    if (r != VK_SUCCESS || !x) return r;
    vk_gd_in();
    vk_gd_obj* o = vk_gd_new(GD_SC, (u64)s, *n, 0, 0);
    const u32 sc = vk_gd_find(GD_SC, (u64)s, 0);
    if (o) for (u32 k = 0; k < *n; k++) vk_gd_ref_add(vk_gd_new(GD_IMG, (u64)x[k], k, 0, 0), sc, 0, 0);
    vk_gd_out();
    return r;
}
GD(void) gd_vkDestroySwapchainKHR(VkDevice d, VkSwapchainKHR s, const VkAllocationCallbacks* a)
{
    if (s) {
        vk_gd_in();
        const u32 sc = vk_gd_find(GD_SC, (u64)s, 0);
        for (u32 i = 1; sc && i < GD_OBJS; i++) if (s_gd.o[i].kind == GD_IMG && s_gd.o[i].alive && s_gd.o[i].nref == 1u && s_gd.o[i].ref[0].obj == sc) {
            vk_gd_stack(s_gd.o[i].freed);
            s_gd.o[i].alive = 0;
        }
        vk_gd_out();
        vk_gd_gone(GD_SC, (u64)s);
    }
    s_gd.vkDestroySwapchainKHR(d, s, a);
}
static void vk_gd_made(int kind, const VkPipeline* x, u32 n) { vk_gd_in(); for (u32 k = 0; k < n; k++) if (x[k]) vk_gd_new(kind, (u64)x[k], 0, 0, 0); vk_gd_out(); }
GD(VkResult) gd_vkCreateGraphicsPipelines(VkDevice d, VkPipelineCache c, u32 n, const VkGraphicsPipelineCreateInfo* i, const VkAllocationCallbacks* a, VkPipeline* x)
{ const VkResult r = s_gd.vkCreateGraphicsPipelines(d, c, n, i, a, x); if (r == VK_SUCCESS) vk_gd_made(GD_PIPE, x, n); return r; }
GD(VkResult) gd_vkCreateComputePipelines(VkDevice d, VkPipelineCache c, u32 n, const VkComputePipelineCreateInfo* i, const VkAllocationCallbacks* a, VkPipeline* x)
{ const VkResult r = s_gd.vkCreateComputePipelines(d, c, n, i, a, x); if (r == VK_SUCCESS) vk_gd_made(GD_PIPE, x, n); return r; }
GD(void) gd_vkDestroyPipeline(VkDevice d, VkPipeline x, const VkAllocationCallbacks* a) { vk_gd_gone(GD_PIPE, (u64)x); s_gd.vkDestroyPipeline(d, x, a); }
GD(void) gd_vkCmdBindPipeline(VkCommandBuffer h, VkPipelineBindPoint p, VkPipeline x) { GD_USE(vk_gd_name(h, GD_PIPE, (u64)x)) s_gd.vkCmdBindPipeline(h, p, x); }
GD(VkResult) gd_vkCreateQueryPool(VkDevice d, const VkQueryPoolCreateInfo* i, const VkAllocationCallbacks* a, VkQueryPool* x)
{ const VkResult r = s_gd.vkCreateQueryPool(d, i, a, x); if (r == VK_SUCCESS) { vk_gd_in(); vk_gd_new(GD_QP, (u64)*x, i->queryCount, 0, 0); vk_gd_out(); } return r; }
GD(void) gd_vkDestroyQueryPool(VkDevice d, VkQueryPool x, const VkAllocationCallbacks* a) { vk_gd_gone(GD_QP, (u64)x); s_gd.vkDestroyQueryPool(d, x, a); }
GD(void) gd_vkCmdWriteTimestamp(VkCommandBuffer h, VkPipelineStageFlagBits s, VkQueryPool x, u32 q) { GD_USE(vk_gd_name(h, GD_QP, (u64)x)) s_gd.vkCmdWriteTimestamp(h, s, x, q); }
GD(void) gd_vkCmdResetQueryPool(VkCommandBuffer h, VkQueryPool x, u32 f, u32 n) { GD_USE(vk_gd_name(h, GD_QP, (u64)x)) s_gd.vkCmdResetQueryPool(h, x, f, n); }
#undef GD_USE
#undef GD
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_gd_gdpa(VkDevice d, const char* n)
{
    const PFN_vkVoidFunction f = s_gd.gdpa(d, n);
    if (!f || !n) return f;
#define X(name) if (!strcmp(n, #name)) { s_gd.name = (PFN_##name)f; return (PFN_vkVoidFunction)gd_##name; }
    GD_FNS(X)
#undef X
    if (!strcmp(n, "vkCmdDrawIndexedIndirectCount")) { s_gd.vkCmdDrawIndexedIndirectCountKHR = (PFN_vkCmdDrawIndexedIndirectCountKHR)f; return (PFN_vkVoidFunction)gd_vkCmdDrawIndexedIndirectCountKHR; }
    return f;
}
/* the sum, at the end of the run and when the driver stops */
static void vk_gd_report(void)
{
    if (!s_gd.on) return;
    fprintf(stderr, "[guard] %u objects followed, %llu submits: %u freed before their commands were sent, %u freed while the card drew, %u used after they were gone, %u sets rewritten under recorded commands, %u command lists begun again too early\n",
            s_gd.nobj, (unsigned long long)s_gd.sent, s_gd.count[1], s_gd.count[2], s_gd.count[3], s_gd.count[4], s_gd.count[5]);
}
static void vk_gd_install(void)
{
    if (pvkGetDeviceProcAddr == vk_gd_gdpa) return;
    const char* e = getenv("PS3_VK_GUARD");
    if (!e || *e != '1') return;
    if (!s_gd.o) s_gd.o = (vk_gd_obj*)calloc(GD_OBJS, sizeof *s_gd.o);
    if (!s_gd.o) return;
    s_gd.on = 1;
    s_gd.gdpa = pvkGetDeviceProcAddr;
    pvkGetDeviceProcAddr = vk_gd_gdpa;
    atexit(vk_gd_report);
    fprintf(stderr, "[guard] every picture, buffer and descriptor set is followed from here on (PS3_VK_GUARD, slow)\n");
}

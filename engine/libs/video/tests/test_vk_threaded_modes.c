/*
 * vk_threaded_rec.h alone, in its three modes (PS3RECOMP_VK_THREADED=0, 1, 3). No GPU, no game: the Vulkan calls are the test's own and
 * write down who calls them. Frames as the backend makes them: draws, a submit in the middle, the present, two slots in turn.
 * Checked: which thread draws, submits and presents; everything in its order; a slot's command pool never in two threads at a time
 * (=3: the reason for a pool per slot); a submit or a destroy of the caller's own comes behind all that is queued; no wake is lost.
 *
 *   python -I one_file_win.py test_vk_threaded_modes.c -I <Vulkan-Headers>/include
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "ps3emu/ps3types.h"
#include "ps3emu/ps3_ftrace.h"
#include "ps3emu/ps3_hitchcatch.h"
#include "rsx_draw_engine.h"
#define PFNS(X) \
    X(vkCmdPipelineBarrier) X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage) X(vkCmdCopyImageToBuffer) X(vkCmdCopyBufferToImage) \
    X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCmdBindPipeline) X(vkCmdBindVertexBuffers) X(vkCmdBindDescriptorSets) \
    X(vkCmdPushConstants) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdDraw) X(vkCmdSetStencilReference) X(vkCmdBindIndexBuffer) \
    X(vkCmdDrawIndexed) X(vkCmdSetDepthBias) X(vkCmdSetDepthBounds) X(vkCmdBlitImage) X(vkCmdCopyImage) X(vkCmdResetQueryPool) \
    X(vkCmdWriteTimestamp) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandBuffer) X(vkUpdateDescriptorSets) \
    X(vkQueueSubmit) X(vkDestroyImage) X(vkDestroyImageView) X(vkDestroyBuffer) X(vkFreeMemory) X(vkDestroyFramebuffer) \
    X(vkDestroySampler) X(vkDestroyPipeline) X(vkDestroyRenderPass) X(vkDestroyDescriptorPool) X(vkResetDescriptorPool) X(vkDestroyQueryPool)
#define DECL(n) static PFN_##n p##n;
PFNS(DECL)
#include "../vk_threaded_rec.h"

static int t_bad;
#define CHECK(c, ...) do { if (!(c) && t_bad++ < 10) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define CB(slot, part) ((VkCommandBuffer)(uintptr_t)(0x1000u + (slot) * 0x100u + (part)))
#define SLOT(cb) (((u32)(uintptr_t)(cb) - 0x1000u) >> 8)
static DWORD t_main;
static volatile LONG t_pool[2];                     /* who records out of the slot's pool now */
static volatile LONG t_draws[2], t_subs, t_pres, t_off_main;    /* draws in the slot's open part; submits; presents; draws by the worker */
static u32 t_order;                                 /* submits and presents in the order the queue saw them: a checksum */

static void in(VkCommandBuffer cb)
{
    const LONG me = (LONG)GetCurrentThreadId(), was = InterlockedCompareExchange(&t_pool[SLOT(cb)], me, 0);
    CHECK(!was, "slot %u's pool in two threads", SLOT(cb));
}
static void out(VkCommandBuffer cb) { InterlockedExchange(&t_pool[SLOT(cb)], 0); }
static VkResult VKAPI_PTR f_begin(VkCommandBuffer cb, const VkCommandBufferBeginInfo* i) { (void)i; in(cb); t_draws[SLOT(cb)] = 0; out(cb); return VK_SUCCESS; }
static VkResult VKAPI_PTR f_end(VkCommandBuffer cb) { in(cb); out(cb); return VK_SUCCESS; }
static void VKAPI_PTR f_draw(VkCommandBuffer cb, u32 a, u32 b, u32 c, u32 d)
{
    (void)b; (void)c; (void)d;
    in(cb);
    CHECK((u32)t_draws[SLOT(cb)] == a, "slot %u: draw %u where %ld was due", SLOT(cb), a, (long)t_draws[SLOT(cb)]);
    t_draws[SLOT(cb)]++;
    if (GetCurrentThreadId() != t_main) t_off_main++;
    out(cb);
}
static VkResult VKAPI_PTR f_submit(VkQueue q, u32 n, const VkSubmitInfo* s, VkFence f)
{
    (void)q; (void)f;
    if (n && s->commandBufferCount) { t_order = t_order * 31u + (u32)(uintptr_t)s->pCommandBuffers[0]; t_subs++; }
    return VK_SUCCESS;
}
static u64 t_done_at_destroy;
static void VKAPI_PTR f_destroy(VkDevice d, VkBuffer b, const VkAllocationCallbacks* a) { (void)d; (void)b; (void)a; t_done_at_destroy = s_tq_pres_done; }

static void submit(VkCommandBuffer cb)
{
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
    pvkQueueSubmit(NULL, 1, &si, VK_NULL_HANDLE);
}
static void part_run(const u8* a) { VkCommandBuffer cb; memcpy(&cb, a, sizeof cb); submit(cb); }
static void vk_present_exec(const tq_present_rec* r)        /* as vk_present_finish: records behind the frame, then submits */
{
    CHECK(GetCurrentThreadId() != t_main, "a queued present on the caller's thread");
    in(r->h.cb);
    for (int k = 0; k < 400; k++) _mm_pause();
    out(r->h.cb);
    submit(r->h.cb);
    t_pres++;
}

/* the rest of the runtime's answers */
int (*g_rsx_diag_backend)(char* buf, int size);
void rsx_diag_wait(const char* what) { (void)what; }
void rsx_diag_thread_here(int who) { (void)who; }
int rsx_tc(int id) { (void)id; return 0; }
int ps3_host_cores(void) { return 4; }
int ps3_host_cpus(void) { return 8; }
int ps3_host_few_cpus(void) { return 1; }
int ps3_host_low_power(void) { return 1; }
double ps3_host_tsc_per_us(void) { return 3000.0; }
void ps3_host_place_driver(void* t) { (void)t; }
void ps3_hc_thread_begin(int kind, unsigned id, const char* name, const ps3_hc_spu_view* spu) { (void)kind; (void)id; (void)name; (void)spu; }
void rsx_lim_event(int id, int kind, const char* what) { (void)id; (void)kind; (void)what; }

static u32 run(const char* mode, int frames)
{
#define FN(n, f) p##n = f;
    FN(vkBeginCommandBuffer, f_begin) FN(vkEndCommandBuffer, f_end) FN(vkCmdDraw, f_draw) FN(vkQueueSubmit, f_submit) FN(vkDestroyBuffer, f_destroy)
    const PFN_vkCmdDraw draw0 = pvkCmdDraw; const PFN_vkDestroyBuffer destroy0 = pvkDestroyBuffer;
#ifdef _WIN32
    _putenv_s("PS3RECOMP_VK_THREADED", mode);
#else
    setenv("PS3RECOMP_VK_THREADED", mode, 1);
#endif
    t_subs = t_pres = t_off_main = 0; t_order = 0;
    vk_tq_install();
    const int m = mode[0] - '0';
    CHECK(s_tq.running == (m != 0) && s_tq.on == (m == 1), "mode %d: running %d, on %d", m, s_tq.running, s_tq.on);
    CHECK((pvkCmdDraw != draw0) == (m == 1) && (pvkDestroyBuffer != destroy0) == (m != 0), "mode %d: the wrong calls go another way", m);
    CHECK(vk_tq_running() == (m == 1), "mode %d: the menu's answer", m);
    const u64 sent0 = s_tq_pres_sent;
    const u64 t0 = ps3_ft_now();
    for (int f = 0; f < frames; f++) {
        const u32 slot = (u32)f & 1u;
        for (u32 part = 0; part < 2u; part++) {
            const VkCommandBuffer cb = CB(slot, part);
            const VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
            pvkBeginCommandBuffer(cb, &bi);
            for (u32 d = 0; d < 20u; d++) pvkCmdDraw(cb, d, 1, 0, 0);
            if (part == 1u) break;
            pvkEndCommandBuffer(cb);
            tq_bcall* r = (tq_bcall*)(void*)tq_room(TQ_BCALL, (u32)(sizeof(tq_bcall) + sizeof cb), cb);
            CHECK(!!r == (m != 0), "mode %d: a part's submit is %squeued", m, r ? "" : "not ");
            if (r) { r->run = part_run; memcpy(r + 1, &cb, sizeof cb); tq_commit((const u8*)r); tq_wake_force(); }
            else submit(cb);
        }
        const VkCommandBuffer cb = CB(slot, 1u);
        tq_present_rec* p = (tq_present_rec*)(void*)tq_room(TQ_PRESENT, sizeof *p, cb);
        if (p) { p->seq = ++s_tq_pres_sent; tq_commit((const u8*)p); tq_wake_force(); }
        else submit(cb);
        if (f % 7 == 3) {                           /* something is given back in between: behind everything queued */
            pvkDestroyBuffer(NULL, VK_NULL_HANDLE, NULL);
            CHECK(!p || t_done_at_destroy == s_tq_pres_sent, "mode %d: a destroy went ahead of a present", m);
        }
        vk_tq_present_wait(s_tq_pres_sent - (p ? 1u : 0u));      /* the slot that comes now: its present is through */
    }
    vk_tq_sync();
    const double ms = (double)(ps3_ft_now() - t0) / 1e6;
    CHECK(t_subs == 2 * frames, "mode %d: %ld submits in %d frames", m, (long)t_subs, frames);
    CHECK(t_pres == (m ? frames : 0) && s_tq_pres_done == s_tq_pres_sent, "mode %d: %ld presents by the worker", m, (long)t_pres);
    CHECK(t_off_main == (m == 1 ? 40 * frames : 0), "mode %d: %ld draws by the worker", m, (long)t_off_main);
    CHECK(ms < 0.5 * frames, "mode %d: %.3f ms a frame -- wakes are lost", m, ms / frames);
    printf("mode %d: %d frames, %.1f us each, %llu presents queued\n", m, frames, 1e3 * ms / frames, (unsigned long long)(s_tq_pres_sent - sent0));
    if (m) vk_tq_stop();
    CHECK(!s_tq.on && !s_tq.running, "mode %d: still there after the stop", m);
    return t_order;
}

int main(void)
{
    t_main = GetCurrentThreadId();
    const u32 a = run("0", 20000);
    const u32 b = run("1", 20000);
    s_tq_quit = 0;                      /* the backend stops it once, at the end; the positions go on where they were */
    const u32 c = run("3", 20000);
    CHECK(a == b && a == c, "the queue saw another order: %08x %08x %08x", a, b, c);
    printf(t_bad ? "%d failed\n" : "test_vk_threaded_modes: ok\n", t_bad);
    return t_bad ? 1 : 0;
}

/*
 * The ways the frame's passes leave work out (vk_postfx.c), each against the way before it, on the GPU, headless, no game: a made-up
 * picture goes through both and every byte must be the same.
 *   PS3_VK_AA_NOCOPY      the anti-aliasing and the sharpening on the picture itself, not on a copy of it (vk_postfx_frame_in)
 *   PS3_VK_SMAA_NOCLEAR   SMAA's weights without a clear before them (their picture holds another frame's then)
 *   PS3_VK_SMAA_STENCIL   ... or drawn only where an edge is
 *   PS3_VK_PRESENT_DIRECT the present's scale from pictures that take turns (vk_postfx_src_serial), not from the display image
 * With "time" as its argument: also the GPU's milliseconds of each way at 1280x720 (with nothing else on the card).
 * With the Khronos validation layer on the PC its messages count as failures, synchronization's as well.
 * Built and run by test_vk_postfx_same_win.py. Exit 0 = the same.
 */
#include <windows.h>
#include "../vk_postfx.c"

void ps3_problem(const char* kind, const char* fmt, ...) { va_list a; va_start(a, fmt); printf("[problem] %s: ", kind); vprintf(fmt, a); printf("\n"); va_end(a); }
int  vk_image_ahead_take(VkFormat f, uint32_t w, uint32_t h, VkImageUsageFlags u, VkImage* i, VkDeviceMemory* m, VkImageView* v)
{ (void)f; (void)w; (void)h; (void)u; (void)i; (void)m; (void)v; return 0; }
void vk_image_ahead_note(VkFormat f, uint32_t w, uint32_t h, VkImageUsageFlags u, int made) { (void)f; (void)w; (void)h; (void)u; (void)made; }

static int t_bad;
static void die(const char* w) { printf("[FAIL] %s\n", w); exit(1); }
#define CK(x) do { if ((x) != VK_SUCCESS) die(#x); } while (0)
#define FNS(X) X(vkGetDeviceQueue) X(vkCreateCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) \
    X(vkResetCommandBuffer) X(vkQueueSubmit) X(vkQueueWaitIdle)
#define DECL(n) static PFN_##n t_##n;
FNS(DECL)
static VkQueue t_q; static VkCommandBuffer t_cb; static VkQueryPool t_qp;
static VKAPI_ATTR VkBool32 VKAPI_CALL t_msg(VkDebugUtilsMessageSeverityFlagBitsEXT s, VkDebugUtilsMessageTypeFlagsEXT t, const VkDebugUtilsMessengerCallbackDataEXT* d, void* u)
{ (void)s; (void)t; (void)u; if (t_bad++ < 20) printf("[layer] %s\n", d->pMessage); return VK_FALSE; }

static void device(void)
{
    HMODULE dll = LoadLibraryA("vulkan-1.dll");
    if (!dll) { printf("[SKIP] no Vulkan loader\n"); exit(0); }
    PFN_vkGetInstanceProcAddr gip = (PFN_vkGetInstanceProcAddr)(void*)GetProcAddress(dll, "vkGetInstanceProcAddr");
    PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gip(NULL, "vkCreateInstance");
    PFN_vkEnumerateInstanceLayerProperties el = (PFN_vkEnumerateInstanceLayerProperties)gip(NULL, "vkEnumerateInstanceLayerProperties");
    static VkLayerProperties lp[64]; uint32_t nl = 64; int layer = 0;
    if (el) el(&nl, lp); else nl = 0;
    for (uint32_t k = 0; k < nl && k < 64; k++) layer |= !strcmp(lp[k].layerName, "VK_LAYER_KHRONOS_validation");
    const char* ln[1] = { "VK_LAYER_KHRONOS_validation" }; const char* xn[2] = { "VK_EXT_debug_utils", "VK_EXT_validation_features" };
    const VkValidationFeatureEnableEXT fe[1] = { VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT };
    VkDebugUtilsMessengerCreateInfoEXT mi = { .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
        .messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, .pfnUserCallback = t_msg };
    VkValidationFeaturesEXT vf = { .sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT, .pNext = &mi, .enabledValidationFeatureCount = 1, .pEnabledValidationFeatures = fe };
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_0 };
    VkInstanceCreateInfo ii = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    if (layer) { ii.pNext = &vf; ii.enabledLayerCount = 1; ii.ppEnabledLayerNames = ln; ii.enabledExtensionCount = 2; ii.ppEnabledExtensionNames = xn; }
    VkInstance inst;
    CK(ci(&ii, NULL, &inst));
#define I(n) PFN_##n n = (PFN_##n)gip(inst, #n)
    I(vkEnumeratePhysicalDevices); I(vkCreateDevice); I(vkGetPhysicalDeviceProperties); I(vkGetDeviceProcAddr);
    if (layer) { I(vkCreateDebugUtilsMessengerEXT); VkDebugUtilsMessengerEXT m; if (vkCreateDebugUtilsMessengerEXT) CK(vkCreateDebugUtilsMessengerEXT(inst, &mi, NULL, &m)); }
    VkPhysicalDevice pd[8]; uint32_t n = 8; vkEnumeratePhysicalDevices(inst, &n, pd);
    if (!n) { printf("[SKIP] no Vulkan device\n"); exit(0); }
    VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(pd[0], &pp);
    printf("device: %s, validation layer: %s\n", pp.deviceName, layer ? "yes" : "not on this PC");
    const float pr = 1.0f;
    VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &pr };
    VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi };
    VkDevice dev;
    CK(vkCreateDevice(pd[0], &di, NULL, &dev));
#define L(x) if (!(t_##x = (PFN_##x)vkGetDeviceProcAddr(dev, #x))) die(#x);
    FNS(L)
    if (vk_postfx_init(inst, pd[0], dev, gip, vkGetDeviceProcAddr, VK_NULL_HANDLE)) die("vk_postfx_init");
    t_vkGetDeviceQueue(dev, 0, 0, &t_q);
    VkCommandPool cp; VkCommandPoolCreateInfo cpi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
    CK(t_vkCreateCommandPool(dev, &cpi, NULL, &cp));
    VkCommandBufferAllocateInfo ca = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .commandBufferCount = 1 };
    CK(t_vkAllocateCommandBuffers(dev, &ca, &t_cb));
    VkQueryPoolCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 };
    CK(qvkCreateQueryPool(dev, &qci, NULL, &t_qp));
}
static void begin(void)
{
    CK(t_vkResetCommandBuffer(t_cb, 0));
    const VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    CK(t_vkBeginCommandBuffer(t_cb, &bi));
}
static void finish(void)
{
    CK(t_vkEndCommandBuffer(t_cb));
    const VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &t_cb };
    CK(t_vkQueueSubmit(t_q, 1, &si, VK_NULL_HANDLE)); CK(t_vkQueueWaitIdle(t_q));
}
static VkBuffer s_buf; static uint8_t* s_map;       /* staging: the picture, then the two results */
enum { ROOM = 1920 * 1080 * 4 };
static void staging(void)
{
    const VkBufferCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 3u * ROOM, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    CK(qvkCreateBuffer(P.dev, &ci, NULL, &s_buf));
    VkMemoryRequirements r; qvkGetBufferMemoryRequirements(P.dev, s_buf, &r);
    uint32_t t; if (pfx_memtype(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &t)) die("staging memory");
    const VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = r.size, .memoryTypeIndex = t };
    VkDeviceMemory m; CK(qvkAllocateMemory(P.dev, &ai, NULL, &m)); CK(qvkBindBufferMemory(P.dev, s_buf, m, 0));
    CK(qvkMapMemory(P.dev, m, 0, VK_WHOLE_SIZE, 0, (void**)&s_map));
}
static VkBufferImageCopy region(uint32_t w, uint32_t h, VkDeviceSize at)
{ return (VkBufferImageCopy){ .bufferOffset = at, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { w, h, 1 } }; }
static void load(const pfx_image* im) { const VkBufferImageCopy r = region(im->w, im->h, 0); pfx_barrier(t_cb); qvkCmdCopyBufferToImage(t_cb, s_buf, im->img, VK_IMAGE_LAYOUT_GENERAL, 1, &r); pfx_barrier(t_cb); }
static void save(VkImage im, uint32_t w, uint32_t h, int slot) { const VkBufferImageCopy r = region(w, h, (VkDeviceSize)(1 + slot) * ROOM); pfx_barrier(t_cb); qvkCmdCopyImageToBuffer(t_cb, im, VK_IMAGE_LAYOUT_GENERAL, s_buf, 1, &r); pfx_barrier(t_cb); }
static void copy(VkImage a, VkImage b, uint32_t w, uint32_t h)
{
    const VkImageCopy c = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .extent = { w, h, 1 } };
    pfx_barrier(t_cb); qvkCmdCopyImage(t_cb, a, VK_IMAGE_LAYOUT_GENERAL, b, VK_IMAGE_LAYOUT_GENERAL, 1, &c); pfx_barrier(t_cb);
}

/* boxes and slanted lines over a gradient, single points, a noisy corner; each number another picture */
static uint32_t s_rnd;
static uint32_t rnd(void) { s_rnd ^= s_rnd << 13; s_rnd ^= s_rnd >> 17; s_rnd ^= s_rnd << 5; return s_rnd; }
static void paint(uint32_t w, uint32_t h, uint32_t n)
{
    uint32_t* p = (uint32_t*)s_map;
    s_rnd = 0x9E3779B9u * (n + 1u);
    for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) p[y * w + x] = (x * 200u / w) | (y * 200u / h) << 8 | 0x40u << 16 | (rnd() & 0xFFu) << 24;
    for (int k = 0; k < 60; k++) {
        const uint32_t c = rnd(), x0 = rnd() % w, y0 = rnd() % h, bw = 4u + rnd() % 200u, bh = 4u + rnd() % 120u, sl = rnd() % 5u;
        for (uint32_t y = y0; y < h && y < y0 + bh; y++) for (uint32_t x = x0 + (y - y0) * sl / 3u, e = x + bw; x < w && x < e; x++) p[y * w + x] = c;
    }
    for (int k = 0; k < 500; k++) p[rnd() % (w * h)] = rnd();
    for (uint32_t y = 0; y < h / 6u; y++) for (uint32_t x = 0; x < w / 6u; x++) p[y * w + x] = rnd();
}
static uint64_t differ(uint32_t w, uint32_t h) { uint64_t n = 0; const uint32_t *a = (const uint32_t*)(s_map + ROOM), *b = (const uint32_t*)(s_map + 2 * (size_t)ROOM); for (size_t i = 0; i < (size_t)w * h; i++) n += a[i] != b[i]; return n; }

static pfx_image t_o[3], t_lo, t_di;                /* the display buffers; the copy the passes read before; the display image */
static void make(pfx_image* im, uint32_t w, uint32_t h)
{
    if (pfx_image_make(im, VK_FORMAT_R8G8B8A8_UNORM, w, h, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                       VK_IMAGE_USAGE_TRANSFER_DST_BIT, vk_postfx_out_rp())) die("image");
    pfx_to_general(t_cb, im->img);
}
/* vk_ip_finish, both ways */
static void passes(const pfx_image* o, int in, uint32_t serial)
{
    VkImage out = VK_NULL_HANDLE;
    int r;
    if (in) r = vk_postfx_frame_in(t_cb, o->img, o->view, serial, o->w, o->h, &out, o->fb);
    else { copy(o->img, t_lo.img, o->w, o->h); r = vk_postfx_frame_to(t_cb, t_lo.img, t_lo.view, o->w, o->h, &out, o->fb); }
    if (r && out) copy(out, o->img, o->w, o->h);
    pfx_barrier(t_cb);
}
static void ways(int in, int noclear, int stencil) { (void)in; s_smaa_noclear = noclear; s_smaa_stencil = stencil; }

int main(int argc, char** argv)
{
    device(); staging();
    static const uint32_t size[3][2] = { { 1280, 720 }, { 1366, 768 }, { 1680, 720 } };
    static const struct { const char* aa; const char* sharp; } set[6] = { { "smaa", "0.3" }, { "smaa", "0" }, { "fxaa", "0.3" }, { "fxaa", "0" }, { "off", "1.0" }, { "smaa", "1.0" } };
    uint32_t pic = 0, serial = 0;
    int runs = 0;
    for (int s = 0; s < 3; s++) {
        const uint32_t w = size[s][0], h = size[s][1];
        begin(); for (int k = 0; k < 3; k++) make(&t_o[k], w, h); make(&t_lo, w, h); make(&t_di, w, h); finish();
        for (int c = 0; c < 6; c++) for (int line = 0; line < 2; line++) for (int way = 0; way < 3; way++) {
            vk_postfx_set("PS3RECOMP_AA", set[c].aa); vk_postfx_set("PS3RECOMP_SHARPEN", set[c].sharp);
            vk_postfx_set_compare(line ? 0.37f : 0.0f); vk_postfx_compare_frame(0, (int)w, (int)w);
            paint(w, h, pic);
            const pfx_image* const o = &t_o[pic++ % 3u];
            begin(); load(o); ways(0, 0, 0); passes(o, 0, 0); save(o->img, w, h, 0); finish();
            begin(); load(o); ways(1, way != 0, way == 2); passes(o, 1, 1u + (uint32_t)(o - t_o) + serial); save(o->img, w, h, 1); finish();
            const uint64_t d = differ(w, h);
            const int changed = memcmp(s_map, s_map + ROOM, (size_t)w * h * 4u) != 0;       /* (and the passes did something) */
            runs++;
            if (d || !changed || (way == 2) != (s_smaa_stencil > 0)) { t_bad++; printf("[FAIL] %ux%u %s sharpen %s line %d way %d: %llu pixels differ%s\n", w, h, set[c].aa, set[c].sharp, line, way, (unsigned long long)d, changed ? "" : ", nothing was done"); }
        }
        /* the present's scale: from the display image, and from the display buffers in turn */
        static const uint32_t win[2][2] = { { 1920, 1080 }, { 1152, 648 } };
        vk_postfx_hud_after(1);
        for (int k = 0; k < 6; k++) {
            const uint32_t ww = win[k & 1][0], wh = win[k & 1][1];
            uint32_t ow = 0, oh = 0; VkImage out = VK_NULL_HANDLE;
            paint(w, h, pic);
            const pfx_image* const o = &t_o[pic++ % 3u];
            begin(); load(o); copy(o->img, t_di.img, w, h);
            vk_postfx_src_serial(0);
            const int a = vk_postfx_apply(t_cb, t_di.img, t_di.view, w, h, ww, wh, &out, &ow, &oh); if (a) save(out, ww, wh, 0); finish();
            begin(); load(o); vk_postfx_src_serial(1u + (uint32_t)(o - t_o) + serial);
            const int b = vk_postfx_apply(t_cb, o->img, o->view, w, h, ww, wh, &out, &ow, &oh); if (b) save(out, ww, wh, 1); finish();
            runs++;
            const uint64_t d = a && b ? differ(ww, wh) : 0;
            if (a != b || d || (!a && w <= 1366)) { t_bad++; printf("[FAIL] %ux%u in %ux%u: %d %d, %llu pixels differ\n", w, h, ww, wh, a, b, (unsigned long long)d); }
        }
        vk_postfx_hud_after(0);
        if (s == 0 && argc > 1 && !strcmp(argv[1], "time")) {
            static const char* const nm[4] = { "as before", "no copy", "no copy, no clear", "no copy, stencil" };
            vk_postfx_set("PS3RECOMP_AA", "smaa"); vk_postfx_set("PS3RECOMP_SHARPEN", "0.3"); vk_postfx_set_compare(0.0f); vk_postfx_compare_frame(0, (int)w, (int)w);
            paint(w, h, 1);
            double ms[4] = { 0 };
            enum { ROUNDS = 40, EACH = 10 };
            for (int r = 0; r < ROUNDS; r++) for (int m = 0; m < 4; m++) {
                begin(); load(&t_o[0]);
                qvkCmdResetQueryPool(t_cb, t_qp, 0, 2);
                qvkCmdWriteTimestamp(t_cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, t_qp, 0);
                ways(m > 0, m == 2, m == 3);
                for (int k = 0; k < EACH; k++) passes(&t_o[0], m > 0, 1u + serial);
                qvkCmdWriteTimestamp(t_cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, t_qp, 1);
                finish();
                uint64_t ts[2] = { 0 };
                CK(qvkGetQueryPoolResults(P.dev, t_qp, 0, 2, sizeof ts, ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
                ms[m] += (double)(ts[1] - ts[0]) * P.ts_period * 1e-6 / (ROUNDS * EACH);
            }
            for (int m = 0; m < 4; m++) printf("  %-20s %.4f ms\n", nm[m], ms[m]);
        }
        qvkDeviceWaitIdle(P.dev);
        vk_postfx_views_gone(); serial += 3;
        for (int k = 0; k < 3; k++) pfx_image_destroy(&t_o[k]);
        pfx_image_destroy(&t_lo); pfx_image_destroy(&t_di);
    }
    vk_postfx_shutdown();
    printf(t_bad ? "%d failed\n" : "%d runs, 0 different\n", t_bad ? t_bad : runs);
    return t_bad != 0;
}

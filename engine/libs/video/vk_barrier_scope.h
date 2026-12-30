/* vk_barrier_scope.h -- what a barrier in front of a pass has to hold apart, from what was recorded since the last one
 * (rsx_vulkan_backend.c vk_barrier_draws; PS3_VK_NARROW).
 *
 * A barrier from ALL_COMMANDS to ALL_COMMANDS empties the card: not one vertex of the next pass is worked on before the last
 * pixel of the pass before is written. Between two passes that only draw this is more than the order needs. Which writes are
 * waited for by which reads, when nothing but drawing (and clears) came since the last full barrier B:
 *   written since B:  colour and depth targets, by the blending and the depth test, and by a pass's load, store and resolve
 *                     (COLOR_ATTACHMENT_OUTPUT, EARLY / LATE_FRAGMENT_TESTS); images, by clears (TRANSFER);
 *   read since B:     images, by pixel programs (FRAGMENT_SHADER): the next pass may draw into them;
 *   read behind it:   those images, by pixel programs and as input attachments (FRAGMENT_SHADER), and as targets (blending, depth
 *                     test, load: the stages above); by a clear, when one comes next (TRANSFER).
 * The vertex work behind it may overlap the pixel work before it: vertex programs read buffers and no image, and those buffers are
 * written by the processor, or by the card before B, or by compute work that has its own barrier to its readers.
 *
 * Whatever else came since B (compute, indirect work, commands the backend does not count) keeps the full barrier: its readers are
 * not known here. So do copies: with level 2 they are waited for too (they write images, which pixel programs read), to measure
 * what that would save.
 *
 * No calls to Vulkan here; the test is tests/test_vk_barrier_scope.c. */
#ifndef VK_BARRIER_SCOPE_H
#define VK_BARRIER_SCOPE_H

#include <stdint.h>
#include <vulkan/vulkan.h>

/* Running counts of recorded commands; only differences are used. all: every command that touches an image or a buffer on the card,
 * but the indexed draws of a pass; the rest: the kinds among them that are known (pass: passes begun and draws without indices). */
typedef struct vk_bs_seen { uint32_t all, pass, clear, copy; } vk_bs_seen;
typedef struct vk_bs_scope { VkPipelineStageFlags src, dst; VkAccessFlags made, needed; } vk_bs_scope;
enum { VK_BS_NARROW = 0, VK_BS_UNKNOWN, VK_BS_COPIES };

#define VK_BS_DRAW_STAGES (VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | \
                           VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT)

/* now / then: the counts here and at the last barrier; clear_next: a clear follows, not a pass. VK_BS_NARROW: *s is the barrier;
 * else the reason why the full one stays. */
static inline int vk_bs_pick(int level, const vk_bs_seen* now, const vk_bs_seen* then, int clear_next, vk_bs_scope* s)
{
    const uint32_t clears = now->clear - then->clear, copies = now->copy - then->copy;
    if (level < 1 || now->all - then->all != now->pass - then->pass + clears + copies) return VK_BS_UNKNOWN;
    if (copies && level < 2) return VK_BS_COPIES;
    s->src = s->dst = VK_BS_DRAW_STAGES;
    s->made = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    s->needed = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT |
                VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    if (clears || copies) { s->src |= VK_PIPELINE_STAGE_TRANSFER_BIT; s->made |= VK_ACCESS_TRANSFER_WRITE_BIT; }
    if (clear_next) { s->dst |= VK_PIPELINE_STAGE_TRANSFER_BIT; s->needed |= VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT; }
    return VK_BS_NARROW;
}

/* Several copies into one image in a row, each to a place behind the last one's, write nothing twice: they need no order among
 * themselves. 1 = (layer, mip, slice) b comes after a. */
static inline int vk_bs_later(uint32_t la, uint32_t ma, uint32_t za, uint32_t lb, uint32_t mb, uint32_t zb)
{
    return lb != la ? lb > la : mb != ma ? mb > ma : zb > za;
}

#endif

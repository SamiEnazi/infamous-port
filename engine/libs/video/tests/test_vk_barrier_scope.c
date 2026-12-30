/* The narrow barrier between two passes (vk_barrier_scope.h): is every write that a later read depends on waited for? No Vulkan, no GPU.
 * Random command streams are recorded twice, with the backend's rules for which barrier goes where, and checked by a model of the
 * card's order: a barrier orders the stages it names, chains of barriers add up, and every pair of accesses to one image that are
 * not both reads has to be ordered.
 * python -I one_file_win.py test_vk_barrier_scope.c -I <Vulkan-Headers>/include */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../vk_barrier_scope.h"

static int bad;
#define CK(c, ...) do { if (!(c) && bad++ < 20) { printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- the choice itself ---- */
static void choice(void)
{
    const vk_bs_seen z = { 0, 0, 0, 0 };
    vk_bs_scope s;
    CK(vk_bs_pick(0, &z, &z, 0, &s) == VK_BS_UNKNOWN, "level 0 is never narrow");
    CK(vk_bs_pick(1, &(vk_bs_seen){ 2, 2, 0, 0 }, &z, 0, &s) == VK_BS_NARROW, "passes only");
    CK(s.src == VK_BS_DRAW_STAGES && s.dst == VK_BS_DRAW_STAGES, "the drawing stages, %x %x", s.src, s.dst);
    CK(!(s.dst & (VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT)), "vertex work may start");
    CK(vk_bs_pick(1, &(vk_bs_seen){ 3, 2, 1, 0 }, &z, 0, &s) == VK_BS_NARROW && (s.src & VK_PIPELINE_STAGE_TRANSFER_BIT) &&
       (s.made & VK_ACCESS_TRANSFER_WRITE_BIT) && !(s.dst & VK_PIPELINE_STAGE_TRANSFER_BIT), "a clear is waited for");
    CK(vk_bs_pick(1, &(vk_bs_seen){ 2, 2, 0, 0 }, &z, 1, &s) == VK_BS_NARROW && (s.dst & VK_PIPELINE_STAGE_TRANSFER_BIT) &&
       (s.needed & VK_ACCESS_TRANSFER_WRITE_BIT), "a clear waits");
    CK(vk_bs_pick(1, &(vk_bs_seen){ 3, 2, 0, 1 }, &z, 0, &s) == VK_BS_COPIES, "behind a copy: full");
    CK(vk_bs_pick(2, &(vk_bs_seen){ 3, 2, 0, 1 }, &z, 0, &s) == VK_BS_NARROW && (s.src & VK_PIPELINE_STAGE_TRANSFER_BIT), "level 2: a copy is waited for");
    CK(vk_bs_pick(2, &(vk_bs_seen){ 4, 2, 0, 1 }, &z, 0, &s) == VK_BS_UNKNOWN, "one command of an unknown kind: full");
    /* the counts run over */
    CK(vk_bs_pick(1, &(vk_bs_seen){ 1, 0, 5, 7 }, &(vk_bs_seen){ 0xFFFFFFFFu, 0xFFFFFFFEu, 5, 7 }, 0, &s) == VK_BS_NARROW, "over 2^32");
    CK(vk_bs_pick(1, &(vk_bs_seen){ 2, 0, 5, 7 }, &(vk_bs_seen){ 0xFFFFFFFFu, 0xFFFFFFFEu, 5, 7 }, 0, &s) == VK_BS_UNKNOWN, "over 2^32, one unknown");
    CK(vk_bs_later(0, 0, 0, 0, 1, 0) && vk_bs_later(0, 5, 0, 1, 0, 0) && vk_bs_later(0, 0, 3, 0, 0, 4), "later places");
    CK(!vk_bs_later(0, 1, 0, 0, 1, 0) && !vk_bs_later(1, 0, 0, 0, 5, 0) && !vk_bs_later(0, 2, 1, 0, 1, 9), "the same place or one before");
}

/* ---- the model ---- */
enum { IMGS = 6, LEN = 60 };
enum { S_FRAG = 1, S_TEST = 2, S_COLOR = 4, S_XFER = 8, S_COMP = 16, S_VERT = 32, S_ALL = 63 };
typedef struct { unsigned stage; int img, write; } acc;
typedef struct { int bar; unsigned src, dst, made, needed; acc a[4]; int n; } ev;     /* bar: a barrier; else a command and what it touches */
static ev L[LEN * 3];
static int nl;

static unsigned stages(VkPipelineStageFlags f)
{
    unsigned r = 0;
    if (f & VK_PIPELINE_STAGE_ALL_COMMANDS_BIT) return S_ALL;
    if (f & VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT) r |= S_FRAG;
    if ((f & VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT) && (f & VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT)) r |= S_TEST;
    if (f & VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT) r |= S_COLOR;
    if (f & VK_PIPELINE_STAGE_TRANSFER_BIT) r |= S_XFER;
    return r;
}
/* the stages whose writes are made available / whose reads (and writes) see them, by the access bits */
static unsigned made(VkAccessFlags a)
{
    if (a & VK_ACCESS_MEMORY_WRITE_BIT) return S_ALL;
    return (a & VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT ? S_COLOR : 0u) | (a & VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT ? S_TEST : 0u) |
           (a & VK_ACCESS_TRANSFER_WRITE_BIT ? S_XFER : 0u) | (a & VK_ACCESS_SHADER_WRITE_BIT ? S_COMP : 0u);
}
static unsigned needed(VkAccessFlags a)
{
    const VkAccessFlags c = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                        z = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        t = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                        f = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
    if ((a & VK_ACCESS_MEMORY_READ_BIT) && (a & VK_ACCESS_MEMORY_WRITE_BIT)) return S_ALL;
    return ((a & c) == c ? S_COLOR : 0u) | ((a & z) == z ? S_TEST : 0u) | ((a & t) == t ? S_XFER : 0u) | ((a & f) == f ? S_FRAG : 0u);
}

/* the backend's side: which barrier goes where (vk_barrier_draws_at, vk_barrier_all_at, the chain of clears and copies) */
static int level;
static unsigned blind;                                  /* a fault put in on purpose: these stages are left out of what is waited for */
static vk_bs_seen now, then;
static int full_seen, seq, bb_seq, bb_ncmd, bb_nimg, bb_img[LEN * 2], n_narrow, n_full, n_none;
static int ws[IMGS], rs[IMGS], ep;                      /* the surface marks: drawn into / sampled since the last barrier (s_hz_*) */
static uint32_t other_ref;
static void ev_bar(unsigned src, unsigned dst, unsigned m, unsigned n)
{
    L[nl++] = (ev){ .bar = 1, .src = src, .dst = dst, .made = m, .needed = n };
    seq++; then = now;
    ep++; other_ref = now.all;
}
/* (hz_stamp_after) a clear or copy behind its own barrier: its surfaces are marked instead */
static void stamp(int chained, int wrote, int read)
{
    if (chained || other_ref + 1u != now.all) return;
    ws[wrote] = ep; if (read >= 0) rs[read] = ep;
    other_ref = now.all;
}
static void full(void)
{
    if (full_seen && seq == bb_seq) return;             /* (clean) */
    ev_bar(S_ALL, S_ALL, S_ALL, S_ALL);
    full_seen = 1; bb_seq = seq; bb_ncmd = bb_nimg = 0; n_full++;
}
static void draws(int clear_next)
{
    vk_bs_scope s;
    if (!full_seen || seq == bb_seq || vk_bs_pick(level, &now, &then, clear_next, &s) != VK_BS_NARROW) { full(); return; }
    ev_bar(stages(s.src) & ~blind, stages(s.dst), made(s.made), needed(s.needed));
    if (clear_next) { bb_seq = seq; bb_ncmd = bb_nimg = 0; }
    n_narrow++;
}
static int chain_ok(int a, int b)
{
    if (!full_seen || seq != bb_seq + bb_ncmd) return 0;
    for (int i = 0; i < bb_nimg; i++) if (bb_img[i] == a || bb_img[i] == b) return 0;
    return 1;
}
static void chain_add(int a, int b)
{
    if (seq != bb_seq + bb_ncmd + 1) { bb_ncmd = -100000; return; }
    bb_img[bb_nimg++] = a; if (b >= 0) bb_img[bb_nimg++] = b;
    bb_ncmd++;
}
static ev* cmd(void) { ev* e = &L[nl++]; memset(e, 0, sizeof *e); seq++; return e; }
static void touch(ev* e, unsigned stage, int img, int write) { e->a[e->n++] = (acc){ stage, img, write }; }

static void record(unsigned* rnd)
{
    nl = seq = full_seen = bb_seq = bb_ncmd = bb_nimg = 0;
    memset(&now, 0, sizeof now); then = now;
    memset(ws, 0, sizeof ws); memset(rs, 0, sizeof rs); ep = 1; other_ref = 0;
#define R(n) ((*rnd = *rnd * 1103515245u + 12345u) >> 16) % (n)
    for (int i = 0; i < LEN; i++) {
        const unsigned what = R(16);
        const int a = (int)(R(IMGS)), b = (a + 1 + (int)(R(IMGS - 1))) % IMGS, c = (int)(R(IMGS));
        if (what < 9) {                                 /* a pass: samples a (and c), draws into b as colour or depth */
            const int own = what == 8;                  /* one of the backend's own: always a barrier, a draw without indices, no marks */
            const int indep = !own && full_seen && other_ref == now.all && ws[a] != ep && (c == b || ws[c] != ep) && ws[b] != ep && rs[b] != ep;
            if (!indep) draws(0); else n_none++;
            if (!own) ws[b] = ep;
            ev* e = cmd();
            touch(e, S_FRAG, a, 0);
            if (c != b) touch(e, S_FRAG, c, 0);
            touch(e, what & 1 ? S_COLOR : S_TEST, b, 1);
            now.all += 1u + (uint32_t)own; now.pass += 1u + (uint32_t)own;
            if (!own) {
                if (indep || other_ref + 1u == now.all) other_ref = now.all;
                rs[a] = ep; if (c != b) rs[c] = ep;
            }
        } else if (what < 12) {                         /* a clear */
            const int ch = chain_ok(a, -1);
            if (!ch) draws(1);
            touch(cmd(), S_XFER, a, 1); now.all++; now.clear++;
            stamp(ch, a, -1);
            chain_add(a, -1);
        } else if (what < 14) {                         /* a colour snapshot: a into b */
            const int ch = chain_ok(a, b);
            if (!ch) full();
            ev* e = cmd(); touch(e, S_XFER, a, 0); touch(e, S_XFER, b, 1); now.all++; now.copy++;
            stamp(ch, b, a);
            chain_add(a, b);
        } else if (what == 14) {                        /* compute work: reads a, writes b; noted by hand */
            full();
            ev* e = cmd(); touch(e, S_COMP, a, 0); touch(e, S_COMP, b, 1); now.all++;
        } else if (full_seen && R(4) == 0) full_seen = 0;   /* another command buffer, or commands the counters did not see */
    }
#undef R
}
/* the access x of command i before the access y of command j: ordered (and, after a write, seen)? The barriers between them, in
 * their order: which stages wait for x so far, and whether its write has been made available */
static int ordered(int i, const acc* x, int j, const acc* y)
{
    unsigned wait = x->stage; int avail = !x->write;
    for (int k = i + 1; k < j; k++) {
        const ev* e = &L[k];
        if (!e->bar || !(e->src & wait)) continue;
        if (!avail && (e->src & x->stage) && (e->made & x->stage)) avail = 1;
        wait |= e->dst;
        if (avail && (e->dst & y->stage) && (e->needed & y->stage)) return 1;
        if (!x->write && (e->dst & y->stage)) return 1; /* (a write behind a read: the order is enough) */
    }
    return 0;
}
static int faults(void)
{
    int n = 0;
    for (int j = 0; j < nl; j++) for (int y = 0; !L[j].bar && y < L[j].n; y++)
        for (int i = 0; i < j; i++) for (int x = 0; !L[i].bar && x < L[i].n; x++)
            if (L[i].a[x].img == L[j].a[y].img && (L[i].a[x].write || L[j].a[y].write) && !ordered(i, &L[i].a[x], j, &L[j].a[y])) n++;
    return n;
}

int main(void)
{
    choice();
    for (level = 0; level <= 2; level++) {
        unsigned rnd = 1; int n = 0;
        n_narrow = n_full = n_none = 0;
        for (int k = 0; k < 20000; k++) { record(&rnd); const int f = faults(); if (f) { n += f; CK(0, "level %d, stream %d: %d pairs without an order", level, k, f); } }
        printf("level %d: %d narrow barriers, %d full ones, %d passes without one, %d pairs without an order\n", level, n_narrow, n_full, n_none, n);
        CK(!!n_narrow == !!level, "level %d: narrow barriers %d", level, n_narrow);
    }
    /* the check itself: a barrier that forgets a stage is found */
    level = 1;
    for (unsigned s = 1; s <= S_XFER; s <<= 1) {
        unsigned rnd = 1; int n = 0;
        blind = s;
        for (int k = 0; k < 2000; k++) { record(&rnd); n += faults(); }
        CK(n > 0, "stage %u left out and nothing found", s);
    }
    printf(bad ? "%d checks FAILED\n" : "all checks passed\n", bad);
    return bad != 0;
}

/* A thing he drains is taken away while its current still flows: why that ended the game, and what is done about it, is in drained_things.h.
 * PS3_DRAINED_THINGS=0: as the game has it. */
#include "ppu_recomp.h"                     /* before the system's headers, as in main.cpp */

#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "ps3emu/ps3_edition.h"
#include "ps3emu/ppu_hooks.h"
#include "drained_things.h"
#include "streets.h"

extern "C" void ps3_indirect_call_to(ppu_context* ctx, uint32_t target);

namespace {

const uint32_t kLeaves = EA(0x000D4A88), kEnds = EA(0x000D2510), kSetState = EA(0x000D4520), kShow = EA(0x0020E7A8), kLetGo = EA(0x000D1DC0), kManager = EA(0x007D19A0);

/* (the game's main thread, and nobody else, steps and ends these) */
struct Game {
    ppu_context* c;
    uint32_t load(uint32_t a) { return vm_read32(a); }
    void store(uint32_t a, uint32_t v) { vm_write32(a, v); }
    void call(uint32_t function, uint32_t a, uint32_t b) { c->gpr[3] = a; c->gpr[4] = b; ps3_indirect_call_to(c, function); }
    void stop(uint32_t node)
    {
        const ppu_context keep = *c;
        call(kSetState, node, 0); call(kShow, node, 0); call(kLetGo, node, 0);
        *c = keep;
    }
};

void said(const char* what)
{
    static int s_times;
    if (++s_times <= 20 || !(s_times % 100)) fprintf(stderr, "[port] a thing that gives power was taken away while it was in use: %s (%d so far)\n", what, s_times);
}
void leaves(ppu_context* c, ppu_hook_body body)
{
    Game g{ c };
    if (drained::leaves(g, (uint32_t)c->gpr[3], (uint32_t)c->gpr[4])) said("stopped first");
    ppu_hook_call(c, body);
}
void ends(ppu_context* c, ppu_hook_body body)
{
    static bool s_seen;
    if (!s_seen) { s_seen = true; fprintf(stderr, "[port] things that give power: watched\n"); }        /* (a report shows by it that the game comes by here) */
    Game g{ c };
    if (drained::ends(g, kManager, (uint32_t)c->gpr[3])) said("out of the list before its memory is given back");
    ppu_hook_call(c, body);
}

}   /* namespace */

void drained_things_init(void)
{
    if (const char* e = getenv("PS3_DRAINED_THINGS"); e && *e == '0') return;
    const bool a = ppu_hook_set(kLeaves, leaves), b = ppu_hook_set(kEnds, ends);
    if (!a || !b) fprintf(stderr, "[port] no hook slot at %08X: this game module was built from an older hooks.txt\n", a ? kEnds : kLeaves);
}

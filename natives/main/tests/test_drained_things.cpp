/* A thing that is drained is taken away (port/drained_things.h), with the game's own functions: switched off, started again, out of the world, its
 * memory given back, and then the next frame's step. Without the port's part that step goes to the memory that was given back: the game's own
 * mistake, and it has to show here, or the test proves nothing. With it nobody is stepped who is gone, the others go on, and a thing that goes in the
 * usual way is treated exactly as by the game alone. */
// pc:
// translated: 000D4A88 000D4B88 000D4F28 000D4520 000D1018 000D1F58 000D1DC0 000D4D90 000D2510 00487FF0 000D33B0 000DAE80
#include "translated_harness.h"
#include "../../../port/drained_things.h"

using namespace harness;
void func_000D4A88(ppu_context*); void func_000D4B88(ppu_context*); void func_000D4F28(ppu_context*); void func_000D4520(ppu_context*); void func_000D1DC0(ppu_context*);
void func_000D4D90(ppu_context*); void func_000D2510(ppu_context*); void func_000DAE80(ppu_context*);

enum : uint32_t { kManager = 0x007D19A0, kStep = 0x000DA868, kFree = 0x003621E0, kTocOfFile = 0x0076AF28, NODE = drained::NODE_SIZE };
static Addr s_stepped[16], s_freed[16];
static int s_steps, s_frees;
static uint64_t answer(ppu_context* c, uint32_t address, int)
{
    if (address == kStep && s_steps < 16) s_stepped[s_steps++] = (uint32_t)c->gpr[3];
    if (address == kFree && s_frees < 16) s_freed[s_frees++] = (uint32_t)c->gpr[3];
    return 0;
}
static ppu_context s_regs;
static void run(void (*f)(ppu_context*), uint32_t a = 0, uint32_t b = 0)
{
    ppu_context c;
    cleanContext(&c);
    c.gpr[3] = a; c.gpr[4] = b;
    harness_running = &c;
    f(&c);
    harness_running = 0;
}
struct Game {
    uint32_t load(uint32_t a) { return r32(a); }
    void store(uint32_t a, uint32_t v) { w32(a, v); }
    void stop(uint32_t node) { run(func_000D4520, node, 0); run(harness_show, node, 0); run(func_000D1DC0, node); }
    static void harness_show(ppu_context* c) { harness_stub(c, 0x0020E7A8); }
};

/* a thing with two nodes, in the manager's chain */
static Addr makeThing()
{
    const Addr thing = room(0x80), nodes = room(2 * NODE), owner = room(0x400), form = room(0x80);
    w32(thing, owner); w32(thing + 4, form); w32(thing + 8, 0xFFFFFFFF); w32(thing + 0xC, nodes); w32(thing + 0x10, 2); w32(thing + 0x20, 1);
    wf(form + 0x38, 100.0f); wf(form + 0x3C, 2.0f);
    for (uint32_t i = 0; i < 2; i++) {
        const Addr n = nodes + i * NODE, last = r32(kManager + 0x30);
        w32(n, r32(kTocOfFile - 32688)); w32(n + 8, form); w32(n + 0xC, thing); w32(n + 0x24, 0xFFFFFFFF); wf(n + 0x78, 50.0f);
        w32(n + 0x2C, last);
        if (last) w32(last + 0x28, n); else w32(kManager + 0x2C, n);
        w32(kManager + 0x30, n);
    }
    return thing;
}
static Addr node(Addr thing, uint32_t i) { return r32(thing + 0xC) + i * NODE; }
static bool within(Addr a, Addr thing) { return a >= node(thing, 0) && a < node(thing, 2); }

enum Way { USUAL, OFF_THEN_STARTED, STARTED_AFTER, WAYS };
static const char* const kWays[] = { "it goes while it is in use", "it was switched off and started again", "it is started after it has left the world" };
/* -> how often the next frame steps a node that is gone. others: whether the thing beside it is still stepped */
static int play(Way way, bool port, bool* others, int* did, uint8_t* memory)
{
    clearArena();
    memset(vm_base + kManager, 0, 0x60);
    w32(kManager + 0x38, room(64)); w32(kManager + 0x1C, room(64));
    s_steps = s_frees = 0; *did = 0;
    const Addr goes = makeThing(), stays = makeThing();
    Game g;
    run(func_000D4F28, node(stays, 0)); run(func_000D4F28, node(goes, 1));
    if (way != USUAL) run(func_000D4B88, goes);
    if (way == OFF_THEN_STARTED) run(func_000D4F28, node(goes, 0));
    if (port) for (uint32_t i = 0; i < 2; i++) *did += drained::leaves(g, kManager, node(goes, i));
    run(func_000D4D90, goes);
    if (way == STARTED_AFTER) run(func_000D4F28, node(goes, 0));
    if (port) *did += drained::ends(g, kManager, goes);
    run(func_000D2510, goes);
    if (!(s_frees && s_freed[0] == node(goes, 0))) { s_failed++; fprintf(stderr, "the nodes' memory is not given back\n"); }
    if (memory) memcpy(memory, vm_base + kArena, kArenaBytes);
    run(func_000DAE80, kManager);
    int gone = 0;
    *others = false;
    for (int i = 0; i < s_steps; i++) { gone += within(s_stepped[i], goes); *others |= s_stepped[i] == node(stays, 0); }
    return gone;
}

int main(int argc, char** argv)
{
    start(argc > 1 ? argv[1] : "");
    s_answer = answer;
    if (r32(kTocOfFile - 32704) != kManager) { fprintf(stderr, "the manager is somewhere else\n"); return 1; }
    static uint8_t a[kArenaBytes], b[kArenaBytes];
    for (int w = 0; w < WAYS; w++) {
        bool others, othersToo; int did, none;
        const int before = play((Way)w, false, &others, &none, a), after = play((Way)w, true, &othersToo, &did, b);
        const bool mistake = w != USUAL, same = mistake || !memcmp(a, b, sizeof a);
        const bool good = (before > 0) == mistake && after == 0 && others && othersToo && (did > 0) == mistake && same;
        s_run++; s_failed += !good;
        printf("%s %-46s the game alone steps %d that are gone, with the port %d (%d taken out); the other thing goes on%s\n", good ? "ok  " : "BAD ", kWays[w], before, after, did, same ? "" : "; memory differs");
    }
    return finish("drained things");
}

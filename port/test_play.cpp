/*
 * Orders to a running game, and a line now and then about how it goes. FOR TESTS ONLY, never for play: tools/endings.ps1 and
 * tools/long_play.ps1 need the game to save and to load at a moment they choose, with nobody at the controller.
 *
 * PS3_TEST_ORDERS=<file>   The file holds one order, "<number> <word>"; a new number is a new order (one that is there at the start is an
 *                          old one). It is looked at four times a second.
 *                            save    the game's own autosave (0x050078)
 *                            load    the newest save, as Continue does it, without a question (0x0500B0); then the world begins again, as
 *                                    after a load from the pause menu: the save manager's byte +0x8AB1 says so
 *                            begin   the world begins again at its last start point, as after a death (0x055B70)
 *                            new     a new game (0x04FF98). In play the game first asks whether to save, the cursor on No, and plays on until
 *                                    somebody answers: No and Yes go on (the world begins again, called at 0x10DEE0), Circle drops it
 *                            hurt <kind>,<amount>,<1 = it kills>     what a script's "damage" does to the hero (0x280D08): how he is thrown
 *                                    over, falls and dies, without a fight for it
 *                            throw <x>,<y>,<z>   what a script's "knock him over" does to the hero (0x26F3B0)
 *                            fly <x>,<y>,<z>[,<s>]   with his next jump he gets this speed (cm a second) and keeps x and y of it for s seconds (3),
 *                                    unless the game holds him: across the city faster than it can be loaded. A line in the log four times a second
 *                            go <x>,<y>,<z>   with his next jump he flies there and comes down. Unlike a warp it leaves the running mission alone
 *                            juice <points>,<times>,<every ms>[,<within cm>[,1]]   what a script's "add juice" (0x0D5D50) does to every battery near the
 *                                    hero (3000): it is charged bit by bit, as by his lightning. 1: emptied first (0x0D4FA8). A line in the log for each
 *                          These are carried out at the save manager's step (0x10DBE8, once a frame on the main thread, in the pause menu too)
 *                          when a game is loaded and the manager is free. The log says when it was given and when the manager was free again.
 *                            quit    what the F2 menu's Quit does, at once, whatever the game is doing
 *                            restart what the F2 menu's Restart does, the same way
 *                            mission <mission>[:<checkpoint>], warp <x>,<y>,<z>[,<degrees>]     test_story.cpp
 * PS3_TEST_WATCH=<file>    Every PS3_TEST_WATCH_S seconds (60) a line, tabs between: seconds since the start, frames, the middle, the
 *                          99 % and the longest frame of the main thread in ms, the longest one that was not within 5 s of a world that
 *                          began again, how often the world began again, saves and loads carried out since the start.
 *
 * With either of them, every call of 0x2C5078 (the world begins again: a death, a load, a mission that is started once more) is in the log.
 */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "ps3emu/ps3_edition.h"
#include "ppu_recomp.h"
#include "ps3emu/ppu_hooks.h"
#include "player_options.h"
#include "streets.h"

extern "C" void ps3_indirect_call_to(ppu_context* ctx, uint32_t target);
extern "C" void ps3_host_quit(const char* why);
extern "C" void ps3_host_restart(const char* why);

namespace {

const uint32_t kSaves = EA(0x007D5F80), kBusy = kSaves + 0x8AB0, kBeginsAgain = kSaves + 0x8AB1, kPlayTimes = kSaves + 0xFC;
const uint32_t kScenario = EA(0x00915DB0);
const uint32_t kNoBlows = EA(0x008E4900), kHero = EA(0x00909600) + 0xA06C + 8 * 10;                                /* the first of his kind in the world's lists */
const uint32_t kStep = EA(0x0010DBE8), kWorldBegins = EA(0x002C5078), kSpeedOf = EA(0x00355280);                    /* r3 somebody -> vector 2: his speed */
struct Order { const char* word; uint32_t function; bool busy, world; };                /* busy: the save manager is, from the call on */
const Order kOrder[] = { { "save", EA(0x00050078), true, false }, { "load", EA(0x000500B0), true, true }, { "begin", EA(0x00055B70), false, false }, { "new", EA(0x0004FF98), true, false },
                         { "hurt", EA(0x00280D08), false, false }, { "throw", EA(0x0026F3B0), false, false } };
enum { ORDERS = sizeof kOrder / sizeof *kOrder, SAVE = 0, LOAD = 1, HURT = 4, THROW = 5 };
enum { BUCKETS = 2000 };                                        /* a tenth of a millisecond each; the last one: longer */

std::atomic<int> s_order{ -1 };                                 /* the next one, until the game's thread takes it */
std::atomic<int> s_number;
float s_throw[4];
int s_hurt[3];                                                  /* written before the order is given */
std::atomic<uint32_t> s_begun, s_done[ORDERS];
std::atomic<uint32_t> s_bucket[BUCKETS], s_longest, s_longestInPlay;     /* the latter two in us */
ppu_hook_fn s_stepBefore, s_worldBefore;

uint64_t now()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void go(ppu_context* c, ppu_hook_body body, ppu_hook_fn before) { if (before) before(c, body); else ppu_hook_call(c, body); }
void atLeast(std::atomic<uint32_t>& a, uint32_t v) { if (v > a.load(std::memory_order_relaxed)) a.store(v, std::memory_order_relaxed); }

bool loaded()
{
    if (!vm_read32(kScenario)) return false;
    for (uint32_t i = 0; i < 3; i++) { const uint32_t t = vm_read32(kPlayTimes + 4 * i); if (t && t < 0x7F800000u) return true; }
    return false;
}

float s_fly[4];                                                 /* the speed, and for how long; written before the flag below */
std::atomic<int> s_flies;

void fly(ppu_context* c, uint64_t t)
{
    static uint64_t s_until, s_said, s_waits;
    const uint32_t him = vm_read32(kHero);
    if (him < 0x10000u) { s_until = 0; return; }
    const auto number = [](uint32_t at) { const uint32_t w = vm_read32(at); float f; memcpy(&f, &w, 4); return f; };
    if (s_flies.exchange(0, std::memory_order_acquire)) s_waits = t + 4000000;
    bool begins = false;
    if (t < s_waits) {                                          /* on the ground the game gives him his speed itself: it begins with his next jump */
        const ppu_context keep = *c;
        c->gpr[2] = GAME_TOC;
        c->gpr[3] = him;
        ps3_indirect_call_to(c, kSpeedOf);
        uint32_t w = __builtin_bswap32(c->vr[2].w[2]);
        float up;
        memcpy(&up, &w, 4);
        *c = keep;
        begins = up > 200.0f;
        if (begins) { s_waits = 0; s_until = t + (uint64_t)(s_fly[3] * 1e6f) + 4000000; }      /* four seconds more for the lines */
    }
    if (t >= s_until) return;
    const bool pushed = t + 4000000 < s_until, held = vm_read8(him + 0x34D) != 0;
    if (pushed && !held) {
        const ppu_context keep = *c;
        c->gpr[2] = GAME_TOC;
        c->gpr[3] = him;
        ps3_indirect_call_to(c, kSpeedOf);
        for (int i = 0; i < (begins ? 3 : 2); i++) { uint32_t w; memcpy(&w, &s_fly[i], 4); c->vr[2].w[i] = __builtin_bswap32(w); }
        c->gpr[3] = him;
        const uint32_t set = vm_read32(vm_read32(him) + 0x54);
        if (set >= 0x10000u) ps3_indirect_call_to(c, vm_read32(set));
        *c = keep;
    }
    if (!begins && t - s_said < 250000) return;
    s_said = t;
    fprintf(stderr, "[test] he flies: at %.0f %.0f %.0f%s%s\n", (double)number(him + 0xE0), (double)number(him + 0xE4), (double)number(him + 0xE8), pushed ? ", pushed" : "", held ? ", HELD by the game" : "");
}

float s_place[3];                                               /* written before the flag below */
std::atomic<int> s_places;

/* On the ground the game gives him his speed itself, so it begins with his next jump, as "fly" does: up to 40 m over the higher of the two
 * places, across, straight down. His speed is set anew in each frame, so nothing is off at the end */
void go(ppu_context* c, uint64_t t)
{
    enum { REST, WAITS, UP, ACROSS, DOWN };
    static int s_now = REST;
    static uint64_t s_since, s_said;
    static float s_top, s_low;
    const uint32_t him = vm_read32(kHero);
    if (him < 0x10000u || !loaded()) return;
    if (s_places.exchange(0, std::memory_order_acquire)) { s_now = WAITS; s_since = t; }
    if (s_now == REST) return;
    const auto number = [](uint32_t at) { const uint32_t w = vm_read32(at); float f; memcpy(&f, &w, 4); return f; };
    const float at[3] = { number(him + 0xE0), number(him + 0xE4), number(him + 0xE8) }, dx = s_place[0] - at[0], dy = s_place[1] - at[1], far = sqrtf(dx * dx + dy * dy);
    const ppu_context keep = *c;
    c->gpr[2] = GAME_TOC;
    c->gpr[3] = him;
    ps3_indirect_call_to(c, kSpeedOf);
    float speed[3];
    for (int i = 0; i < 3; i++) { const uint32_t w = __builtin_bswap32(c->vr[2].w[i]); memcpy(&speed[i], &w, 4); }
    const int before = s_now;
    if (s_now == WAITS && speed[2] > 200.0f) { s_now = UP; s_top = std::max(at[2], s_place[2]) + 4000.0f; }
    if (s_now == UP && at[2] >= s_top) s_now = ACROSS;
    if (s_now == ACROSS && far < 5.0f) { s_now = DOWN; s_low = at[2]; s_since = t; }
    if (s_now == DOWN) { if (at[2] < s_low - 1.0f) { s_low = at[2]; s_since = t; } else if (t - s_since > 200000) s_now = REST; }
    if (s_now >= UP) {
        const float fast = std::min(6000.0f, far * 10.0f);                     /* the last ten metres slower and slower */
        speed[0] = s_now == UP || far < 1.0f ? 0.0f : dx / far * fast;
        speed[1] = s_now == UP || far < 1.0f ? 0.0f : dy / far * fast;
        speed[2] = s_now == UP ? 2500.0f : s_now == ACROSS ? s_top - at[2] : at[2] - s_place[2] > 1500.0f ? -2000.0f : -600.0f;
        for (int i = 0; i < 3; i++) { uint32_t w; memcpy(&w, &speed[i], 4); c->vr[2].w[i] = __builtin_bswap32(w); }
        c->gpr[3] = him;
        const uint32_t set = vm_read32(vm_read32(him) + 0x54);
        if (set >= 0x10000u) ps3_indirect_call_to(c, vm_read32(set));
    }
    *c = keep;
    if (s_now == before && t - s_said < 500 * 1000) return;
    static const char* const what[5] = { "is there", "waits for a jump", "goes up", "goes across", "goes down" };
    s_said = t;
    fprintf(stderr, "[test] he %s: at %.0f %.0f %.0f, %.0f cm from there\n", what[s_now], (double)at[0], (double)at[1], (double)at[2], (double)far);
}

float s_juice[5];                                               /* as the order has them; written before the flag below */
std::atomic<int> s_juices;

void juice(ppu_context* c, uint64_t t)
{
    static uint64_t s_next;
    static int s_left;
    static bool s_empty;
    if (s_juices.exchange(0, std::memory_order_acquire)) { s_left = (int)s_juice[1]; s_next = t; s_empty = s_juice[4] != 0.0f; }
    if (s_left <= 0 || t < s_next) return;
    const bool empty = s_empty;
    s_empty = false;
    s_next = t + (uint64_t)(s_juice[2] * 1000.0f);
    s_left--;
    const auto number = [](uint32_t at) { const uint32_t w = vm_read32(at); float f; memcpy(&f, &w, 4); return f; };
    const auto there = [](uint32_t a) { return a >= 0x10000u && a < 0xC0000000u; };
    const uint32_t him = vm_read32(kHero);
    if (!there(him)) return;
    for (uint32_t kind = 5; kind <= 68; kind++) {               /* the classes that can have a battery: a thing's +0x17C -> +0xC its points, +0x10 how many */
        uint32_t next = 0;
        for (uint32_t it = vm_read32(kHero - 8 * 10 + 8 * kind), n = 0; there(it) && n < 20000; it = next, n++) {
            next = vm_read32(it + 0x38);
            const uint32_t power = vm_read32(it + 0x17C);
            if (!there(power)) continue;
            float far2 = 0;
            for (uint32_t k = 0; k < 3; k++) { const float d = number(it + 0xE0 + 4 * k) - number(him + 0xE0 + 4 * k); far2 += d * d; }
            const uint32_t points = vm_read32(power + 0x10), first = vm_read32(power + 0xC);
            if (!(far2 < s_juice[3] * s_juice[3]) || points > 64 || !there(first)) continue;
            for (uint32_t k = 0; k < points; k++) {
                const uint32_t one = first + 128 * k, made = vm_read32(one + 8);
                const float before = number(one + 0x78), most = there(made) ? number(made + 0x38) : 0;
                if (!(most > 0) && empty) continue;        /* (a mission's own feeder box: full when the script says so) */
                const ppu_context keep = *c;
                c->gpr[2] = GAME_TOC;
                c->gpr[3] = it; c->gpr[4] = k; c->gpr[6] = 1; c->gpr[7] = 0;
                c->fpr[1] = s_juice[0];
                ps3_indirect_call_to(c, empty ? EA(0x000D4FA8) : EA(0x000D5D50));
                *c = keep;
                fprintf(stderr, "[test] juice: name %u, class %u, at %.0f %.0f %.0f, battery %u: %.1f, now %.1f of %.1f\n", vm_read32(vm_read32(it + 0x14) + 0xC), kind,
                        (double)number(it + 0xE0), (double)number(it + 0xE4), (double)number(it + 0xE8), k, (double)before, (double)number(one + 0x78), (double)most);
            }
        }
    }
}

/* what became of a blow, two seconds later. Nobody can hurt him while one of the two flags is set (0x124350) */
void afterBlow(uint64_t t, bool given)
{
    static uint64_t s_until;
    static float s_before, s_least;
    const uint32_t him = vm_read32(kHero);
    if (!him || (him & 3)) return;
    const uint32_t bits = vm_read32(him + 0x754);
    float health;
    memcpy(&health, &bits, 4);
    if (given) {
        s_until = t + 2000000; s_before = s_least = health;
        fprintf(stderr, "[test] the hero before the blow: health %.0f, state %d, cannot be hurt: %u %u\n", (double)health, (int)vm_read32(him + 0xE8C), vm_read32(kNoBlows), vm_read8(kScenario + 0x6C));
    }
    if (!s_until) return;
    if (health < s_least) s_least = health;
    if (t < s_until) return;
    s_until = 0;
    fprintf(stderr, "[test] the hero after it: health %.0f, went down to %.0f, state %d\n", (double)health, (double)s_least, (int)vm_read32(him + 0xE8C));
}

uint64_t s_worldAt;                                             /* this and the next are the main thread's */

void step(ppu_context* c, ppu_hook_body body)
{
    static uint64_t s_last, s_given;
    static int s_running = -1;
    const uint64_t t = now();
    if (s_last) {
        const uint32_t us = (uint32_t)(t - s_last > 0xFFFFFFFFu ? 0xFFFFFFFFu : t - s_last);
        s_bucket[us / 100 < BUCKETS ? us / 100 : BUCKETS - 1].fetch_add(1, std::memory_order_relaxed);
        atLeast(s_longest, us);
        if (t - s_worldAt > 5000000) atLeast(s_longestInPlay, us);
    }
    s_last = t;
    if (s_running >= 0 && !vm_read8(kBusy)) {
        fprintf(stderr, "[test] order %d (%s) carried out after %.2f s\n", s_number.load(), kOrder[s_running].word, (double)(t - s_given) / 1e6);
        s_done[s_running].fetch_add(1, std::memory_order_relaxed);
        s_worldAt = t;
        s_running = -1;
    }
    go(c, body, s_stepBefore);
    afterBlow(t, false);
    go(c, t);
    fly(c, t);
    juice(c, t);
    const int order = s_order.load(std::memory_order_acquire);
    if (order < 0 || s_running >= 0 || vm_read8(kBusy) || !loaded()) return;
    s_order.store(-1, std::memory_order_relaxed);
    fprintf(stderr, "[test] order %d: %s\n", s_number.load(), kOrder[order].word);
    if (order == HURT) afterBlow(t, true);
    const ppu_context keep = *c;
    c->gpr[2] = GAME_TOC;
    if (order == HURT) {                                        /* (who, the kind, how much, does it kill, by whom; vector 2: from where) */
        c->gpr[3] = vm_read32(kHero); c->gpr[4] = (uint32_t)s_hurt[0]; c->gpr[5] = (uint32_t)s_hurt[1]; c->gpr[6] = (uint32_t)s_hurt[2];
        c->gpr[7] = c->gpr[3];                                  /* a blow by nobody is dropped (0xB2F88) */
        memset(&c->vr[2], 0, sizeof c->vr[2]);
    }
    if (order == THROW) {                                       /* (who, 0, -, -, 13, 0; vector 2: how fast): as 0x39F300 fills in what a script leaves out */
        c->gpr[3] = vm_read32(kHero); c->gpr[4] = 0; c->gpr[7] = 13; c->gpr[8] = 0;
        for (int i = 0; i < 4; i++) { uint32_t w; memcpy(&w, &s_throw[i], 4); c->vr[2].w[i] = __builtin_bswap32(w); }
    }
    ps3_indirect_call_to(c, kOrder[order].function);
    *c = keep;
    if (kOrder[order].busy && !vm_read8(kBusy)) { fprintf(stderr, "[test] order %d (%s) was not taken by the game\n", s_number.load(), kOrder[order].word); return; }
    if (kOrder[order].world) vm_write8(kBeginsAgain, 1);
    s_running = order;
    s_given = s_worldAt = t;
}

void worldBegins(ppu_context* c, ppu_hook_body body)
{
    s_worldAt = now();
    fprintf(stderr, "[test] the world begins again (%u), asked for at %08X\n", s_begun.fetch_add(1) + 1, (uint32_t)c->lr);
    go(c, body, s_worldBefore);
}

void readOrders(const char* path, bool first)
{
    static int s_last;
    FILE* f = fopen(path, "r");
    if (!f) return;
    int number = 0;
    char word[16] = "", what[128] = "";
    const int n = fscanf(f, "%d %15s %127s", &number, word, what);
    fclose(f);
    if (n < 2 || number == s_last) return;
    s_last = number;
    if (first) return;                      /* it was for the game before this one: "restart" would never end */
    if (!strcmp(word, "quit") || !strcmp(word, "restart")) {
        fprintf(stderr, "[test] order %d: %s\n", number, word);
        if (*word == 'q') ps3_host_quit("a test's order"); else ps3_host_restart("a test's order");
        return;
    }
    if (!strcmp(word, "mission") || !strcmp(word, "warp")) {
        fprintf(stderr, "[test] order %d: %s %s\n", number, word, what);
        test_story_ask(*word == 'm' ? what : "", *word == 'm' ? "" : what);
        return;
    }
    if (!strcmp(word, "fly")) {
        s_fly[0] = s_fly[1] = s_fly[2] = 0; s_fly[3] = 3;
        sscanf(what, "%f,%f,%f,%f", &s_fly[0], &s_fly[1], &s_fly[2], &s_fly[3]);
        fprintf(stderr, "[test] order %d: fly %s\n", number, what);
        s_flies.store(1, std::memory_order_release);
        return;
    }
    if (!strcmp(word, "go")) {
        s_place[0] = s_place[1] = s_place[2] = 0;
        sscanf(what, "%f,%f,%f", &s_place[0], &s_place[1], &s_place[2]);
        fprintf(stderr, "[test] order %d: go %s\n", number, what);
        s_places.store(1, std::memory_order_release);
        return;
    }
    if (!strcmp(word, "juice")) {
        s_juice[0] = 5; s_juice[1] = 1; s_juice[2] = 500; s_juice[3] = 3000; s_juice[4] = 0;
        sscanf(what, "%f,%f,%f,%f,%f", &s_juice[0], &s_juice[1], &s_juice[2], &s_juice[3], &s_juice[4]);
        fprintf(stderr, "[test] order %d: juice %s\n", number, what);
        s_juices.store(1, std::memory_order_release);
        return;
    }
    for (int i = 0; i < ORDERS; i++)
        if (!strcmp(word, kOrder[i].word)) {
            if (i == HURT) { s_hurt[0] = 0; s_hurt[1] = 1; s_hurt[2] = 0; sscanf(what, "%d,%d,%d", &s_hurt[0], &s_hurt[1], &s_hurt[2]); }
            if (i == THROW) { memset(s_throw, 0, sizeof s_throw); sscanf(what, "%f,%f,%f", &s_throw[0], &s_throw[1], &s_throw[2]); }
            s_number.store(number); s_order.store(i, std::memory_order_release); return; }
    fprintf(stderr, "[test] order %d: '%s' is none\n", number, word);
}

/* takes what was counted since the last line */
void writeLine(FILE* f, double seconds)
{
    uint32_t n[BUCKETS], all = 0;
    for (int i = 0; i < BUCKETS; i++) all += n[i] = s_bucket[i].exchange(0, std::memory_order_relaxed);
    const auto at = [&](double part) {
        uint32_t left = (uint32_t)(part * all);
        for (int i = 0; i < BUCKETS; i++) { if (n[i] > left) return (i + 0.5) / 10.0; left -= n[i]; }
        return 0.0;
    };
    fprintf(f, "%.0f\t%u\t%.2f\t%.2f\t%.1f\t%.1f\t%u\t%u\t%u\n", seconds, all, all ? at(0.5) : 0.0, all ? at(0.99) : 0.0,
            s_longest.exchange(0) / 1000.0, s_longestInPlay.exchange(0) / 1000.0, s_begun.load(), s_done[SAVE].load(), s_done[LOAD].load());
    fflush(f);
}

void watch(const char* orders, FILE* lines, double every)
{
    const uint64_t t0 = now();
    double next = every;
    if (orders) readOrders(orders, true);
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        if (orders) readOrders(orders, false);
        const double t = (double)(now() - t0) / 1e6;
        if (lines && t >= next) { writeLine(lines, t); while (next <= t) next += every; }
    }
}

}   /* namespace */

void test_play_init(void)
{
    const char* orders = getenv("PS3_TEST_ORDERS");
    const char* lines = getenv("PS3_TEST_WATCH");
    const char* e = getenv("PS3_TEST_WATCH_S");
    if (orders && !*orders) orders = nullptr;
    if (lines && !*lines) lines = nullptr;
    test_story_init(orders != nullptr);
    if (!orders && !lines) return;
    if (!ppu_hook_exists(kStep)) { fprintf(stderr, "[test] PS3_TEST_ORDERS, PS3_TEST_WATCH: no hook slot at %08X, this game module was built from an older hooks.txt: not used\n", kStep); return; }
    FILE* f = lines ? fopen(lines, "w") : nullptr;
    if (lines && !f) fprintf(stderr, "[test] PS3_TEST_WATCH: %s cannot be written\n", lines);
    if (f) { fprintf(f, "seconds\tframes\tmiddle\t99 %%\tlongest\tlongest in play\tworld began again\tsaves\tloads\n"); fflush(f); }
    s_stepBefore = ppu_hook_get(kStep);
    ppu_hook_set(kStep, step);
    if (ppu_hook_exists(kWorldBegins)) { s_worldBefore = ppu_hook_get(kWorldBegins); ppu_hook_set(kWorldBegins, worldBegins); }
    else fprintf(stderr, "[test] no hook slot at %08X: a world that begins again is not counted\n", kWorldBegins);
    fprintf(stderr, "[test] NOT FOR PLAY: orders from %s, lines to %s\n", orders ? orders : "nowhere", f ? lines : "nowhere");
    const double every = e ? atof(e) : 0.0;
    std::thread(watch, orders, f, every > 0.0 ? every : 60.0).detach();
}

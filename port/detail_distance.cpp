/*
 * How far away things keep their detail (F2, World, "Detail distance").
 *
 * The game asks at seven distances, 4 to 120 m, which version of a thing it draws, and whether it draws it at all: small props, cars, people, the parts
 * of a model, lamps' glow. They are all multiplied by one number of the camera, +0x2A8. 0x334EF0 makes that number anew at every step of a
 * camera: 1, less with a wide field of view, more with a narrow one, times the numbers in a list that the scripts fill (LOD_ADJUST: a mission wants
 * more or less somewhere). The list's head is at 0x0091A450, its end behind it; an entry has 32 bytes: +0x14 the number, +0x18 the next one,
 * +0x1C the one before.
 *
 * So the player's wish is one more entry of that list. Whoever measures a distance sees the same number, because it is the game's own: the walk through
 * the scene (job 205), models (0x114F60), what hides others (0x252D78), lamps, the city on the graphics card, how often poses are made, and the shadow
 * maps that are kept, which ask it when a thing's version may change (inf1_shadowstill.c). At 100 % there is no entry, and nothing is another way
 * than without this file.
 *
 * Three kinds of things have a wish of their own on top of that. The seven distances stand in the program's data as a table (0x0078AD84), and all of
 * the above read it from there: the first four, up to 35 m, are where small things end and where the finest shape of a large one does; the last
 * ones, from 60 m on, are the buildings' and other large things'. So the table itself is multiplied, and stays in order: what is far is never
 * nearer than what is near. People, cars and loose things are drawn by one function of the main thread (0x114F60, natives/main/characters.cpp).
 * It gets the program's own table beside the changed one, and one more factor. The city on the graphics card works its ranges out again after a
 * change, so a slider has to rest for a moment first.
 *
 * What it does not reach: blocks of the city that are not loaded in detail yet (128 switches of the loader say so, no distance), the skyline, where
 * people and cars appear (distances of their own), how far effects are made.
 *
 * Further away means more things in lists that have an end. A picture whose draw commands do not fit is not shown at all (0x1167C8), and what the walks
 * find beyond their room is not drawn. So the part above 100 % goes back in eighths while one of the two is more than FULL full, and comes again below
 * FREE. The number of the camera does that for all of them, whichever kind it is that reaches so far. The jobs of a picture (1,280, 472 seen) are not counted: they should grow no faster than the commands (1.46 of 5.24 MB seen).
 *
 *   PS3RECOMP_DETAIL_DISTANCE=1.00     times the game's distances, 0.50 to 4.00, or low (0.7), normal, high (1.5), ultra (2). At any time
 *   PS3_DETAIL_NEAR, PS3_DETAIL_FAR, PS3_DETAIL_PEOPLE=100    percent, 50 to 400, on top of it: small things and the finest shapes, large things, people
 *                                      and cars. With the one above at most 400
 *   PS3_PC_DETAIL_LOG=1                a line a second: the number in force, how full the two are
 */
#include "ppu_recomp.h"                     /* before the system's headers, as in main.cpp */

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps3emu/pc_city_inf1.h"
#include "ps3emu/ps3_edition.h"
#include "ps3emu/ppu_hooks.h"
#include "ps3emu/ps3_settings.h"
#include "detail_distance.h"
#include "../natives/spoons.h"

extern "C" unsigned long long ps3_qpc_us(void);

namespace {

const uint32_t kList = EA(0x0091A450);          /* {first, last} */
const uint32_t kOurs = EA(0x0071FF40);          /* between the program's two segments: nobody's */
const uint32_t kSteps = PC_CITY1_RADII;         /* seven floats */
const uint32_t kPeople = EA(0x0071FEFC);        /* nobody's, too: {how much further, 0, seven floats}, all 0 = as the game (natives/main/characters.cpp) */
const uint32_t kFound = EA(0x00915000);         /* what the walks of the last frame found, bytes: {end so far, begin, limit} (0x250638) */
const uint32_t kFrameEnd = EA(0x001167C8);      /* the end of a frame's drawing */
enum : uint32_t { E_NUMBER = 0x14, E_NEXT = 0x18, E_BEFORE = 0x1C, E_BYTES = 0x20 };
constexpr float LEAST = 0.5f, MOST = 4.0f, FULL = 0.60f, ALL_BACK = 0.85f, FREE = 0.45f;
constexpr int EIGHTHS = 8;
enum { NEAR_THINGS, FAR_THINGS, PEOPLE, KINDS, STEPS = 7, NEAR_STEPS = 4 };
enum : unsigned long long { REST_US = 250000 };                          /* a slider that moves is waited for */
enum : unsigned long long { BACK_US = 100000, AGAIN_US = 3000000 };      /* an eighth back, an eighth more: not sooner than this after the last one */

std::atomic<float> s_wish{ 1.0f };
std::atomic<float> s_kind[KINDS] = { { 1.0f }, { 1.0f }, { 1.0f } };    /* the wishes for a kind of thing, and what is in force of them */
float s_kindNow[KINDS] = { 1.0f, 1.0f, 1.0f }, s_kindLast[KINDS] = { 1.0f, 1.0f, 1.0f }, s_furthest = 1.0f;
float s_steps[STEPS];                           /* the program's own */
unsigned long long s_asked;
bool s_there, s_log;
float s_now = 1.0f, s_most = MOST;              /* what our entry says (1: it is not in the list) */
float s_commands;                               /* how full the draw commands were at the last frame's end */
int s_back;                                     /* eighths of the part above 100 % that are held back */
unsigned long long s_moved, s_said;
ppu_hook_fn s_was;

void put(uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); vm_write32(a, v); }
float fullness(uint32_t used, uint32_t begin, uint32_t limit)
{
    return begin && limit > begin && used > begin ? (float)(used - begin) / (float)(limit - begin) : 0.0f;
}

/* the list as the game does it (0x50120, 0x4E4870), on its main thread */
bool linked()
{
    const uint32_t before = vm_read32(kOurs + E_BEFORE);
    return vm_read32(before ? before + E_NEXT : kList) == kOurs;
}
void join()
{
    const uint32_t last = vm_read32(kList + 4);
    vm_write32(kOurs + E_NEXT, 0);
    vm_write32(kOurs + E_BEFORE, last);
    vm_write32(last ? last + E_NEXT : kList, kOurs);
    vm_write32(kList + 4, kOurs);
}
void leave()
{
    const uint32_t next = vm_read32(kOurs + E_NEXT), before = vm_read32(kOurs + E_BEFORE);
    vm_write32(before ? before + E_NEXT : kList, next);
    vm_write32(next ? next + E_BEFORE : kList + 4, before);
    for (uint32_t i = 0; i < E_BYTES; i += 4) vm_write32(kOurs + i, 0);
}

/* 001167C8 (r3): commands +0x64 the two halves, +0x6C which, +0x70 used up to, +0x868 the end. Its body starts them anew */
void frame_end(ppu_context* c, ppu_hook_body body)
{
    if (s_wish.load(std::memory_order_relaxed) * s_furthest > 1.0f) {
        const uint32_t self = (uint32_t)c->gpr[3];
        s_commands = fullness(vm_read32(self + 0x70), vm_read32(self + 0x64 + 4 * (vm_read32(self + 0x6C) & 1)), vm_read32(self + 0x868));
    }
    if (s_was) s_was(c, body);
    else ppu_hook_call(c, body);
}

/* how much of the part above 100 % there is room for. In steps: with every new number the kept shadow maps ask all things again */
void hold(float wish, float full, unsigned long long now)
{
    const int was = s_back;
    if (full > ALL_BACK) s_back = EIGHTHS;
    else if (full > FULL && s_back < EIGHTHS && now - s_moved >= BACK_US) s_back++;
    else if (full < FREE && s_back > 0 && now - s_moved >= AGAIN_US) s_back--;
    if (s_back == was) return;
    s_moved = now;
    if (s_back > was && (!was || now - s_said > 10000000ull)) {
        s_said = now;
        fprintf(stderr, "[detail] %.0f %% of the room for what is drawn is used: %.2f times the game's distances for now, not %.2f\n", (double)full * 100.0,
                1.0 + (double)(wish - 1.0f) * (double)(EIGHTHS - s_back) / (double)EIGHTHS, (double)wish);
    }
}

float parse(const char* value)
{
    static const struct { const char* name; float k; } names[] = { { "low", 0.7f }, { "normal", 1.0f }, { "high", 1.5f }, { "ultra", 2.0f } };
    if (!value || !*value) return 1.0f;
    for (const auto& n : names) if (!strcmp(value, n.name)) return n.k;
    const float k = (float)atof(value);
    if (!(k > 0.0f)) return 1.0f;
    return k < LEAST ? LEAST : k > MOST ? MOST : k;
}
int apply(const char* value)                    /* the menu's thread */
{
    s_wish.store(parse(value), std::memory_order_relaxed);
    return 1;
}

template <int KIND> int apply_kind(const char* value)
{
    const float percent = value && *value ? (float)atof(value) : 100.0f;
    s_kind[KIND].store(!(percent > 0.0f) ? 1.0f : percent < 100.0f * LEAST ? LEAST : percent > 100.0f * s_most ? s_most : percent / 100.0f, std::memory_order_relaxed);
    return 1;
}
float number(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }
/* the wishes for a kind of thing -> the table, and the people's own */
void kinds()
{
    float w[KINDS];
    const float all = s_wish.load(std::memory_order_relaxed);
    for (int i = 0; i < KINDS; i++) {
        w[i] = s_kind[i].load(std::memory_order_relaxed);
        if (all > 1.0f && w[i] * all > MOST) w[i] = MOST / all;     /* both together: no further than either alone, that is as far as was played with */
    }
    const bool table = w[NEAR_THINGS] != s_kindNow[NEAR_THINGS] || w[FAR_THINGS] != s_kindNow[FAR_THINGS];
    if (!table && w[PEOPLE] == s_kindNow[PEOPLE]) return;
    const unsigned long long now = ps3_qpc_us();
    if (memcmp(w, s_kindLast, sizeof w)) { memcpy(s_kindLast, w, sizeof w); s_asked = now; return; }
    if (now - s_asked < REST_US) return;
    memcpy(s_kindNow, w, sizeof w);
    s_furthest = 1.0f;
    for (const float k : w) if (k > s_furthest) s_furthest = k;
    if (table) {
        const float least = s_steps[NEAR_STEPS - 1] * w[NEAR_THINGS];
        for (int i = 0; i < STEPS - 1; i++) {                       /* (behind the last one is nothing) */
            const float d = s_steps[i] * w[i < NEAR_STEPS ? NEAR_THINGS : FAR_THINGS];
            put(kSteps + 4 * (uint32_t)i, d < least && i >= NEAR_STEPS ? least : d);
        }
        pc_city1_distances();
    }
    const bool own = w[NEAR_THINGS] != 1.0f || w[FAR_THINGS] != 1.0f || w[PEOPLE] != 1.0f;
    for (int i = 0; i < STEPS; i++) put(kPeople + 8 + 4 * (uint32_t)i, own ? s_steps[i] : 0.0f);
    put(kPeople, own ? w[PEOPLE] : 0.0f);
    fprintf(stderr, "[detail] times the game's distances: %.2f small things, %.2f large things, %.2f people and cars\n", (double)w[NEAR_THINGS], (double)w[FAR_THINGS], (double)w[PEOPLE]);
}

}   /* namespace */

/* the program is in memory and has not run yet */
void detail_distance_init(void)
{
    bool empty = true;
    for (uint32_t i = 0; i < E_BYTES; i += 4) empty = empty && !vm_read32(kOurs + i);
    if (!empty) { fprintf(stderr, "[detail] not the program this was written for: the game's distances\n"); return; }
    /* a list that ends too soon is only seen with this hook; and with the PS3's room for jobs (430) there is none to give */
    if (!ppu_hook_exists(kFrameEnd) || !spoons_word("scene") || !spoons_word("queue")) {
        s_most = 1.0f;
        fprintf(stderr, "[detail] no further than the game's distances: its lists have the PS3's room\n");
    }
    else { s_was = ppu_hook_get(kFrameEnd); ppu_hook_set(kFrameEnd, frame_end); }
    const char* log = getenv("PS3_PC_DETAIL_LOG");
    s_log = log && *log == '1';
    s_there = true;
    apply(getenv("PS3RECOMP_DETAIL_DISTANCE"));
    ps3_setting_register("PS3RECOMP_DETAIL_DISTANCE", apply);

    static const float known[STEPS] = { 400.0f, 750.0f, 1500.0f, 3500.0f, 6000.0f, 12000.0f, 1000000.0f };
    bool same = true;
    for (uint32_t i = 0; i < STEPS; i++) { s_steps[i] = number(kSteps + 4 * i); same = same && s_steps[i] == known[i]; }
    for (uint32_t i = 0; i < STEPS + 2; i++) same = same && !vm_read32(kPeople + 4 * i);
    if (!same) { fprintf(stderr, "[detail] not the table this was written for: one distance for all kinds of things\n"); return; }
    static const struct { const char* name; int (*apply)(const char*); } kind[KINDS] = {
        { "PS3_DETAIL_NEAR", apply_kind<NEAR_THINGS> }, { "PS3_DETAIL_FAR", apply_kind<FAR_THINGS> }, { "PS3_DETAIL_PEOPLE", apply_kind<PEOPLE> } };
    for (const auto& s : kind) { s.apply(getenv(s.name)); ps3_setting_register(s.name, s.apply); }
}

/* once a frame on the game's main thread, between two pictures: no camera is at its step then */
void detail_distance_frame(void)
{
    float k = s_wish.load(std::memory_order_relaxed);
    if (!s_there) return;
    kinds();
    if (k == 1.0f && s_now == 1.0f && s_furthest == 1.0f) { s_back = 0; return; }
    if (k > s_most) k = s_most;
    if (k * s_furthest > 1.0f) {
        const float found = fullness(vm_read32(kFound), vm_read32(kFound + 4), vm_read32(kFound + 8));
        const unsigned long long now = ps3_qpc_us();
        const float wish = k * s_furthest;                          /* of the kind of thing that reaches furthest */
        hold(wish, found > s_commands ? found : s_commands, now);
        if (s_back) k = (1.0f + (wish - 1.0f) * (float)(EIGHTHS - s_back) / (float)EIGHTHS) / s_furthest;
        static unsigned long long s_line;
        if (s_log && now - s_line >= 1000000) {
            s_line = now;
            fprintf(stderr, "[detail] %.3f of %.2f; commands %.1f %%, what the walks found %.1f %%\n", (double)(k * s_furthest), (double)wish, (double)s_commands * 100.0, (double)found * 100.0);
        }
    } else {
        s_back = 0;
        s_commands = 0.0f;
    }
    const bool in = s_now != 1.0f && linked();
    if (k == s_now && in == (k != 1.0f)) return;
    if (k == 1.0f) {
        if (in) leave();
    } else {
        put(kOurs + E_NUMBER, k);
        if (!in) join();
    }
    s_now = k;
}

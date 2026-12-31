/*
 * port/detail_distance.cpp against a small guest memory: the game's list of numbers is walked, filled and emptied as the game does it, while the menu
 * changes the player's; nothing is written at 100 %; and the part above 100 % goes back when a list gets full. Whether the addresses are right
 * needs the game.
 *
 *   clang++ -std=c++20 -Iport/tests -Iengine/include port/tests/test_detail_distance.cpp -o t.exe && t.exe
 */
#include "../detail_distance.cpp"

#include <cmath>
#include <vector>

uint8_t* g_mem;
int g_writes;

namespace {
int s_fail, s_bodies;
unsigned long long s_clock = 5000000;
ppu_hook_fn s_end;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); s_fail++; } } while (0)
constexpr uint32_t LIST = 0x91A450, OURS = 0x71FF40, FOUND = 0x915000, DRAWS = 0x8E3880, NODES_AT = 0xA00000;
/* 0x335150: what the camera's step makes of the list; with it, does it hang together both ways? */
double product()
{
    double k = 1.0; uint32_t last = 0, n = 0;
    for (uint32_t e = vm_read32(LIST); e && n < 100; e = vm_read32(e + 0x18), n++) { CHECK(vm_read32(e + 0x1C) == last); k *= number(e + 0x14); last = e; }
    CHECK(n < 100 && vm_read32(LIST + 4) == last);
    return k;
}
void game_adds(uint32_t e, float k)                 /* 0x50120 */
{
    put(e + 0x14, k); vm_write32(e + 0x18, 0); vm_write32(e + 0x1C, 0);
    if (const uint32_t last = vm_read32(LIST + 4)) { vm_write32(last + 0x18, e); vm_write32(e + 0x1C, last); } else vm_write32(LIST, e);
    vm_write32(LIST + 4, e);
}
void game_takes(uint32_t e)                         /* 0x4E4870 */
{
    const uint32_t next = vm_read32(e + 0x18), before = vm_read32(e + 0x1C);
    vm_write32(before ? before + 0x18 : LIST, next); vm_write32(next ? next + 0x1C : LIST + 4, before);
}
void body(ppu_context*) { s_bodies++; }
/* a frame: how full the commands and what the walks found are */
void frame(double commands = 0.1, double found = 0.1, unsigned long long us = 16667)
{
    vm_write32(DRAWS + 0x6C, vm_read32(DRAWS + 0x6C) ^ 1);
    const uint32_t begin = vm_read32(DRAWS + 0x64 + 4 * vm_read32(DRAWS + 0x6C));
    vm_write32(DRAWS + 0x868, begin + 0x500000); vm_write32(DRAWS + 0x70, begin + (uint32_t)(commands * 0x500000));
    vm_write32(FOUND, 0x2000000 + (uint32_t)(found * 1474560)); vm_write32(FOUND + 4, 0x2000000); vm_write32(FOUND + 8, 0x2000000 + 1474560);
    ppu_context c; memset(&c, 0, sizeof c); c.gpr[3] = DRAWS;
    s_end(&c, body);
    s_clock += us;
    detail_distance_frame();
}
bool near_to(double a, double b) { return fabs(a - b) < 1e-5; }
}   /* namespace */

int s_told;
extern "C" {
unsigned long long ps3_qpc_us(void) { return s_clock; }
void pc_city1_distances(void) { s_told++; }
int ppu_hook_exists(uint32_t) { return 1; }
int ppu_hook_set(uint32_t a, ppu_hook_fn f) { CHECK(a == 0x1167C8); s_end = f; return 1; }
ppu_hook_fn ppu_hook_get(uint32_t) { return nullptr; }
void ppu_hook_call(ppu_context* c, ppu_hook_body b) { b(c); }
}

int main()
{
    g_mem = (uint8_t*)calloc(1, 0x1000000);
    vm_write32(DRAWS + 0x64, 0x3000000); vm_write32(DRAWS + 0x68, 0x3500000);
    const float steps[7] = { 400, 750, 1500, 3500, 6000, 12000, 1000000 };
    for (int i = 0; i < 7; i++) put(0x78AD84 + 4 * i, steps[i]);
    detail_distance_init();
    CHECK(ps3_setting_applier("PS3RECOMP_DETAIL_DISTANCE") != nullptr && s_end);
    const auto wish = [](const char* v) { CHECK(ps3_setting_apply("PS3RECOMP_DETAIL_DISTANCE", v) == 1); };

    CHECK(parse("") == 1.0f && parse("low") == 0.7f && parse("ultra") == 2.0f && parse("1.35") == 1.35f && parse("9") == 4.0f && parse("0.1") == 0.5f && parse("x") == 1.0f && parse("nan") == 1.0f);

    /* the game's own: not one write */
    g_writes = 0; detail_distance_frame(); detail_distance_frame(); CHECK(!g_writes && product() == 1.0);
    /* alone in the list, then changed, then gone without a trace */
    wish("1.50"); frame(); CHECK(near_to(product(), 1.5));
    g_writes = 0; detail_distance_frame(); CHECK(!g_writes);
    wish("0.75"); frame(); CHECK(near_to(product(), 0.75));
    wish("1.00"); frame(); CHECK(product() == 1.0 && !vm_read32(LIST) && !vm_read32(LIST + 4));
    for (uint32_t i = 0; i < 32; i += 4) CHECK(!vm_read32(OURS + i));

    /* with entries of the scripts', which come and go before and behind it */
    uint32_t rnd = 1; std::vector<uint32_t> in; double theirs = 1.0;
    const char* const wishes[] = { "0.50", "1.00", "1.25", "2.00", "1.00", "0.7" };
    float ours = 1.0f;
    for (int i = 0; i < 20000; i++) {
        rnd = rnd * 1103515245u + 12345u;
        const uint32_t r = rnd >> 16;
        if (r % 3 == 0 && in.size() < 6) {
            uint32_t e = NODES_AT; while (true) { bool used = false; for (uint32_t x : in) used = used || x == e; if (!used) break; e += 32; }
            game_adds(e, r % 2 ? 2.0f : 0.5f); in.push_back(e);
        } else if (r % 3 == 1 && !in.empty()) {
            const size_t k = r / 3 % in.size(); game_takes(in[k]); in.erase(in.begin() + (long)k);
        } else { const char* w = wishes[r / 3 % 6]; wish(w); ours = parse(w); }
        frame();
        theirs = 1.0; for (uint32_t e : in) theirs *= number(e + 0x14);
        CHECK(fabs(product() - theirs * ours) < 1e-4 * theirs);
    }
    while (!in.empty()) { game_takes(in.back()); in.pop_back(); }
    /* the game emptied the list itself: it goes in again */
    wish("1.50"); frame(); vm_write32(LIST, 0); vm_write32(LIST + 4, 0); frame(); CHECK(near_to(product(), 1.5));

    /* room. A quarter more things: nothing; more than FULL: down by eighths, a tenth of a second each; nearly none: all at once */
    wish("2.00"); for (int i = 0; i < 60; i++) frame(0.5, 0.3); CHECK(near_to(product(), 2.0));
    frame(0.7); CHECK(near_to(product(), 1.875)); frame(0.7); CHECK(near_to(product(), 1.875));
    for (int i = 0; i < 7; i++) frame(0.7); CHECK(near_to(product(), 1.75));
    for (int i = 0; i < 100; i++) frame(0.5); CHECK(near_to(product(), 1.75));                 /* in between: it stays */
    frame(0.1, 0.9); CHECK(near_to(product(), 1.0) && !vm_read32(LIST));
    for (int i = 0; i < 100; i++) frame(0.5); CHECK(near_to(product(), 1.0));                  /* and is watched while nothing is left of it */
    for (int i = 0; i < 60 * 3 + 2; i++) frame(0.3); CHECK(near_to(product(), 1.125));
    for (int i = 0; i < 60 * 25; i++) frame(0.3); CHECK(near_to(product(), 2.0));
    /* below 100 % nothing is held back, however full */
    wish("0.50"); for (int i = 0; i < 100; i++) frame(0.95, 0.95); CHECK(near_to(product(), 0.5));
    wish("1.00"); frame(0.95); CHECK(product() == 1.0 && !vm_read32(LIST));
    /* a wish for a kind of thing: when the slider rests, once, in order; the people's own table is the program's */
    const auto kind = [](const char* n, const char* v) { CHECK(ps3_setting_apply(n, v) == 1); };
    const auto far_ = [](int i) { return number(0x78AD84 + 4 * i); };
    const auto rest = [] { for (int i = 0; i < 20; i++) frame(); };
    rest(); CHECK(!s_told && !vm_read32(0x71FEFC));
    kind("PS3_DETAIL_NEAR", "150"); frame(); kind("PS3_DETAIL_NEAR", "200"); for (int i = 0; i < 10; i++) frame();
    CHECK(!s_told && far_(0) == 400); rest();
    CHECK(s_told == 1 && far_(0) == 800 && far_(1) == 1500 && far_(2) == 3000 && far_(3) == 7000 && far_(4) == 7000 && far_(5) == 12000 && far_(6) == 1000000);
    CHECK(number(0x71FEFC) == 1 && !vm_read32(0x71FF00)); for (int i = 0; i < 7; i++) CHECK(number(0x71FF04 + 4 * i) == steps[i]);
    CHECK(product() == 1.0);
    for (int i = 0; i < 60; i++) frame(0.7); CHECK(near_to(product(), 0.5));                   /* full: the kind that reaches so far is back at the game's */
    for (int i = 0; i < 60 * 26; i++) frame(0.3); CHECK(product() == 1.0 && !vm_read32(LIST));
    kind("PS3_DETAIL_FAR", "50"); kind("PS3_DETAIL_NEAR", "100"); rest(); CHECK(s_told == 2 && far_(3) == 3500 && far_(4) == 3500 && far_(5) == 6000);
    kind("PS3_DETAIL_FAR", ""); kind("PS3_DETAIL_PEOPLE", "250"); rest(); CHECK(s_told == 3 && far_(4) == 6000 && number(0x71FEFC) == 2.5f);
    kind("PS3_DETAIL_PEOPLE", "75"); rest(); CHECK(s_told == 3 && number(0x71FEFC) == 0.75f);
    kind("PS3_DETAIL_PEOPLE", "9999"); rest(); CHECK(number(0x71FEFC) == 4.0f);
    wish("2.00"); rest(); CHECK(number(0x71FEFC) == 2.0f); wish("1.00"); rest(); CHECK(number(0x71FEFC) == 4.0f);       /* 400 % is the most of all together */
    kind("PS3_DETAIL_PEOPLE", "x"); rest(); CHECK(s_told == 3); for (int i = 0; i < 9; i++) CHECK(!vm_read32(0x71FEFC + 4 * i));
    for (int i = 0; i < 7; i++) CHECK(far_(i) == steps[i]);
    g_writes = 0; rest(); CHECK(!g_writes || product() == 1.0);
    const int before = s_bodies; frame(); CHECK(s_bodies == before + 1);

    printf(s_fail ? "%d FAILED\n" : "detail distance: all right\n", s_fail);
    return s_fail != 0;
}

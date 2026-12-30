/* The draw lists' jobs of a pass (000B0ED0): records, inputs of the jobs and marks next to the game's function. And with PS3_PC_EMPTY_CLASSES=1
 * (set here if it is not set): what it does where a walk is through must be what the game does for a pass without the classes the walk found nothing for;
 * in a picture's view, for a class with a copy of its program and while the walk still runs nothing may be left out. */
// pc: job_submit.cpp
// translated: 000B0ED0 00298A50 00259D50 00259D80 00452AB0 00485330 004852B8 00484A48 004BE338
#include "translated_harness.h"

using namespace harness;

/* before the variable is read: job_submit.cpp reads it when the program starts */
static bool s_leaves;
__attribute__((constructor(101))) static void beforeAll()
{
    if (!getenv("PS3_PC_EMPTY_CLASSES")) _putenv("PS3_PC_EMPTY_CLASSES=1");
    s_leaves = !strcmp(getenv("PS3_PC_EMPTY_CLASSES"), "1");
}

extern "C" uint64_t* pc_stat_slot(const char*, const char*, const char*, int) { static uint64_t slot; return &slot; }
extern "C" void (vm_write64)(uint64_t a, uint64_t v) { ppu_lean_st64((uint32_t)a, v); }
extern "C" int small_job_wanted(uint32_t) { return 0; }
extern "C" int small_job_do(uint32_t, const uint8_t*, uint32_t, const uint8_t*, int) { return 0; }

enum : uint32_t { kClasses = 120, kPass = 2, kEntries = 24 };
static Addr s_told;                                              /* what the jobs were given, and what stands in their records by then */

static uint64_t answer(ppu_context* c, uint32_t address, int number)
{
    switch (address) {
    case 0x000FB058: w32((uint32_t)c->gpr[4], 0x31234560); return 0;
    case 0x0025A990: return (uint32_t)c->gpr[3] + 0x40;
    case 0x002CF5C8: {                                           /* a job is handed in: its number, two words */
        const uint32_t n = r32(s_told), entries = (uint32_t)c->gpr[6], list = (uint32_t)c->gpr[7];
        uint32_t sum = (uint32_t)c->gpr[4] * 31 + (uint32_t)c->gpr[5] * 7 + (uint32_t)c->gpr[8];
        for (uint32_t k = 0; k < entries * 3; k++) sum = sum * 0x01000193 + r32(list + 4 * k);
        w32(s_told, n + 1);
        w32(s_told + 4 + 4 * (n & 1023), sum);
        const Addr out = (uint32_t)c->gpr[3];
        w16(out, (uint16_t)(n + 1)); w32(out + 4, 0x31000024); w32(out + 8, 77);
        return out;
    }
    }
    (void)number;
    return 0;
}

int main(int argc, char** argv)
{
    start(argc > 1 ? argv[1] : 0);
    s_answer = answer;
    s_arguments = 6;
    /* what each of them does not read, or gets a place on the stack for */
    s_unread = [](uint32_t address, int k) {
        switch (address) {
        case 0x002CFDB8: return k > 2;
        case 0x000FB058: return k > 1;
        case 0x0025A990: return k > 0;
        case 0x002CF5C8: return k > 5;
        case 0x000A0014: return k > 1;                           /* a class's method */
        }
        return false;
    };
    uint64_t made = 0, all = 0;
    int left = 0;
    for (int round = 0; round < 6000; round++) {
        clearArena();
        const Addr view = room(0xC00, 128), self = view + 0x380, queue = room(0x100, 128), methods = room(0x80), code = room(16), copyMethods = room(0x40), copy = room(16);
        const Addr tables = room(0x3C + 122 * 4 * 4), records = room(80 * 1100, 128), words = room(16), directory = room(256 * kEntries, 256);
        s_told = room(4 + 4 * 1024);
        w32(view + 0x8A0, queue); w32(self, view); w32(view, methods); w32(methods + 0x54, code); w32(code, 0x000A0054); w32(code + 4, 0x0078BFC0);
        w32(copyMethods + 0x14, copy); w32(copy, 0x000A0014); w32(copy + 4, 0x0078BFC0);
        w32(0x00768F88, tables);
        const bool picture = rnd(4) == 0, through = rnd(5) != 0;
        w32(view + 0x284, picture ? 1 : 2 << rnd(2));
        w32(queue + 0x60, (through ? 0 : 1 + rnd(40)) << 16 | rnd(0x10000));

        /* the last picture's records */
        const uint32_t had = rnd(200);
        w32(self + 0x380, records); w32(self + 0x384, had); w32(self + 0x38C, 1100);
        for (uint32_t k = 0; k < had; k++) { w32(records + 80 * k + 0x34, rnd(kClasses)); w32(records + 80 * k + 0x18, rnd(3) ? 0 : rnd(60)); }

        /* the walk's directory: some entries of this view */
        const uint32_t entries = rnd(8) ? 1 + rnd(kEntries - 1) : 0;
        w32(self + 0x80, directory); w32(self + 0x84, words); w32(self + 0xA8, view); w32(self + 0xAC, 5);
        w32(words, directory + 256 * entries); w32(words + 4, directory); w32(words + 8, directory + 256 * kEntries);
        bool some[kClasses + 8] = {}, mine = false;
        for (uint32_t e = 0; e < entries; e++) {
            const Addr at = directory + 256 * e;
            const bool here = rnd(3) != 0;
            w32(at, rnd(2) || here ? view : view + 0x1000); w32(at + 4, here ? 5 : 4);
            mine |= here;
            w16(at + 0xE, (uint16_t)rnd());                      /* (not the first class's begin: that is 0) */
            uint32_t end = 0;
            const uint32_t density = 1 + rnd(20);
            for (uint32_t k = 0; k < kClasses; k++) {
                const uint32_t n = rnd(density) ? 0 : 1 + rnd(30);
                end += n;
                if (here && n) some[k] = true;
                w16(at + 0x10 + 2 * k, (uint16_t)end);
            }
        }

        /* the pass: each class with a number of its own, as in the game mostly its place */
        const Addr table = tables + 0x3C + kPass * 122 * 4;
        bool gone[122] = {};
        for (uint32_t i = 0; i < 122; i++) {
            if (rnd(3) == 0) { w32(table + 4 * i, rnd(4) ? ~0u : rnd(121)); continue; }
            const Addr material = room(0x300);
            const uint32_t number = rnd(12) ? i : rnd(130);
            const bool copies = rnd(8) == 0;
            w32(table + 4 * i, material); w32(material, copyMethods); w32(material + 0x80, number); w8(material + 0x88, rnd(4) == 0);
            if (copies) w8(material + (rnd(2) ? 0x1FC : 0x2C0), 1);
            gone[i] = s_leaves && i < kClasses && number < kClasses && !some[number] && !copies && mine && through && !picture;
        }

        /* the PC version sees the whole table, the game's the one without those */
        static bool s_gone[122];
        static Addr s_table;
        memcpy(s_gone, gone, sizeof gone);
        s_table = table;
        const auto game = [](ppu_context* c) {
            uint32_t kept[122];
            for (uint32_t i = 0; i < 122; i++) { kept[i] = r32(s_table + 4 * i); if (s_gone[i]) w32(s_table + 4 * i, ~0u); }
            func_000B0ED0(c);
            for (uint32_t i = 0; i < 122; i++) w32(s_table + 4 * i, kept[i]);
        };
        ppu_context c;
        cleanContext(&c);
        c.gpr[3] = self; c.gpr[4] = 5; c.gpr[5] = kPass;
        compare("materials_submit", game::materials_submit, game, c, false, false);
        for (bool g : gone) left += g;
        made += r32(self + 0x384);
        all++;
    }
    printf("draw_classes: %.1f jobs a pass, %d classes left out in all\n", (double)made / (double)all, left);
    return finish("draw_classes") || (left != 0) != s_leaves;
}

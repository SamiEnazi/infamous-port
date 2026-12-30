/* What a part and a material write for the chip (draw_materials.cpp): every kind of parameter, the texture that swings above all, and what
 * happens where a piece of the frame's command memory ends. Compared are the words in the order in which the chip reads them, across
 * the jumps from piece to piece: the PC version may begin a new piece earlier than the game does.
 *
 *   python -P natives/main/tests/against_translated.py test_part_commands.cpp --port <work/port of a finished build> --image <EBOOT.elf> */
// pc: draw_materials.cpp guest_math.cpp
// translated: 0029B460 00298778 00298560 002985C8 00445BB0 004447C0 00445788 00445FB0 0044B9B8 0044BB98 003AA4C0 00298288
// translated: 00323E40 0025B9C8 0025B920 0041B13C 00261360 00261748 004B8B58 0031BBC8 0041ACBC 0041AFDC 0041AEEC 0014BCB0 002995F0
// translated: 00299AF8 0025E418 00196ED0 0032D528 003A7968 0041AA28 0041AC3C 0041AD6C 0041B0AC 0025AA18 003D6130 0041A1B0
// translated: 0025CF00 0031E090 0041B180 0041B22C 00419500 00419538 0041A1DC 0041A950 0041AA70 0041AC80 0041AD20 0041AE1C 0041AE60 0041AF30 0041B030 0041B110
#include "translated_harness.h"
#include "material_records.h"
#include "ps3emu/pc_city_inf1.h"

using namespace harness;
static pcr_vprog s_record;
static bool s_hasRecord;                                         /* the vertex program has a record: a pointer goes into the buffer */
namespace game {                                                 /* what other steps of a material want from elsewhere */
bool patch_block(const ppu_context*, Addr, uint32_t, int32_t, const uint32_t (*)[4]) { return false; }
void material_begun(Addr) {}
const pcr_vprog* vertex_record(const ppu_context*, Addr) { return s_hasRecord ? &s_record : 0; }
void vertex_words(uint32_t) {}
uint32_t begun_program(const ppu_context*, Addr fragment) { return load32(fragment + 0xC); }
void program_copied(uint32_t) {}
}
extern "C" const pc_city_host* pc_city_host_table(void) { static pc_city_host none; return &none; }

enum : uint32_t { kCommands = 0x008E40D4, kLastValues = 0x00906490 + 0x7D8, kPieces = 0x8000, kGuard = 0xA5A5A5A5, kPiece = 0x1000, kMostWords = 0x4000 };
struct Stream { uint32_t words[kMostWords]; uint32_t n, jumps, taken; bool good; };
static Stream s_stream[2];

/* the words from `from` to the buffer's end, as the chip comes by them */
static void follow(Stream* s, Addr from)
{
    const Addr to = r32(kCommands + 8);
    s->n = s->jumps = 0;
    s->good = true;
    while (from != to) {
        if (from < kArena || from >= kArena + kArenaBytes) { s->good = false; return; }
        const uint32_t h = r32(from);
        if ((h & 0xE0000003) == 0x20000000) {
            const uint32_t place = h & 0x1FFFFFFF;
            from = (place >> 20) - 0x10 + (kArena >> 20) << 20 | (place & 0xFFFFF);
            if (++s->jumps > 64) { s->good = false; return; }
            continue;
        }
        const uint32_t n = 1 + (h >> 18 & 0x7FF);
        if (s->n + n > kMostWords || from < kArena || from + 4 * n > kArena + kArenaBytes) { s->good = false; return; }
        for (uint32_t k = 0; k < n; k++) s->words[s->n++] = r32(from + 4 * k);
        from += 4 * n;
    }
}

/* the first piece has `left` bytes; the next ones lie right behind it or somewhere else */
static Addr s_first, s_end;
static void buffer(uint32_t left, bool behind)
{
    const Addr pieces = room(kPieces, 0x1000), counter = room(16);
    for (uint32_t k = 0; k < kPieces; k += 4) w32(pieces + k, kGuard);
    s_end = pieces + kPiece - 4;
    s_first = s_end - left;
    w32(0x009689A4, kCommands);
    w32(kCommands, pieces); w32(kCommands + 4, s_end); w32(kCommands + 8, s_first);
    w32(kCommands + 0xC, r32(r32(0x0078BFC0 - 0x7BD4) - 0x8000));
    w32(kCommands + 0x10, counter); w32(kCommands + 0x14, pieces + kPieces); w32(kCommands + 0x18, 0);
    w32(counter, behind ? pieces + kPiece : pieces + 3 * kPiece);
}
static Addr s_pages;                                             /* which of the chip's pages a megabyte is, 16 bits each */
static void pages()
{
    s_pages = room(0x2000);
    for (uint32_t k = 0; k < 2; k++) w16(s_pages + 2 * ((kArena >> 20) + k), (uint16_t)(0x10 + k));
    w32(0x00968A00 + 0x34, s_pages);
}

typedef void (*Translated)(ppu_context*);
typedef bool (*Pc)(ppu_context*);
struct Tally { const char* name; int runs, declined, different, pieces; };
static uint8_t* s_was;

/* both on the same memory; -> did the PC version do it */
static bool both(Tally* t, Pc pc, Translated game, const ppu_context& in, bool behind, std::initializer_list<uint32_t> changed)
{
    if (!s_was) s_was = (uint8_t*)malloc(kArenaBytes);
    uint8_t head[0x40];
    const uint32_t bytes = s_next - kArena, lastValues = r32(kLastValues);
    memcpy(s_was, vm_base + kArena, bytes);
    memcpy(head, vm_base + kCommands, sizeof head);
    const Addr first = s_first;
    uint32_t kept[2][8] = {};
    bool done = false, bad = false;
    t->runs++;
    for (int pass = 0; pass < 2; pass++) {
        ppu_context c = in;
        if (pass) game(&c);
        else {
            done = pc(&c);
            if (!done) {
                t->declined++;
                if (memcmp(&c.gpr[1], &in.gpr[1], 10 * sizeof in.gpr[0])) {      /* (none of these takes a float) */
                    if (t->different++ < 4) fprintf(stderr, "%s run %d: declined, but the arguments are others\n", t->name, t->runs);
                }
                return false;
            }
            if (!behind)                                         /* nothing beyond the piece's end, where a jump may stand */
                for (Addr a = s_end + 4; a < s_end + 4 + kPiece; a += 4) bad |= r32(a) != kGuard;
        }
        follow(&s_stream[pass], first);
        uint32_t k = 0;
        for (uint32_t a : changed) kept[pass][k++] = r32(a);
        if (!pass) {
            t->pieces += r32(kCommands + 4) != s_end;
            memcpy(vm_base + kArena, s_was, bytes);
            memcpy(vm_base + kCommands, head, sizeof head);
            w32(kLastValues, lastValues);
        }
    }
    const Stream &p = s_stream[0], &g = s_stream[1];
    if (bad || !p.good || !g.good || p.n != g.n || memcmp(p.words, g.words, 4 * p.n) || memcmp(kept[0], kept[1], sizeof kept[0])) {
        if (t->different++ < 6) {
            fprintf(stderr, "%s run %d: %s%s%u words, the game's %u\n", t->name, t->runs, bad ? "wrote beyond the end; " : "", p.good && g.good ? "" : "no stream; ", p.n, g.n);
            for (uint32_t k = 0, shown = 0; k < p.n && k < g.n && shown < 6; k++)
                if (p.words[k] != g.words[k]) { shown++; fprintf(stderr, "  word %u: game %08X, pc %08X\n", k, g.words[k], p.words[k]); }
            for (int k = 0; k < 8; k++) if (kept[0][k] != kept[1][k]) fprintf(stderr, "  kept %d: game %08X, pc %08X\n", k, kept[1][k], kept[0][k]);
        }
    }
    return true;
}

/* ---- something to draw ---- */
static const uint8_t kValueBytes[11] = {24, 32, 12, 24, 4, 8, 12, 16, 4, 32, 4};
static uint32_t unit(int none) { return rnd(none) == 0 ? ~0u : rnd(12); }

static float swing(int what)                                     /* how far, how fast */
{
    switch (rnd(24)) {
    case 0: return 0.0f;
    case 1: return -0.0f;
    case 2: return 1e-40f;
    case 3: return rndf(-1e-18f, 1e-18f);
    case 4: return rndf(-3000.0f, 3000.0f);
    case 5: return (float)(int32_t)(rnd(9) - 4);
    case 6: return 1.57079637f * (float)(int32_t)(rnd(9) - 4);
    case 7: case 8: return rndf(-1.0f, 1.0f) * (what ? 1e-20f : 1e-18f);      /* (a turn at the edge of what is 0) */
    }
    return what ? rndf(-4.0f, 4.0f) : rndf(-7.0f, 7.0f);
}
static void parameterValues(uint32_t kind, Addr v)
{
    for (uint32_t k = 0; k < kValueBytes[kind] / 4; k++) wf(v + 4 * k, rndf(-3.0f, 3.0f));
    switch (kind) {
    case 0: case 1: case 2: w32(v + 8, rnd(4)); wf(v + 12, rndf(0.1f, 2.0f)); if (kind == 1) { wf(v + 24, (float)(1 + rnd(8))); wf(v + 28, (float)(1 + rnd(8))); } if (kind == 2) w32(v + 8, rnd(4)); break;
    case 3: for (uint32_t k = 0; k < 6; k++) wf(v + 4 * k, swing((int)k & 1)); if (rnd(400) == 0) w32(v + 4 * rnd(6), 0x7FC00000); break;
    case 4: case 10: w32(v, rnd(3)); break;
    case 5: case 9: for (uint32_t k = 0; k < kValueBytes[kind] / 4; k++) w32(v + 4 * k, 1 + rnd(8)); break;
    case 7: wf(v + 8, (float)(1 + rnd(8))); wf(v + 12, (float)(1 + rnd(8))); break;
    case 8: w32(v, rnd(3)); break;
    }
}

struct Scene { Addr material, part, drawn, instance, values, camera, layout, mesh, table, last; };
/* only: this kind of parameter (-1: any) */
static Scene scene(int only)
{
    Scene s;
    s.material = room(0x400); s.part = room(0x40); s.drawn = room(16); s.instance = room(0x40); s.values = room(44 * 40 + 16); s.camera = room(0x800);
    const Addr group = room(0x60), head = room(16), object = room(0x300), pose = room(0x20), own = room(48), owner = room(64), methods = room(0x40), light = room(0x40);
    s.mesh = room(0x80); s.table = room(0x160);
    const Addr m = s.material;
    w32(0x007CD080, s.camera); w32(0x007CD084, head); w32(head, m); w32(0x007CD088, group); w32(group, s.instance); w32(s.instance + 0x1C, s.values);
    w32(s.drawn, s.part);
    for (uint32_t k = 0; k < 44 * 40 + 16; k += 4) w32(s.values + k, rnd());
    for (uint32_t k = 0x400; k < 0x800; k += 4) w32(s.camera + k, rnd());
    wf(s.camera + 0x400 + 0x11C, rnd(30) ? rndf(0.0f, rnd(2) ? 40.0f : 4000.0f) : 0.0f); wf(s.camera + 0x400 + 0x120, rndf(0.0f, 4000.0f)); wf(s.camera + 0x400 + 0x128, rndf(0.0f, 1.0f));

    const uint32_t count = only >= 0 ? 1 : rnd(6);
    for (uint32_t k = 0; k < 5; k++) w32(m + 128 + 0x148 + 4 * k, unit(only >= 0 ? 40 : 8));
    w32(m + 128 + 0x15C, 30); w32(m + 128 + 0x160, 0); w32(m + 128 + 0x168, count);
    Addr v = s.values + 44 * 30 + 4;
    for (uint32_t k = 0; k < count; k++) {
        const uint32_t kind = only >= 0 ? (uint32_t)only : rnd(3) ? rnd(11) : 3;
        w32(m + 128 + 0x16C + 4 * k, kind);
        parameterValues(kind, v);
        v += kValueBytes[kind];
    }
    w32(m + 0x300, unit(3)); w32(m + 0x24, kArena + 0x100 * rnd(64)); w8(m + 0x28, rnd(3) == 0);
    for (uint32_t k = 0; k < 4; k++) w32(m + 0x330 + 4 * k, unit(3));
    s.layout = m + 0x200;
    w8(s.layout, (uint8_t)rnd(7));
    for (uint32_t k = 0; k < 6; k++) { w8(s.layout + 1 + k, (uint8_t)rnd(16)); w8(s.layout + 7 + k, (uint8_t)rnd(3)); w8(s.layout + 13 + k, (uint8_t)rnd(64)); }

    const Addr method = room(8);
    w32(s.part, methods); w32(methods + 8, method); w32(method, 0x0014BCB0); w32(method + 4, 0x0078BFC0);
    w32(s.part + 4, object); w32(s.part + 8, light); w32(s.part + 0xC, s.mesh); w32(s.part + 0x14, pose);
    w32(pose + 8, own); w32(pose + 12, owner);
    for (uint32_t k = 0; k < 8; k++) w8(pose + k, (uint8_t)rnd(256));
    w8(pose + 7, (uint8_t)(rnd(2) ? 1u << rnd(4) : rnd(256)));
    for (uint32_t k = 0; k < 12; k++) wf(own + 4 * k, rndf(-2.0f, 2.0f));
    for (uint32_t k = 0; k < 16; k++) wf(owner + 4 * k, (k & 3) == 3 ? (k == 15 ? 1.0f : 0.0f) : rndf(-2.0f, 2.0f));
    for (uint32_t k = 0; k < 16; k++) wf(0x00917900 + 16 + 4 * k, rndf(-2.0f, 2.0f));
    for (uint32_t k = 0; k < 0x80; k += 4) w32(s.mesh + k, rnd() & 0x7FFFFF);
    w16(s.mesh + 4, (uint16_t)(rnd(6) == 0 ? 0 : 1 + rnd(1500)));
    for (uint32_t k = 0; k < 3; k++) wf(s.mesh + 40 + 4 * k, rndf(-50.0f, 50.0f));
    for (uint32_t k = 0; k < 3; k++) w32(object + 112 + 12 + 4 * k, rnd());
    w32(object + 4, rnd(2) ? object : 0); w32(object + 0x14, methods);      /* (no list of glowing keys) */
    s.last = room(16); w32(s.last, rnd(3));

    w32(s.table + 0x138, rnd(10)); w32(s.table + 0x150, 3);
    for (uint32_t k = 0; k < 10; k++) { w32(s.table + 0x54 + 12 * k, rnd(6)); w32(s.table + 0x58 + 12 * k, rnd(400)); w32(s.table + 0x5C + 12 * k, rnd(30)); }
    return s;
}
static uint32_t left(uint32_t most) { return rnd(3) ? 4 * rnd(most / 4) : kPiece - 4; }

/* a vertex program and a fragment program */
static void programs(Addr material)
{
    const uint32_t instructions = 1 + rnd(200), constants = rnd(8);
    const Addr outer = room(0x40), at = room(0x100 + 16 * (instructions + constants) + 0x100), fragment = room(0x40);
    w32(material + 0x14, outer); w32(outer + 0x10, at - outer);
    w16(at, (uint16_t)instructions); w16(at + 2, (uint16_t)rnd(200)); w32(at + 4, rnd()); w32(at + 8, rnd()); w32(at + 12, rnd());
    const uint32_t values = ((4 * constants & 0x1FFFC) + 39) & ~15u, instructionsAt = (values + 16 * constants + 15) & ~15u;
    w16(at + 0x12, (uint16_t)instructionsAt); w16(at + 0x16, (uint16_t)constants);
    for (uint32_t k = 0; k < constants; k++) w32(at + 0x18 + 4 * k, rnd(400));
    for (uint32_t k = 0; k < 16 * (instructions + constants); k += 4) w32(at + values + k, rnd());
    w32(material + 0x1C, fragment);
    w16(fragment + 4, (uint16_t)rnd()); w16(fragment + 6, (uint16_t)rnd()); w32(fragment + 8, rnd()); w32(fragment + 0xC, rnd());
    w32(material + 0x40, rnd(40)); w32(material + 0x44, rnd(20));
    for (uint32_t k = 0; k < 3; k++) w32(material + 0x308 + 4 * k, unit(3));
    w32(0x008EE580 + 4, 0);
    w32(0x00918120 + 0x2020, 0x28000000);
}

int main(int argc, char** argv)
{
    start(argc > 1 ? argv[1] : 0);
    s_answer = [](ppu_context*, uint32_t, int) { return (uint64_t)0; };
    Tally kinds[12] = {}, parts = {"part_draw_plain"}, ends = {"part_finish"}, meshes = {"mesh_draw"}, values = {"instance_set_values"}, groups = {"group_draw"}, begins = {"material_begin"}, records = {"material_begin, record"};
    static char names[12][32];
    for (int k = 0; k < 12; k++) { snprintf(names[k], sizeof names[k], k < 11 ? "parameter kind %d" : "parameters, several", k); kinds[k].name = names[k]; }
    ppu_context c;
    const auto fresh = [&] { clearArena(); pages(); cleanContext(&c); c.vscr = 0x10000; c.gpr[13] = room(0x7100) + 0x7000; };      /* (denormals count as 0; the thread's own data) */
    const int often = 6000;
    for (int run = 0; run < often * 12; run++) {
        const int only = run % 12;
        fresh();
        const Scene s = scene(only < 11 ? only : -1);
        const bool behind = rnd(2);
        buffer(left(only == 3 || rnd(2) ? 200 : 1200), behind);
        c.gpr[3] = s.material + 128; c.gpr[4] = s.values; c.gpr[5] = rnd(256); c.gpr[6] = rnd(2) ? 1u << rnd(4) : 0; c.gpr[7] = r32(s.part + 4) + 112; c.gpr[8] = s.camera + 1024;
        c.gpr[9] = only == 4 && rnd(2) ? s.last : 0; c.gpr[10] = kCommands;
        both(&kinds[only], game::part_set_parameters, func_0029B460, c, behind, {s.last});
    }
    for (int run = 0; run < often * 4; run++) {
        fresh();
        const Scene s = scene(-1);
        const bool behind = rnd(2);
        buffer(left(900), behind);
        c.gpr[3] = s.material; c.gpr[4] = s.drawn;
        if (run & 1) both(&parts, game::part_draw_plain, func_00323E40, c, behind, {s.material + 0x28});
        else both(&ends, game::part_finish, func_0025B9C8, c, behind, {s.material + 0x28});
    }
    for (int run = 0; run < often; run++) {
        fresh();
        const Scene s = scene(-1);
        const bool behind = rnd(2);
        buffer(left(400), behind);
        c.gpr[3] = s.layout; c.gpr[4] = s.mesh; c.gpr[5] = kCommands;
        both(&meshes, game::mesh_draw, func_002995F0, c, behind, {});
        fresh();
        const Scene t = scene(-1);
        buffer(left(400), behind);
        const Addr before = room(44 * 40 + 16);
        memcpy(vm_base + before, vm_base + t.values, 44 * 40 + 16);
        for (int k = 0; k < 6; k++) wf(before + 4 * rnd(200), 1.0f);
        c.gpr[3] = t.table; c.gpr[4] = t.values; c.gpr[5] = rnd(2) ? before : 0; c.gpr[6] = kCommands;
        both(&values, game::instance_set_values, func_00299AF8, c, behind, {});
    }
    for (int run = 0; run < often; run++) {                      /* a group: its textures and values, then up to three times a part */
        fresh();
        const Scene s = scene(-1);
        const bool behind = rnd(2), lit = rnd(2);
        const Addr group = r32(0x007CD088), methods = room(0x40), draw = room(8), list = room(16), before = room(44 * 40 + 16);
        w32(s.material, methods); w32(methods + 0x1C, draw); w32(draw, 0x00323E40); w32(draw + 4, 0x0078BFC0);
        memcpy(vm_base + s.material + 140, vm_base + s.table, 0x150);       /* (at +0x1DC both have the same: the record they begin in) */
        w32(s.material + 0xDC, rnd(4)); w32(s.material + 0x1C4, r32(s.table + 0x138)); w32(s.material + 0x304, unit(3)); w32(s.material + 0x324, ~0u);
        for (uint32_t k = 0; k < 4; k++) { w32(s.material + 0x8C + 8 * k, rnd(16)); w32(s.material + 0x90 + 8 * k, rnd(30)); }
        const uint32_t many = rnd(4);
        w32(group + 16, list); w32(group + 20, many); w32(group + 0x40, 0);
        for (uint32_t k = 0; k < 3; k++) w32(list + 4 * k, s.part);
        w32(s.instance + 0x28, rnd(4));
        if (!lit && rnd(20) == 0) w32(group, 0);
        if (r32(group) == 0) w32(s.material + 0x1E8, 0);         /* (a part's parameters are the instance's) */
        memcpy(vm_base + before, vm_base + s.values, 44 * 40 + 16);
        for (int k = 0; k < 6; k++) wf(before + 4 * rnd(200), 1.0f);
        w32(kLastValues, rnd(2) ? before : 0);
        buffer(left(rnd(2) ? 500 : 2400), behind);
        c.gpr[3] = s.material;
        game::g_checking = rnd(4) == 0;
        both(&groups, lit ? game::group_draw_lit : game::group_draw, lit ? func_0031E090 : func_0025CF00, c, behind, {s.material + 0x28, kLastValues});
        game::g_checking = false;
    }
    for (int run = 0; run < often; run++) {
        fresh();
        const Scene s = scene(-1);
        programs(s.material);
        const bool behind = rnd(2);
        buffer(left(rnd(2) ? 400 : 3600), behind);
        c.gpr[3] = s.material;
        both(&begins, game::material_begin, func_0025E418, c, behind, {s.material + 0x24, r32(s.material + 0x1C) + 8});

        /* with a record: no more room taken than its pointer needs */
        s_hasRecord = true;
        const uint32_t constants = r16(r32(s.material + 0x14) + r32(r32(s.material + 0x14) + 0x10) + 0x16);
        const uint32_t need = 24 + 28 + 24 * constants + 60 + ((int32_t)r32(s.material + 0x308) >= 0 ? 24 : 0) + ((int32_t)r32(s.material + 0x30C) >= 0 ? 48 : 0);
        s_next = kArena + 0x100000;
        buffer(need + 4, false);
        ppu_context d = c;
        records.runs++;
        if (!game::material_begin(&d)) records.declined++;
        else if (r32(kCommands + 4) != s_end || r32(kCommands + 8) != s_first + need) records.different++;
        s_hasRecord = false;
    }

    int wrong = 0;
    const auto tell = [&](const Tally& t) { printf("%-26s %6d runs, %5d declined, %5d with a new piece, %d different\n", t.name, t.runs, t.declined, t.pieces, t.different); wrong += t.different; };
    for (const Tally& t : kinds) tell(t);
    for (const Tally* t : {&parts, &ends, &meshes, &values, &groups, &begins, &records}) tell(*t);
    printf("part_commands: %d wrong\n", wrong);
    return wrong != 0;
}

/* Who hangs in the air, and does the hero fall through what he stands on? For the log.
 *
 * Players send pictures of people who float, or slide over the ground in the pose of somebody who falls, and of a hero who sinks into the pavement.
 * So the port looks for it itself, four times a second, and says what the game knows about such a person at that moment. The people were the loader's
 * mistake (engine/runtime/prx/prx_loader.c: the falling state's step was replaced in the American program); the hero's fall is not explained yet.
 *
 * What somebody stands on is a list at +0x360 of a person: {the first entry, how many} at +0x370, the highest first, 64 bytes each (+0 the thing,
 * +4 its node, +8 the surface, +0x10 the point; natives/main/ground_contacts.cpp fills it).
 *   hangs    nothing within 60 cm under the feet for 1.5 s, while the height hardly changes (dead ones: nor the ground they last stood on)
 *   falls through   he stood on something, and within 1.5 s he is three metres under it, in nearly the same place, with nothing under his feet in between
 *            (somebody who lets himself drop from an edge without a step forward looks the same: the line says how long and how far).
 *            The line names the part of the city he is in: 2 = in the world, 0 = not there, 1 comes, 3 goes, 4 waits. The game holds him still over a
 *            part that is not 2 (2BF3D0), but only if it finds one: with part -1 he is not held
 *   held     every animation that goes on holds one of his 16 layers (natives/main/animation_commands.cpp) until it moves on or ends. With all 16
 *            held the next one finds no place, and the game writes to address 0. So: a line with their names when it gets to 9, and at each one more
 *   falls    somebody who is knocked down or thrown is in one state of the game's until he has landed (class 283; the hero, too): its phases 2, 3, 4 are the
 *            fall, 1 and 5 what comes after it. Nothing ends the fall but a touch (2BED10) and then two comparisons (2BCF60), and there is no limit of time:
 *              2BD0EC   the height of the ground + 1 cm > his own height
 *              2BD104   the speed upwards that the state remembers is not greater than the GROUND's own. After a touch that did not count, 2BDA20 lets
 *                       it remember the speed that is left then: if that is only a little more than 0, the fall goes on
 *            A line after 3, 10 and 60 s of it. The game looks for the ground with a line of its own (208508); here it is the list at +0x370, which
 *            only has what is close to his feet and does not know which things that line leaves out
 *   frozen   the game holds everybody still over a part of the city that is not loaded (2BF3D0): the same lines
 *   waits    a body that the touch pass (20AB18) has marked at +0xB2 and not put into its list is never told of a touch again. The list is on that function's
 *            stack: how long it was cannot be read afterwards, so the marks that are left are counted, once a minute
 *   weighs   everybody is made with a weight of -1500. Another one without being lifted or made light comes from the game's data or scripts
 *   goes down   the hero, in every frame in which he falls faster than 3 m/s without ground under him. Lines: after 3 and 10 s of it, when he is ten metres
 *            under the lowest ground he ever stood on, when he went down through a thing of a car's size, and how such a fall ended. The second line of
 *            each says which of these it was:
 *              the part of the city he stood over, or is over, has another state than 2          its ground was not loaded, or taken away under him
 *              the thing he stood on is not in the touch world, or its box is elsewhere          the same, for one thing
 *              boxes that overlap his, and no pair of the two                                    the pass that sorts the boxes (0020A930) lost it
 *              a pair, and nothing touched                                                       the test of the surfaces (002AF2F8, 0011F230) found nothing
 *              touched, and he falls on                                                          what comes after it
 *              his own box is not where he is                                                    his body does not follow him
 *            (Things that move get new boxes after the sorting: a few ends out of order, or one look without a pair, mean nothing.)
 * Only reads. PS3_PEOPLE_WATCH=0: not at all, 2: a line about everybody near him every second as well,
 * and the hero's held animations from 3 on.
 */
#include "ppu_recomp.h"                     /* before the system's headers, as in main.cpp */

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "ps3emu/ps3_edition.h"
#include "ps3emu/ppu_hooks.h"
#include "player_options.h"
#include "streets.h"

extern "C" void ps3_indirect_call_to(ppu_context* ctx, uint32_t target);

namespace {

const uint32_t kStep = EA(0x0010DBE8), kClock = EA(0x007BC650), kWorld = EA(0x00909600), kChanges = kWorld + 0x40, kLists = kWorld + 0xA06C, kTouchWorld = kWorld + 0xBBA4,
               kParts = EA(0x008E4B60);
enum { FIRST_BODY = 7, HERO = 10, LAST_BODY = 12 };
enum : uint32_t { FORM = 0x14, PARENT = 0x1C, NEXT = 0x38, HIDDEN = 0x58, STATE = 0xA8, PLACE = 0xE0, ANIMATION = 0x160, JOINTS = 0xF8, WEIGHT = 0x128, CONTACTS = 0x370, HEALTH = 0x754, LIFT_UNTIL = 0xF24, STUN_UNTIL = 0xF4C };
constexpr float kTicks = 1440.0f, kNear = 5000.0f, kHigh = 60.0f, kStill = 40.0f, kLong = 1.5f;
constexpr int kMostLines = 40;
/* of a person: SPOT + the form's MIDDLE is his own height as 2BCF60 takes it (355188), BODY + 0x10 his speed (355280), LAYERS three lists of states, TOUCHES his part in the touch pass */
enum : uint32_t { MIDDLE = 0x80, SPOT = 0x90, BODY = 0xF4, TOUCHES = 0x148, FROZEN = 0x34D, LET_GO = 0x34E, LAYERS = 0x350 };
enum { FALL_CLASS = 283, FALLS = 2, STILL = 100 };              /* what a person is watched for: phases 2 to 4, phase 1, phase 5, or being frozen */
constexpr float kWeight = -1500.0f;
constexpr int kMostFalls = 60, kMostOthers = 20;                /* lines about falls, and how many of them may be about the rest */

bool address(uint32_t a) { return a >= 0x10000u && a < 0xC0000000u && !(a & 3u); }
uint32_t word(uint32_t a) { return address(a) ? vm_read32(a) : 0; }
float number(uint32_t a) { const uint32_t v = word(a); float f; memcpy(&f, &v, 4); return f; }

struct Seen { uint32_t walk; float x, y, z, held, since; bool hangs, told, flew, wasDead; float lx, ly, lz, ground; uint32_t weighed; };        /* held: seconds over nothing; the place where that began */
std::unordered_map<uint32_t, Seen> s_seen;
struct { uint32_t people, hung, dead, through, up, thrown; float longest; int held; uint32_t fell, frozen, weigh, weighName; float fall, weight; int weighClass; } s_count;
struct Part { int number, state; };                              /* of the city */
struct { bool stood; float x, y, z, ground, since, was; uint32_t entry[4], name, cls; Part part; } s_hero;       /* where he last stood on something, how long ago; was: his height a look ago */
ppu_hook_fn s_before;
int s_mode = 1, s_lines;
uint32_t s_walk, s_minute = 1;                                   /* s_minute: which summary comes next */

struct Ground { int many; float under; };                       /* under: from the highest thing below him up to his place, cm */
Ground groundOf(uint32_t who, float z)
{
    const uint32_t entries = word(who + CONTACTS);
    const int many = (int)word(who + CONTACTS + 4);
    if (many <= 0 || many > 8 || !address(entries)) return { 0, 1e9f };
    return { many, z - number(entries + 0x18) };
}
/* a dead one's own place can stay behind while the body goes elsewhere: his lowest joint counts, wherever it is (false: he has none that were written) */
bool lowestJoint(uint32_t who, float x, float y, float z, float* at)
{
    const uint32_t joints = word(who + JOINTS), many = word(who + JOINTS + 4);
    int n = 0;
    float low = 1e9f;
    for (uint32_t k = 1; address(joints) && k < many && k < 256; k++) {
        const float jx = number(joints + 64 * k + 48), jy = number(joints + 64 * k + 52), jz = number(joints + 64 * k + 56);
        if (!std::isfinite(jx + jy + jz) || fabsf(jx - x) > 1000.0f || fabsf(jy - y) > 1000.0f || fabsf(jz - z) > 1000.0f) continue;
        n++;
        if (jz < low) { low = jz; at[0] = jx; at[1] = jy; at[2] = jz; }
    }
    return n >= 5;
}
uint32_t nameOf(uint32_t who) { return word(word(who + FORM) + 0xC); }

/* ---- who falls and does not land ------------------------------------------------------------------------------- */

/* The number of a thing's class. The method at +8 of its table gives back a constant: its two loads are read here instead of calling it, so no address is needed. */
int classNumber(uint32_t thing)
{
    const uint32_t way = word(word(thing) + 8), code = word(way), toc = word(way + 4);
    uint32_t base = 0, in = 0;
    for (uint32_t k = 0; k < 8; k++) {
        const uint32_t w = word(code + 4 * k), to = w >> 21 & 31, from = w >> 16 & 31, at = (uint32_t)(int32_t)(int16_t)(w & 0xFFFF);
        if (w == 0x4E800020u) break;                            /* blr */
        if (w >> 26 != 32) continue;                            /* lwz */
        if (from == 2) { base = word(toc + at); in = to; }
        else if (in && from == in && to == 3) return (int)word(word(base + at) + 4);
    }
    return -1;
}
/* the state in which somebody falls and lands, or 0 */
uint32_t fallOf(uint32_t who)
{
    static uint32_t s_table;                                    /* the methods of that class, once one was seen */
    for (uint32_t k = 0; k < 3; k++) {
        uint32_t state = word(word(who + LAYERS + 4 * k) + 0x80);
        for (int n = 0; address(state) && n < 32; n++, state = word(state + 0x24)) {
            if (s_table ? word(state) != s_table : classNumber(state) != FALL_CLASS) continue;
            s_table = word(state);
            return word(state + 0x1C) == who ? state : 0;
        }
    }
    return 0;
}
int phaseOf(uint32_t state) { return state ? (int)word(state + 0x2C) : -1; }
bool moves(uint32_t state) { const uint32_t a = word(state + 0x50); return address(a) && vm_read8(a + 0x5A); }      /* its animation has not ended (198E0) */
int watchedFor(uint32_t who, uint32_t state)
{
    if (vm_read8(who + FROZEN)) return STILL;
    const int phase = phaseOf(state);
    return phase >= 2 && phase <= 4 ? FALLS : (phase == 1 || phase == 5) && moves(state) ? phase : 0;
}

struct Fall {
    uint32_t walk; int cls, why; float x, y;                    /* where it began */
    float seconds, worst;                                       /* worst: the longest frame */
    int looks, touches, told, none, high, rising, fine;         /* looks in which: his body touches something, the state was told so, no ground, either comparison false, both true */
    int waits, waited;                                          /* the mark at +0xB2: looks in a row until now, the most */
    float over[2], up[2];                                       /* the least and the most: his height over the ground, the speed upwards against the ground's */
    float lastOver, lastUp; int lastTouch;                      /* the same two at the last look with a touch, and which look that was (0: none) */
    int lines;
};
std::unordered_map<uint32_t, Fall> s_falls;
float s_frameLength;                                            /* s, of the last quarter of a second */
int s_fallLines, s_otherLines;

struct Look { int many, touching; uint32_t entries, other; float own, ground, remembered, groundUp; bool told, waits, none, high, rising; };
Look lookAt(uint32_t who, uint32_t state)
{
    Look l = {};
    l.own = number(who + SPOT + 8) + number(word(who + FORM) + MIDDLE + 8);
    l.entries = word(who + CONTACTS);
    l.many = (int)word(who + CONTACTS + 4);
    if (l.many < 0 || l.many > 8 || !address(l.entries)) l.many = 0;
    l.none = !l.many;
    if (l.many) {                                               /* the first is the highest */
        l.ground = number(l.entries + 0x18);
        l.groundUp = number(word(word(l.entries) + BODY) + 0x18);
        l.high = !(l.ground + 1.0f > l.own);
    }
    if (state) {
        l.remembered = number(state + 0x48);
        l.rising = l.remembered > l.groundUp;
        l.told = vm_read8(state + 0x58) != 0;
    }
    const uint32_t body = word(who + TOUCHES);
    if (address(body)) {
        l.waits = vm_read8(body + 0xB2) != 0;
        uint32_t pair = word(body + 0xAC);                      /* {the next, what is known of the two, the other body}; known: +0 their contacts */
        for (int n = 0; address(pair) && n < 64; n++, pair = word(pair))
            if (word(word(pair + 4))) { if (!l.touching++) l.other = word(word(pair + 8) + 0xA8); }
    }
    return l;
}
uint32_t nodeName(uint32_t animation, uint32_t which)           /* of the clip that it plays (+0x74) or is on the way to (+0x70); 0: none */
{
    const int32_t n = address(animation) ? (int32_t)word(animation + which) : -1;
    return n < 0 || n > 4096 ? 0 : word(word(word(word(animation + 0x60) + 4 * (uint32_t)n) + 0x14) + 0xC);
}

void tell(uint32_t who, const Fall& f, const Look& l, uint32_t state)
{
    const uint32_t body = word(who + BODY), animation = word(state + 0x50), him = word(kLists + 8 * HERO);
    const int phase = phaseOf(state);
    const float x = number(who + PLACE), y = number(who + PLACE + 4);
    char under[300] = "nothing in his list of grounds", up[120] = "", other[60] = "";
    int n = 0;
    for (int k = 0; k < l.many && n < (int)sizeof under - 60; k++) {
        const uint32_t e = l.entries + 64u * (uint32_t)k, thing = word(e);
        n += snprintf(under + n, sizeof under - (size_t)n, "%s%.2f (name %u, class %u)", k ? ", " : "the ground at ", (double)number(e + 0x18), nameOf(thing), word(word(thing + FORM)));
    }
    if (!l.none) snprintf(up, sizeof up, ", so %.2f cm over it (%.2f to %.2f)", (double)(l.own - l.ground), (double)f.over[0], (double)f.over[1]);
    else if (f.looks > f.none) snprintf(up, sizeof up, " now, %.2f to %.2f cm over one before", (double)f.over[0], (double)f.over[1]);
    if (l.touching) snprintf(other, sizeof other, " (now name %u, class %u)", nameOf(l.other), word(word(l.other + FORM)));
    char what[96];
    if (f.why == FALLS) snprintf(what, sizeof what, "falls for %.1f s and does not land", (double)f.seconds);
    else if (f.why == STILL) snprintf(what, sizeof what, "is frozen for %.1f s, the city there counts as not loaded", (double)f.seconds);
    else snprintf(what, sizeof what, "has landed, and the animation of phase %d does not end for %.1f s", f.why, (double)f.seconds);
    fprintf(stderr, "[port] somebody %s: name %u, class %d, health %.0f, phase %d (-1: no such state), %d bounces, frozen %d, let go %d, weight %.0f; %d looks, frames of %.1f ms, the longest %.1f. "
                    "Touch: his body touches something in %d of them%s, the state was told in %d, he waits for the pass now %d, at most %d looks in a row. "
                    "Height: his own %.2f, %s%s; too high in %d, no ground in %d. "
                    "Speed upwards: remembered %.4g, the ground's %.4g, the difference %.4g to %.4g; rising in %d. Touch, height and speed all right and still not landed: %d. "
                    "Now %.4g cm/s up, %.1f sideways, went %.0f cm. Animation %u: plays %u, on the way to %u, the phase wants %u. At %.0f %.0f, the hero %.0f m away, tick %u\n",
            what, nameOf(who), f.cls, (double)number(who + HEALTH), phase, state ? (int)word(state + 0x60) : 0, vm_read8(who + FROZEN), vm_read8(who + LET_GO), (double)number(who + WEIGHT),
            f.looks, (double)(s_frameLength * 1000.0f), (double)(f.worst * 1000.0f),
            f.touches, other, f.told, f.waits, f.waited,
            (double)l.own, under, up, f.high, f.none,
            (double)l.remembered, (double)l.groundUp, (double)(f.looks ? f.up[0] : 0.0f), (double)(f.looks ? f.up[1] : 0.0f), f.rising, f.fine,
            (double)number(body + 0x18), (double)hypotf(number(body + 0x10), number(body + 0x14)), (double)hypotf(x - f.x, y - f.y),
            address(animation) ? nameOf(animation) : 0u, nodeName(animation, 0x74), nodeName(animation, 0x70), phase >= 2 && phase <= 5 ? word(word(state + 0x68) + 4 * (uint32_t)(phase == 4 ? 4 : phase == 5 ? 3 : phase - 1)) : 0u,
            (double)x, (double)y, (double)hypotf(x - number(him + PLACE), y - number(him + PLACE + 4)) / 100.0, word(kClock + 4));
}

/* one look at somebody who is watched: count, and say it after 3, 10 and 60 s (after the landing: from 10 s on) */
void follow(uint32_t who, Fall& f, uint32_t state, float dt)
{
    const Look l = lookAt(who, state);
    f.seconds += dt;
    if (dt > f.worst) f.worst = dt;
    const float over = l.own - l.ground, up = l.remembered - l.groundUp;
    if (!l.none && (f.looks == f.none || over < f.over[0])) f.over[0] = over;
    if (!l.none && (f.looks == f.none || over > f.over[1])) f.over[1] = over;
    if (!f.looks || up < f.up[0]) f.up[0] = up;
    if (!f.looks || up > f.up[1]) f.up[1] = up;
    f.looks++;
    f.touches += l.touching != 0; f.told += l.told; f.none += l.none; f.high += l.high; f.rising += l.rising;
    f.fine += l.touching && !l.none && !l.high && !l.rising;
    if (l.touching && !l.none) { f.lastOver = over; f.lastUp = up; f.lastTouch = f.looks; }
    f.waits = l.waits ? f.waits + 1 : 0;
    if (f.waits > f.waited) f.waited = f.waits;
    static const float kWhen[] = { 3.0f, 10.0f, 60.0f };
    if (f.seconds >= 3.0f && f.why == FALLS && f.seconds > s_count.fall) s_count.fall = f.seconds;
    if (f.lines >= 3 || f.seconds < kWhen[f.lines]) return;
    const bool first = !f.lines++;
    if (first && f.why == FALLS) s_count.fell++;
    if (first && f.why == STILL) s_count.frozen++;
    if (first && f.why != FALLS && f.why != STILL) return;
    if (s_fallLines >= kMostFalls || (f.why != FALLS && s_otherLines >= kMostOthers)) return;
    s_fallLines++;
    s_otherLines += f.why != FALLS;
    tell(who, f, l, state);
}

/* four times a second, everybody near him and he himself: is there something to watch? Those who fall are then followed in every frame. weighed: the minute in which his weight was counted */
void notice(uint32_t who, int cls, float dt, uint32_t& weighed)
{
    const uint32_t state = fallOf(who);
    const int why = watchedFor(who, state);
    const auto old = s_falls.find(who);
    if (why) {
        const bool goesOn = old != s_falls.end() && old->second.why == why;
        Fall& f = s_falls[who];
        if (!goesOn) { f = Fall{}; f.cls = cls; f.why = why; f.x = number(who + PLACE); f.y = number(who + PLACE + 4); }
        f.walk = s_walk;
        if (why != FALLS) follow(who, f, state, dt);
    } else if (old != s_falls.end()) s_falls.erase(old);
    const float weight = number(who + WEIGHT);
    if (state || weight == kWeight || weighed == s_minute) return;
    const int32_t now = (int32_t)word(kClock + 4);
    if ((int32_t)word(who + STUN_UNTIL) > now || (int32_t)word(who + LIFT_UNTIL) > now) return;
    weighed = s_minute;
    if (!s_count.weigh++) { s_count.weighName = nameOf(who); s_count.weighClass = cls; s_count.weight = weight; }
}
/* in every frame, only those who fall */
void followFalls(float dt)
{
    for (auto i = s_falls.begin(); i != s_falls.end();) {
        Fall& f = i->second;
        const uint32_t state = f.why == FALLS ? fallOf(i->first) : 0;
        if (f.why == FALLS && watchedFor(i->first, state) != FALLS) {                                       /* landed, or gone */
            if (s_mode >= 2)
                fprintf(stderr, "[fall] %08X class %d: over after %.2f s, phase now %d; %d looks, touches in %d, told in %d, too high in %d, rising in %d, all right in %d, no ground in %d; "
                                "at the last touch (look %d) %.3f cm over the ground, %.4g cm/s up against it\n",
                        i->first, f.cls, (double)f.seconds, state ? phaseOf(state) : -1, f.looks, f.touches, f.told, f.high, f.rising, f.fine, f.none, f.lastTouch, (double)f.lastOver, (double)f.lastUp);
            i = s_falls.erase(i);
            continue;
        }
        if (f.why == FALLS) follow(i->first, f, state, dt);
        ++i;
    }
}
/* bodies of the touch pass that still have the mark when it is over: none, if its list never was full */
int leftWaiting(int* all)
{
    int left = 0;
    *all = 0;
    for (uint32_t b = word(kTouchWorld + 0x11C); address(b) && *all < 30000; b = word(b + 0x88), ++*all) left += vm_read8(b + 0xB2) != 0;
    return left;
}

void person(uint32_t who, int cls, float dt, float hx, float hy)
{
    float x = number(who + PLACE), y = number(who + PLACE + 4), z = number(who + PLACE + 8);
    if (!std::isfinite(x + y + z) || hypotf(x - hx, y - hy) > kNear || vm_read8(who + HIDDEN) || word(who + PARENT)) { s_seen.erase(who); return; }
    const float own = z;
    float low[3];
    const bool isDead = number(who + HEALTH) <= 0;
    if (isDead && s_mode == 3) vm_write32(who + WEIGHT, 0);       /* a test: the dead weigh nothing, so some do hang in the air */
    if (isDead && lowestJoint(who, x, y, z, low)) { x = low[0]; y = low[1]; z = low[2]; }
    const Ground g = groundOf(who, z);
    Seen& s = s_seen[who];
    if (!s.walk) { s = Seen{ 0, x, y, z, 0, 0, false, false, false, isDead, x, y, z, 1e9f }; s_count.people++; }
    s.walk = s_walk;
    notice(who, cls, dt, s.weighed);
    /* a blow throws people up at 3 m/s, the hardest at 6: more than 12 is no blow. (Somebody who is put elsewhere goes much farther at once; one who dies is measured by another place from then on) */
    const float rise = (z - s.lz) / dt, away = hypotf(x - s.lx, y - s.ly) / dt;
    if (rise > 1200.0f && rise < 6000.0f && away < 4000.0f && s.wasDead == isDead && !s.flew) {
        s.flew = true;
        s_count.thrown++;
        if (s_lines++ < kMostLines)
            fprintf(stderr, "[port] somebody is thrown up at %.0f m/s: name %u, class %d, health %.0f, state %d, weight %.0f, %.0f m/s sideways; %d things under him, the nearest %.0f cm; from %.0f %.0f %.0f to %.0f %.0f %.0f, the hero %.0f m away, tick %u\n",
                    (double)rise / 100.0, nameOf(who), cls, (double)number(who + HEALTH), (int)word(who + STATE), (double)number(who + WEIGHT), (double)away / 100.0, g.many, g.many ? (double)g.under : -1.0,
                    (double)s.lx, (double)s.ly, (double)s.lz, (double)x, (double)y, (double)z, (double)hypotf(x - hx, y - hy) / 100.0, word(kClock + 4));
    }
    if (rise <= 0) s.flew = false;
    s.lx = x; s.ly = y; s.lz = z; s.wasDead = isDead;
    if (s_mode >= 2) fprintf(stderr, "[people] %08X class %d: %d under him, the nearest %.0f cm, at %.0f %.0f %.0f, his own place %.0f high, health %.0f, weight %.0f\n", who, cls, g.many, (double)(g.many ? g.under : -1), (double)x, (double)y, (double)z, (double)own, (double)number(who + HEALTH), (double)number(who + WEIGHT));
    if (g.many) s.ground = z - g.under;
    /* a dead one touches nothing in that list, wherever he lies: then the ground that he last stood on counts (the streets are flat enough for that) */
    const bool lies = isDead && !g.many && fabsf(z - s.ground) < kHigh;
    if ((g.many && g.under < kHigh) || lies || fabsf(z - s.z) > kStill) { s.x = x; s.y = y; s.z = z; s.held = 0; s.hangs = false; return; }
    s.held += dt;
    if (s.held > s_count.longest) s_count.longest = s.held;
    if (s.held < kLong || s.hangs) return;
    s.hangs = true;
    const bool dead = number(who + HEALTH) <= 0;
    if (!s.told) { s.told = true; s_count.hung++; s_count.dead += dead; }
    if (s_lines++ >= kMostLines) return;
    const int32_t now = (int32_t)word(kClock + 4), stun = (int32_t)word(who + STUN_UNTIL), lift = (int32_t)word(who + LIFT_UNTIL);
    fprintf(stderr, "[port] somebody hangs in the air for %.1f s: name %u, class %d, health %.0f, state %d, weight %.0f, made light for %.1f / %.1f s more; %d things under him, the nearest %.0f cm; went %.0f cm; at %.0f %.0f %.0f, the hero %.0f m away; phase of a fall %d (-1: not in that state)\n",
            (double)s.held, nameOf(who), cls, (double)number(who + HEALTH), (int)word(who + STATE), (double)number(who + WEIGHT),
            stun > now ? (double)(stun - now) / (double)kTicks : 0.0, lift > now ? (double)(lift - now) / (double)kTicks : 0.0,
            g.many, g.many ? (double)g.under : -1.0, (double)hypotf(x - s.x, y - s.y), (double)x, (double)y, (double)z, (double)hypotf(x - hx, y - hy) / 100.0, phaseOf(fallOf(who)));
}

/* the layers that wait for their animation to end: the mark is the highest bit of the flags at +0x10 */
void layers(uint32_t who, int cls)
{
    const uint32_t first = word(word(who + ANIMATION) + 0x618);
    int held = 0, all = 0;
    for (uint32_t l = first; address(l) && all < 24; l = word(l + 8), all++) held += word(l + 0x10) >> 31;
    if (held > s_count.held) s_count.held = held;
    static uint32_t s_who;
    static int s_most, s_told;
    if (who != s_who && held <= s_most) return;
    if (who != s_who) { s_who = who; s_most = 0; }
    const int from = s_mode >= 2 && cls == HERO ? 3 : 9;
    if (held < from || held <= s_most || s_told++ >= kMostLines) { if (held < from) s_most = 0; return; }
    s_most = held;
    char text[900];
    int n = 0;
    all = 0;
    for (uint32_t l = first; address(l) && all < 24 && n < (int)sizeof text - 60; l = word(l + 8), all++)
        n += snprintf(text + n, sizeof text - (size_t)n, "%s%s%u at %.2f of %.2f s, speed %.2f, channel %d", all ? "; " : "", word(l + 0x10) >> 31 ? "" : "(goes) ",
                      word(word(word(l + 4) + FORM) + 0xC), (double)number(l + 0x28), (double)number(l + 0x2C), (double)number(l + 0x38), (int)word(l + 0x14));
    fprintf(stderr, "[port] %d animations held by name %u, class %d, health %.0f, state %d: %s\n", held, nameOf(who), cls, (double)number(who + HEALTH), (int)word(who + STATE), text);
}

/* ---- somebody has no layer left ----
 * 25C88 (r3 somebody's animations, r4 what is to play) takes one of the 16 layers. When none is free it takes the weakest of those that go. When all
 * wait for their end there is none, and the game goes on with a layer at address 0: a broken pose, and on a PS3 a crash. Who and with what, and how
 * the 16 came about: the last ones that were taken there. The same for whoever comes close to it. */
struct Taken { uint32_t animations, ticks, name, player; };
constexpr uint32_t kTaken = 256;
Taken s_taken[kTaken];
constexpr int kClose = 11;
std::atomic<uint32_t> s_takes, s_none;
std::atomic<int> s_mostWait{ kClose - 1 };
ppu_hook_fn s_beforeTake;

void noLayerLeft(uint32_t animations, uint32_t plays, int waits)
{
    const uint32_t now = vm_read32(kClock + 4), player = word(plays + 0x1C), who = word(player + 0x1C);
    char what[48];
    if (waits < 0) snprintf(what, sizeof what, "no layer left for an animation"); else snprintf(what, sizeof what, "%d of 16 layers wait for their end", waits);
    fprintf(stderr, "[port] %s: name %u (class number %u at %08X, animations %08X%s), %.0f %.0f %.0f, wants %u for player %08X at %u; hidden %u, frozen %u:\n",
            what, nameOf(who), word(word(who + FORM)), who, animations, word(who + ANIMATION) == animations ? "" : ", not its own", (double)number(who + PLACE), (double)number(who + PLACE + 4), (double)number(who + PLACE + 8),
            nameOf(plays), player, now, word(who + HIDDEN), vm_read8(who + FROZEN));
    int n = 0;
    for (uint32_t l = word(animations + 0x618); address(l) && n < 24; l = word(l + 8), n++) {
        const uint32_t e = word(l + 4), p = word(e + 0x1C);
        fprintf(stderr, "[port]   %2d %s %u at %.2f of %.2f s, speed %.2f, channel %d, strength %.2f to %.2f from %d to %d; player %08X (form %u, state %d of %d, references %d)\n", n, word(l + 0x10) >> 31 ? "waits" : "goes ",
                nameOf(e), (double)number(l + 0x28), (double)number(l + 0x2C), (double)number(l + 0x38), (int)word(l + 0x14), (double)number(l + 0x20), (double)number(l + 0x24), (int)(word(l + 0x18) - now),
                (int)(word(l + 0x1C) - now), p, nameOf(p), (int)word(p + 0x74), (int)word(p + 0x70), (int)word(p + 4));
    }
    fprintf(stderr, "[port]   taken there before, ticks ago (1440 a second), name, player:");
    const uint32_t last = s_takes.load(std::memory_order_relaxed);
    for (uint32_t i = 0, told = 0; i < kTaken && told < 40; i++) {
        const Taken& t = s_taken[(last - 1 - i) % kTaken];
        if (t.animations == animations) { fprintf(stderr, " %u %u %08X;", now - t.ticks, t.name, t.player); told++; }
    }
    fprintf(stderr, "\n");
}

void takes(ppu_context* c, ppu_hook_body body)
{
    const uint32_t animations = (uint32_t)c->gpr[3], plays = (uint32_t)c->gpr[4];
    if (address(animations) && address(plays)) {
        int n = 0, waits = 0;
        for (uint32_t l = word(animations + 0x618); address(l) && n < 24; l = word(l + 8), n++) waits += word(l + 0x10) >> 31;
        if (!word(animations + 0x620) && waits == n) { if (s_none.fetch_add(1, std::memory_order_relaxed) < 4) noLayerLeft(animations, plays, -1); }
        else if (waits > s_mostWait.load(std::memory_order_relaxed)) { s_mostWait.store(waits, std::memory_order_relaxed); noLayerLeft(animations, plays, waits); }
        s_taken[s_takes.fetch_add(1, std::memory_order_relaxed) % kTaken] = { animations, vm_read32(kClock + 4), nameOf(plays), word(plays + 0x1C) };
    }
    if (s_beforeTake) s_beforeTake(c, body); else ppu_hook_call(c, body);
}

/* the part of the city somebody is over, as the game looks it up (12CA88; 64 bytes each at +0x100 of the parts, +0x18 the state) */
Part partUnder(ppu_context* c, uint32_t who)
{
    const ppu_context keep = *c;
    uint32_t at[4];
    for (uint32_t i = 0; i < 4; i++) at[i] = __builtin_bswap32(word(who + PLACE + 4 * i));
    memcpy(&c->vr[2], at, sizeof at);
    c->gpr[2] = GAME_TOC;
    c->gpr[3] = kParts;
    c->gpr[7] = 1;                                              /* any part, loaded or not */
    ps3_indirect_call_to(c, EA(0x0012CA88));
    Part p = { (int)c->gpr[3], -1 };
    *c = keep;
    if (p.number >= 0 && p.number < (int)word(kParts + 0x104)) p.state = (int)word(word(kParts + 0x100) + 64 * (uint32_t)p.number + 0x18);
    return p;
}

/* ---- the hero goes down ---------------------------------------------------------------------------------------- */

/* The touch world and a body in it (natives/main/touch_pairs.cpp): the box is {least, greatest} at +0 and +16 */
enum : uint32_t { AXES = 0xDC, BODIES = 0x11C, NEXT_BODY = 0x88, OWNER = 0xA8, PAIRS = 0xAC, ENDS = 0x70, SURFACES = 0x80, NEXT_SURFACE = 0x94, SHAPE = 0xA0 };
constexpr float kFalls = 300.0f, kLookEvery = 0.05f;              /* cm/s; s */
constexpr int kMostDowns = 30, kPassed = 6;

struct Passed { uint32_t body, name, cls; int looks, paired, touched; float bottom, top; bool through; };
struct {
    bool goes;
    float seconds, look, worst, x, y, z;                         /* where it began */
    float wasX, wasY, wasZ;                                      /* a frame ago */
    int lines, times, n;
    bool below;
    Passed by[kPassed];
} s_down;
struct { uint32_t falls, through; float longest; } s_downs;      /* of this minute */
float s_lowest = 1e9f;                                           /* the lowest ground he ever stood on */
int s_downLines;

/* the pair of two bodies, or 0; all: how many the first one has */
uint32_t pairOf(uint32_t own, uint32_t other, int* all)
{
    uint32_t found = 0;
    int n = 0;
    for (uint32_t p = word(own + PAIRS); address(p) && n < 512; p = word(p), n++) if (word(p + 8) == other) found = word(p + 4);
    if (all) *all = n;
    return found;
}
bool standable(uint32_t body)
{
    uint32_t s = word(body + SURFACES);
    for (int n = 0; address(s) && n < 64; n++, s = word(s + NEXT_SURFACE)) if (word(word(s + SHAPE) + 0x60) & 1) return true;
    return false;
}
/* twenty times a second while he falls: the things of up to a bus' size that he is at, over or in. Is there a pair, does it touch, and is he through? */
bool passes(uint32_t who, float x, float y, float z)
{
    const uint32_t own = word(who + TOUCHES);
    bool through = false;
    int n = 0;
    for (uint32_t b = word(kTouchWorld + BODIES); address(b) && n < 30000; b = word(b + NEXT_BODY), n++) {
        const float top = number(b + 24), bottom = number(b + 8), high = top - bottom;
        if (!(z < top + 200.0f && z > bottom - 250.0f && high > 40.0f && high < 400.0f)) continue;
        const float x0 = number(b), x1 = number(b + 16), y0 = number(b + 4), y1 = number(b + 20), wide = x1 - x0, deep = y1 - y0;
        /* its middle: beside something that stands at an angle he is in its box, too */
        if (!(wide > 100.0f && wide < 1500.0f && deep > 100.0f && deep < 1500.0f && fabsf(x - (x0 + x1) * 0.5f) < wide * 0.3f && fabsf(y - (y0 + y1) * 0.5f) < deep * 0.3f)) continue;
        Passed* p = nullptr;
        for (int k = 0; k < s_down.n && !p; k++) if (s_down.by[k].body == b) p = &s_down.by[k];
        if (!p) {
            const uint32_t thing = word(b + OWNER), cls = word(word(thing + FORM));
            if (b == own || s_down.n >= kPassed || !address(thing) || (cls >= FIRST_BODY && cls <= LAST_BODY) || vm_read8(thing + HIDDEN) || word(thing + PARENT) == who || !standable(b)) continue;
            p = &s_down.by[s_down.n++];
            *p = Passed{ b, nameOf(thing), cls, 0, 0, 0, bottom, top, false };
        }
        p->bottom = bottom; p->top = top;
        if (z < top) {                                           /* his feet are in it: from here on there has to be a pair */
            const uint32_t pair = pairOf(own, b, nullptr);
            p->looks++; p->paired += pair != 0; p->touched += word(pair) != 0;
        }
        /* the fall began over it, and now he is deep in its middle */
        if (s_down.z > top - 50.0f && !p->through && z < top - (high * 0.6f > 70.0f ? high * 0.6f : 70.0f)) p->through = through = true;
    }
    return through;
}
/* how many ends are less than the one before them, and how many there are */
int outOfOrder(int* all)
{
    int bad = 0;
    *all = 0;
    for (uint32_t axis = 0; axis < 3; axis++) {
        const uint32_t ends = word(kTouchWorld + AXES + 16 * axis), n = word(kTouchWorld + AXES + 16 * axis + 4);
        if (!address(ends) || n > 60000) continue;
        for (uint32_t k = 1; k < n; k++) bad += number(ends + 12 * k + 4) < number(ends + 12 * k - 8);
        *all += (int)n;
    }
    return bad;
}
/* how many of a body's six ends are not where it says, or not as its box is */
int wrongEnds(uint32_t body)
{
    int wrong = 0;
    for (uint32_t axis = 0; axis < 3; axis++)
        for (uint32_t e = 0; e < 2; e++) {
            const uint32_t place = vm_read16(body + ENDS + 2 * (2 * axis + e)), ends = word(kTouchWorld + AXES + 16 * axis), at = ends + 12 * place;
            wrong += !address(ends) || place >= word(kTouchWorld + AXES + 16 * axis + 4) || word(at + 8) != body || vm_read8(at) != e || word(at + 4) != word(body + 16 * e + 4 * axis);
        }
    return wrong;
}
/* the second line: what the game knows about him, about what he stood on last, and about what he passed */
void howDown(ppu_context* c, uint32_t who)
{
    const float x = number(who + PLACE), y = number(who + PLACE + 4), z = number(who + PLACE + 8);
    const uint32_t own = word(who + TOUCHES), thing = s_hero.entry[0];
    char his[200] = "he has no body in the touch world", stood[420] = "never stood on anything", by[640] = "nothing";
    int pairs = 0, all = 0, n = 0;
    if (address(own)) {
        pairOf(own, 0, &pairs);
        snprintf(his, sizeof his, "his box %.0f %.0f %.0f to %.0f %.0f %.0f, %d of its 6 ends wrong, %d pairs, waits for the pass %d", (double)number(own), (double)number(own + 4), (double)number(own + 8),
                 (double)number(own + 16), (double)number(own + 20), (double)number(own + 24), wrongEnds(own), pairs, vm_read8(own + 0xB2));
    }
    if (address(thing)) {
        const uint32_t body = word(thing + TOUCHES);
        const bool there = nameOf(thing) == s_hero.name && word(word(thing + FORM)) == s_hero.cls, known = there && address(body) && word(body + OWNER) == thing;
        int m = snprintf(stood, sizeof stood, "stood %.1f s ago at %.0f %.0f %.0f on %08X (name %u, class %u, surface %08X), over part %d in state %d then", (double)s_hero.since, (double)s_hero.x, (double)s_hero.y,
                         (double)s_hero.ground, thing, s_hero.name, s_hero.cls, s_hero.entry[2], s_hero.part.number, s_hero.part.state);
        const Part& p = s_hero.part;
        if (p.number >= 0 && p.number < (int)word(kParts + 0x104)) m += snprintf(stood + m, sizeof stood - (size_t)m, ", %d now", (int)word(word(kParts + 0x100) + 64 * (uint32_t)p.number + 0x18));
        if (!there) snprintf(stood + m, sizeof stood - (size_t)m, "; that thing is GONE");
        else if (!known) snprintf(stood + m, sizeof stood - (size_t)m, "; that thing has NO body in the touch world");
        else {
            const uint32_t pair = address(own) ? pairOf(own, body, nullptr) : 0;
            snprintf(stood + m, sizeof stood - (size_t)m, "; its box %.0f %.0f %.0f to %.0f %.0f %.0f, %d of its ends wrong, hidden %d, a pair with him %d, touching %d", (double)number(body), (double)number(body + 4),
                     (double)number(body + 8), (double)number(body + 16), (double)number(body + 20), (double)number(body + 24), wrongEnds(body), vm_read8(thing + HIDDEN), pair != 0, word(pair) != 0);
        }
    }
    for (int k = 0; s_down.goes && k < s_down.n && n < (int)sizeof by - 130; k++) {
        const Passed& p = s_down.by[k];
        n += snprintf(by + n, sizeof by - (size_t)n, "%sname %u, class %u, %.0f to %.0f high%s: in it %d looks, a pair in %d, touching in %d", k ? "; " : "", p.name, p.cls, (double)p.bottom, (double)p.top,
                      p.through ? " (THROUGH)" : "", p.looks, p.paired, p.touched);
    }
    const Part under = partUnder(c, who);
    const int bad = outOfOrder(&all);
    int bodies;
    const int waiting = leftWaiting(&bodies);
    fprintf(stderr, "[port]   his fall: over part %d in state %d (2: loaded) at %.0f %.0f %.0f, %d grounds in his list, frozen %d, let go %d, phase of a fall %d; %s; %s; things he passed: %s; "
                    "the touch world: %d bodies, %d left waiting, %d of %d ends out of order; frames of %.1f ms, the longest %.1f; tick %u\n",
            under.number, under.state, (double)x, (double)y, (double)z, (int)word(who + CONTACTS + 4), vm_read8(who + FROZEN), vm_read8(who + LET_GO), phaseOf(fallOf(who)), stood, his, by,
            bodies, waiting, bad, all, (double)(s_frameLength * 1000.0f), (double)(s_down.worst * 1000.0f), word(kClock + 4));
}

/* in every frame */
void heroDown(ppu_context* c, uint32_t who, float dt)
{
    const float x = number(who + PLACE), y = number(who + PLACE + 4), z = number(who + PLACE + 8);
    const float down = (s_down.wasZ - z) / dt, side = hypotf(x - s_down.wasX, y - s_down.wasY) / dt;
    s_down.wasX = x; s_down.wasY = y; s_down.wasZ = z;
    if (!std::isfinite(x + y + z)) { s_down.goes = false; return; }
    const Ground g = groundOf(who, z);
    const bool stands = g.many && g.under < kHigh, put = fabsf(down) > 12000.0f || side > 12000.0f;
    if (stands || put || down < kFalls || word(who + PARENT)) {
        if (s_down.goes && s_down.lines && s_downLines++ < kMostDowns)
            fprintf(stderr, "[port] the hero's fall is over after %.1f s and %.0f m: %s (name %u, class %u), now at %.0f %.0f %.0f, %.0f cm/s down, health %.0f, frozen %d\n", (double)s_down.seconds, (double)(s_down.z - z) / 100.0,
                    put ? "he was put elsewhere" : stands ? "he stands on something" : word(who + PARENT) ? "he holds on to something" : "he is slower", stands ? nameOf(word(word(who + CONTACTS))) : 0u,
                    stands ? word(word(word(word(who + CONTACTS)) + FORM)) : 0u, (double)x, (double)y, (double)z, (double)down, (double)number(who + HEALTH), vm_read8(who + FROZEN));
        s_down.goes = false;
        return;
    }
    if (!s_down.goes) {
        s_down.goes = true;
        s_down.seconds = s_down.look = s_down.worst = 0;
        s_down.x = x; s_down.y = y; s_down.z = z;
        s_down.lines = s_down.times = s_down.n = 0;
        s_down.below = false;
    }
    s_down.seconds += dt;
    s_down.look += dt;
    if (dt > s_down.worst) s_down.worst = dt;
    if (s_down.seconds > s_downs.longest) s_downs.longest = s_down.seconds;
    bool through = false;
    if (s_down.look >= kLookEvery) { s_down.look = 0; through = passes(who, x, y, z); }
    const bool below = !s_down.below && z < s_lowest - 1000.0f && s_lowest < 1e8f, still = s_down.times < 2 && s_down.seconds >= (s_down.times ? 10.0f : 3.0f);
    if (still && !s_down.times++) s_downs.falls++;
    if (below) s_down.below = true;
    if (through) s_downs.through++;
    if (!(through || below || still) || s_downLines >= kMostDowns) return;
    s_downLines++;
    s_down.lines++;
    fprintf(stderr, "[port] the hero %s: for %.1f s now, %.0f m down, %.0f cm/s, from %.0f %.0f %.0f\n", through ? "went down THROUGH a thing" : below ? "is ten metres under the lowest ground he ever stood on" : "falls and falls",
            (double)s_down.seconds, (double)(s_down.z - z) / 100.0, (double)down, (double)s_down.x, (double)s_down.y, (double)s_down.z);
    howDown(c, who);
}

void hero(ppu_context* c, uint32_t who, float dt)
{
    const float x = number(who + PLACE), y = number(who + PLACE + 4), z = number(who + PLACE + 8);
    if (!std::isfinite(x + y + z)) { s_hero.stood = false; return; }
    const Ground g = groundOf(who, z);
    const bool stands = g.many && g.under < kHigh && g.under > -kHigh;
    const float side = hypotf(x - s_hero.x, y - s_hero.y);
    s_hero.since += dt;
    const bool under = z < s_hero.ground - 300.0f, up = z > s_hero.was + 900.0f;       /* (up: nothing in the game goes 36 m a second upwards) */
    if (s_hero.stood && !word(who + PARENT) && side < 250.0f && s_hero.since < 1.6f && (under || up)) {
        if (under) s_count.through++; else s_count.up++;
        const Part part = partUnder(c, who);
        if (s_lines++ < kMostLines) {
            fprintf(stderr, "[port] the hero %s: from %.0f %.0f %.0f to %.0f %.0f %.0f in %.2f s. He stood on thing %08X (name %u, class %u), surface %08X; now %d things under him, the nearest %.0f cm; frozen %d, over part %d of the city, state %d\n",
                    under ? "is under what he stood on" : "is suddenly high up", (double)s_hero.x, (double)s_hero.y, (double)s_hero.z, (double)x, (double)y, (double)z, (double)s_hero.since,
                    s_hero.entry[0], address(s_hero.entry[0]) ? nameOf(s_hero.entry[0]) : 0u, word(word(s_hero.entry[0] + FORM)), s_hero.entry[2], g.many, g.many ? (double)g.under : -1.0,
                    vm_read8(who + FROZEN), part.number, part.state);
            howDown(c, who);
        }
        s_hero.stood = false;
    }
    s_hero.was = z;
    if (!stands) return;
    const uint32_t entry = word(who + CONTACTS);
    s_hero.stood = true;
    s_hero.x = x; s_hero.y = y; s_hero.z = z;
    s_hero.since = 0;
    s_hero.ground = number(entry + 0x18);
    for (uint32_t i = 0; i < 4; i++) s_hero.entry[i] = word(entry + 4 * i);
    s_hero.name = nameOf(s_hero.entry[0]);
    s_hero.cls = word(word(s_hero.entry[0] + FORM));
    s_hero.part = partUnder(c, who);
    if (s_hero.ground < s_lowest) s_lowest = s_hero.ground;
}

void look(ppu_context* c, ppu_hook_body body)
{
    if (s_before) s_before(c, body); else ppu_hook_call(c, body);
    static uint32_t s_last, s_told, s_frame, s_frames, s_hisWeight;
    const uint32_t ticks = vm_read32(kClock + 4), him = word(kLists + 8 * HERO);
    const float frame = (float)(int32_t)(ticks - s_frame) / kTicks;
    s_frame = ticks;
    s_frames += frame > 0;
    if (frame > 0 && frame < 0.75f && address(him) && !vm_read32(kChanges)) heroDown(c, him, frame); else if (frame) s_down.goes = false;
    if (!s_falls.empty() && frame > 0 && frame < 0.75f && address(him) && !vm_read32(kChanges)) followFalls(frame);
    const float dt = (float)(int32_t)(ticks - s_last) / kTicks;
    if (dt >= 0 && dt < 0.25f) return;
    s_last = ticks;
    if (!address(him) || vm_read32(kChanges) || !(dt > 0 && dt < 0.75f)) { s_seen.clear(); s_falls.clear(); s_hero.stood = false; s_frames = 0; return; }
    s_walk++;
    s_frameLength = dt / (float)(s_frames ? s_frames : 1);
    s_frames = 0;
    hero(c, him, dt);
    if (!word(him + PARENT)) notice(him, HERO, dt, s_hisWeight);
    layers(him, HERO);
    const float hx = number(him + PLACE), hy = number(him + PLACE + 4);
    for (int cls = FIRST_BODY; cls <= LAST_BODY; cls++) {
        uint32_t who = cls == HERO ? 0 : word(kLists + 8 * (uint32_t)cls);
        for (int n = 0; address(who) && n < 2000; n++, who = word(who + NEXT)) { person(who, cls, dt, hx, hy); layers(who, cls); }
    }
    for (auto i = s_seen.begin(); i != s_seen.end();) i = i->second.walk == s_walk ? std::next(i) : s_seen.erase(i);
    for (auto i = s_falls.begin(); i != s_falls.end();) i = i->second.walk == s_walk ? std::next(i) : s_falls.erase(i);
    if (ticks - s_told < 60u * (uint32_t)kTicks) return;
    s_told = ticks;
    static bool s_said;
    int bodies;
    const int waiting = leftWaiting(&bodies);
    if (s_count.hung | s_count.through | s_count.up | s_count.thrown | s_count.fell | s_count.frozen | s_count.weigh | s_downs.falls | s_downs.through | (uint32_t)waiting || s_count.fall > 0 || !s_said) {
        s_said = s_count.people != 0;
        fprintf(stderr, "[port] people near him in the last minute: %u, %u of them hung in the air (%u dead ones), the longest %.1f s, %u were thrown up too hard; the hero fell through something %u times, went down through a thing's box %u times, fell for more than 3 s %u times (the longest %.1f s), was thrown up %u times; at most %d animations held by one; "
                        "%u were falling for more than 3 s, the longest %.1f s; %u frozen for more than 3 s; %u weigh something else than -1500 (the first: name %u, class %d, weight %.0f); %d of %d bodies left waiting by the touch pass\n",
                s_count.people, s_count.hung, s_count.dead, (double)s_count.longest, s_count.thrown, s_count.through, s_downs.through, s_downs.falls, (double)s_downs.longest, s_count.up, s_count.held,
                s_count.fell, (double)s_count.fall, s_count.frozen, s_count.weigh, s_count.weighName, s_count.weighClass, (double)s_count.weight, waiting, bodies);
    }
    s_count = {};
    s_downs = {};
    s_minute++;
}

}   /* namespace */

void people_watch_init(void)
{
    const char* e = getenv("PS3_PEOPLE_WATCH");
    s_mode = e && *e ? atoi(e) : 1;
    if (!s_mode || !ppu_hook_exists(kStep)) return;
    s_before = ppu_hook_get(kStep);
    ppu_hook_set(kStep, look);
    const uint32_t take = EA(0x00025C88);
    if (ppu_hook_exists(take)) { s_beforeTake = ppu_hook_get(take); ppu_hook_set(take, takes); }
}

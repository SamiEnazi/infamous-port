/*
 * How see-through the HUD is (F2, Interface).
 *
 * The game has this itself: 0x0031BBC8 gives each piece of the HUD its share of light, and for the pieces that the game's data marks for it
 * (+0x2B8 of an object) that begins with one of the three numbers at 0x00569280, 1.0, 0.6 and 0.25, picked by an option of the game's own
 * menu (+0x10C of the state that the saves hold). The player's percentage goes into those three numbers, so it holds for exactly the
 * pieces that the game's option holds for, comes on top of that option, and no save learns of it.
 *
 * Three parts have a percentage of their own on top of that: karma's ring with the rank's name, the energy (the ball in the ring and the line)
 * and the small map. Which piece belongs to which only the drawing knows (natives/main/hud_places.h, share); here is written how much of each
 * is taken away, 0 to 1, into three words between the program's segments. All 0: nothing is another way than without them.
 *
 *   PS3_HUD_OPACITY=100     percent, 0 to 100, at any time
 *   PS3_HUD_KARMA_OPACITY, PS3_HUD_ENERGY_OPACITY, PS3_HUD_MAP_OPACITY    the same for one part
 */
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps3emu/ps3_edition.h"
#include "ps3emu/ps3_settings.h"
#include "ppu_recomp.h"

namespace {

const uint32_t kShares = EA(0x00569280);
const float kGame[3] = { 1.0f, 0.6f, 0.25f };
const uint32_t kTaken = EA(0x0071FF60);         /* nobody's: natives/main/hud_places.h */
int s_percent = 100;

uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

int percent_of(const char* value)
{
    const double d = value && *value ? atof(value) : 100.0;
    return !(d >= 0.0) || d > 100.0 ? 100 : (int)lround(d);
}
template <uint32_t PART> int apply_part(const char* value)
{
    vm_write32(kTaken + 4u * PART, bits((float)(100 - percent_of(value)) / 100.0f));
    return 1;
}
int apply(const char* value)
{
    const int percent = percent_of(value);
    if (percent == s_percent) return 1;
    s_percent = percent;
    for (int i = 0; i < 3; i++) vm_write32(kShares + 4u * (uint32_t)i, bits(kGame[i] * (float)percent / 100.0f));
    fprintf(stderr, "[hud] opacity %d%% (PS3_HUD_OPACITY)\n", percent);
    return 1;
}

}   /* namespace */

/* the program is in memory and has not run yet */
void hud_opacity_init(void)
{
    for (int i = 0; i < 3; i++)
        if (vm_read32(kShares + 4u * (uint32_t)i) != bits(kGame[i])) { fprintf(stderr, "[hud] not the numbers this was written for: no opacity setting\n"); return; }
    apply(getenv("PS3_HUD_OPACITY"));
    ps3_setting_register("PS3_HUD_OPACITY", apply);
    if (vm_read32(kTaken) | vm_read32(kTaken + 4) | vm_read32(kTaken + 8)) { fprintf(stderr, "[hud] not the program this was written for: one opacity for all\n"); return; }
    static const struct { const char* name; int (*apply)(const char*); } part[] = {
        { "PS3_HUD_KARMA_OPACITY", apply_part<0> }, { "PS3_HUD_ENERGY_OPACITY", apply_part<1> }, { "PS3_HUD_MAP_OPACITY", apply_part<2> } };
    for (const auto& p : part) { p.apply(getenv(p.name)); ps3_setting_register(p.name, p.apply); }
}

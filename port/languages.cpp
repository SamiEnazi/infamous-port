/*
 * The text languages that a copy has and does not offer.
 *
 * The disc holds the texts of all twelve languages (lang_*.xpp in the first archive, the films' subtitles in movies/subtitles), and the
 * program a list of seven title IDs with the languages each may be shown in: the game asks the console for its language and takes the
 * first of its list when that is not in it. What a disc really has is looked up in its folders (onDisc).
 *
 * Only when the player's language is such a one, the title's entry is pointed at the list of another title that has it. With any other
 * choice nothing of the game's is changed. The voices are files of their own, English where a copy has no others.
 *
 *   PS3_PC_LANGUAGES=0   only what the copy offers
 */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

#include "ps3emu/ps3_edition.h"
#include "ppu_recomp.h"

extern "C" int ps3_sysutil_language(void);                      /* cellSysutil.c: the number the game will be told */
extern "C" void vk_overlay_add_language(const char* name);      /* vk_overlay.cpp: one more for the menu's "Game language" */

namespace {

/* seven addresses of title IDs (two bytes a letter); for each of them how many languages, and where the numbers are */
const uint32_t kTitles = EA(0x007208A0), kLists = EA(0x00720868);
constexpr uint32_t TITLES = 7, MOST = 18;

/* the console's numbers, the name of the subtitles' folder, the menu's name (vk_overlay.cpp, kLang) */
struct Language { uint32_t id; const char* folder; const char* menu; };
constexpr Language kAll[] = { { 2, "french", "french" }, { 3, "spanish", "spanish" }, { 4, "german", "german" }, { 5, "italian", "italian" }, { 6, "dutch", "dutch" },
                              { 7, "portuguese", "portuguese" }, { 8, "russian", "russian" }, { 9, "korean", "korean" }, { 11, "chinese", "chinese_s" }, { 16, "polish", "polish" } };

bool address(uint32_t a) { return a >= 0x10000u && a < 0x02000000u; }
uint32_t many(uint32_t title) { return vm_read32(kLists + 8 * title); }
bool offers(uint32_t title, uint32_t id)
{
    const uint32_t list = vm_read32(kLists + 8 * title + 4);
    for (uint32_t i = 0; i < many(title); i++) if (vm_read32(list + 4 * i) == id) return true;
    return false;
}
bool isTitle(uint32_t title, const char* id)
{
    const uint32_t at = vm_read32(kTitles + 4 * title);
    for (uint32_t i = 0; i < 9; i++) if (vm_read8(at + 2 * i) || vm_read8(at + 2 * i + 1) != (uint8_t)id[i] || !id[i]) return false;
    return true;
}
bool onDisc(const char* root, const char* folder)
{
    std::error_code no;
    for (const char* way : { "/PS3_GAME/USRDIR", "", "/USRDIR" })
        if (std::filesystem::is_directory(std::filesystem::path((const char8_t*)(std::string(root) + way + "/movies/subtitles/" + folder).c_str()), no)) return true;
    return false;
}

}   /* namespace */

void languages_init(const char* title_id, const char* root)
{
    const char* off = getenv("PS3_PC_LANGUAGES");
    if (off && *off == '0') return;
    uint32_t mine = 0;                                          /* (the game: a title that is none of the seven is the first) */
    for (uint32_t t = 0; t < TITLES; t++) {
        if (!address(vm_read32(kTitles + 4 * t)) || !address(vm_read32(kLists + 8 * t + 4)) || !many(t) || many(t) > MOST) {
            fprintf(stderr, "[languages] the program's list is not where it should be: only what the copy offers\n");
            return;
        }
        if (title_id && isTitle(t, title_id)) mine = t;
    }
    const uint32_t wanted = (uint32_t)ps3_sysutil_language();
    std::string more;
    const Language* taken = nullptr;
    for (const Language& l : kAll) {
        if (offers(mine, l.id) || !onDisc(root, l.folder)) continue;
        vk_overlay_add_language(l.menu);
        more += (more.empty() ? "" : ", ") + std::string(l.menu);
        if (l.id == wanted) taken = &l;
    }
    if (!more.empty()) fprintf(stderr, "[languages] on this copy, too, as text: %s\n", more.c_str());
    if (!taken) return;
    /* The game knows the console's numbers up to 15 (0x89818); for those above, Polish, it takes the first of the list */
    uint32_t from = TITLES;
    for (uint32_t t = 0; t < TITLES; t++) {
        if (!offers(t, taken->id) || (taken->id > 15 && vm_read32(vm_read32(kLists + 8 * t + 4)) != taken->id)) continue;
        if (from == TITLES || many(t) > many(from)) from = t;
    }
    if (from == TITLES) return;
    const uint32_t count = many(from), list = vm_read32(kLists + 8 * from + 4);
    vm_write32(kLists + 8 * mine, count);
    vm_write32(kLists + 8 * mine + 4, list);
    fprintf(stderr, "[languages] the text is %s: this copy has it and does not offer it\n", taken->menu);
}

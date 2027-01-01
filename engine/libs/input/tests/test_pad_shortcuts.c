/* Windows' shortcuts for sticky, toggle and filter keys (../pad_shortcuts.h): off while the game is in front, and exactly as they were afterwards, also
 * when the focus comes and goes many times, at the end and after a crash; and who uses one of these helps keeps it. A made-up Windows answers, so
 * nothing of this PC is changed; the real one is only asked whether it takes what it has said itself.
 *   clang -std=gnu17 engine/libs/input/tests/test_pad_shortcuts.c -luser32 -o t.exe && t.exe */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static STICKYKEYS s_s = { sizeof(STICKYKEYS) };
static TOGGLEKEYS s_t = { sizeof(TOGGLEKEYS) };
static FILTERKEYS s_f = { sizeof(FILTERKEYS) };
static int s_sets, s_bad, s_deaf;
static void want(const char* what, int ok) { if (!ok) { s_bad++; printf("BAD  %s\n", what); } }
static BOOL fake(UINT what, UINT size, void* p, UINT keep)
{
    want("nothing goes into the player's settings", !keep);
#define ONE(get, set, v) \
    if (what == get || what == set) { \
        want("the size", size == sizeof v && *(UINT*)p == sizeof v); \
        if (s_deaf) return FALSE; \
        if (what == get) memcpy(p, &v, sizeof v); else { memcpy(&v, p, sizeof v); s_sets++; } \
        return TRUE; }
    ONE(SPI_GETSTICKYKEYS, SPI_SETSTICKYKEYS, s_s) ONE(SPI_GETTOGGLEKEYS, SPI_SETTOGGLEKEYS, s_t) ONE(SPI_GETFILTERKEYS, SPI_SETFILTERKEYS, s_f)
    want("nothing else is asked", 0);
    return FALSE;
}
#undef SystemParametersInfoW
#define SystemParametersInfoW(what, size, p, keep) fake(what, size, p, keep)
#include "../pad_shortcuts.h"
#undef SystemParametersInfoW

static void round_of(const char* name, DWORD s, DWORD t, DWORD f, DWORD s1, DWORD t1, DWORD f1)
{
    s_s.dwFlags = s; s_t.dwFlags = t; s_f.dwFlags = f; s_f.iWaitMSec = 1000;
    for (int i = 0; i < 4; i++) {
        s_sets = 0;
        pad_shortcuts_focus(1); pad_shortcuts_focus(1);
        if (s_s.dwFlags != s1 || s_t.dwFlags != t1 || s_f.dwFlags != f1) { s_bad++; printf("BAD  %s: in front %lX %lX %lX\n", name, s_s.dwFlags, s_t.dwFlags, s_f.dwFlags); }
        const int in = s_sets;
        if (i == 2) { EXCEPTION_RECORD r = { EXCEPTION_ACCESS_VIOLATION }; EXCEPTION_POINTERS e = { &r, NULL }; s_shortcuts.before = NULL; want("a crash goes on", pad_shortcuts_crashed(&e) == EXCEPTION_CONTINUE_SEARCH); }
        else if (i == 3) pad_shortcuts_back();
        pad_shortcuts_focus(0); pad_shortcuts_focus(0);
        if (s_s.dwFlags != s || s_t.dwFlags != t || s_f.dwFlags != f || s_f.iWaitMSec != 1000) { s_bad++; printf("BAD  %s: afterwards %lX %lX %lX\n", name, s_s.dwFlags, s_t.dwFlags, s_f.dwFlags); }
        want("each that was switched off is put back once, and no other is touched", s_sets == 2 * in);
    }
}
int main(void)
{
    /* as Windows comes: all three can be called by their keys, and ask first */
    round_of("as Windows comes", 0x1FE, 0x3E, 0x7E, 0x1F2, 0x32, 0x72);
    round_of("all off already", 0x1FA, 0x3A, 0x7A, 0x1FA, 0x3A, 0x7A);
    round_of("sticky keys in use", 0x1FF, 0x3E, 0x7E, 0x1FF, 0x32, 0x72);
    round_of("all in use", 0x1FF, 0x3F, 0x7F, 0x1FF, 0x3F, 0x7F);
    s_deaf = 1; s_sets = 0; pad_shortcuts_focus(1); pad_shortcuts_focus(0); want("a Windows that does not answer is left alone", !s_sets); s_deaf = 0;

    STICKYKEYS a = { sizeof a }, b = { sizeof b };
    want("the real one answers", SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof a, &a, 0));
    want("and takes its own answer back", SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof a, &a, 0) && SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof b, &b, 0) && a.dwFlags == b.dwFlags);
    printf("test_pad_shortcuts: %s\n", s_bad ? "BAD" : "ok");
    return s_bad != 0;
}

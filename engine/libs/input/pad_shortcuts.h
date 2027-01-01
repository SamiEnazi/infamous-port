/* pad_shortcuts.h -- Windows' shortcuts for its accessibility keys, while the game is in front.
 *
 * Shift five times asks about Sticky Keys, the right Shift held for eight seconds about Filter Keys, Num Lock for five about Toggle Keys: a window
 * comes up over the game and takes the keyboard. Shift is a button of the game (Circle), and some of its fights want it hammered.
 * So the shortcuts are off while the game has the focus and as they were otherwise, as Microsoft advises games to do it. Who uses one of these
 * helps keeps it, with its shortcut: only what is off is not offered. Nothing is written to the player's settings, so that even a game that is killed leaves
 * nothing behind longer than until the next sign-in.
 * PS3_KEEP_SHORTCUTS=1: they stay as they are. Windows only; on the thread that watches the focus, and at the end. */
#ifndef PS3RECOMP_PAD_SHORTCUTS_H
#define PS3RECOMP_PAD_SHORTCUTS_H
#ifdef _WIN32

static struct { volatile LONG off; STICKYKEYS sticky; TOGGLEKEYS toggle; FILTERKEYS filter; LPTOP_LEVEL_EXCEPTION_FILTER before; int armed; } s_shortcuts;

#define PAD_SHORTCUT(get, set, member, on, hot, confirm) \
    { s_shortcuts.member.cbSize = sizeof s_shortcuts.member; \
      if (!SystemParametersInfoW(get, sizeof s_shortcuts.member, &s_shortcuts.member, 0)) s_shortcuts.member.cbSize = 0; \
      else if (!(s_shortcuts.member.dwFlags & (on)) && (s_shortcuts.member.dwFlags & (hot))) { \
          __typeof__(s_shortcuts.member) none = s_shortcuts.member; none.dwFlags &= ~(DWORD)((hot) | (confirm)); \
          SystemParametersInfoW(set, sizeof none, &none, 0); n++; } \
      else s_shortcuts.member.cbSize = 0; }                      /* not ours to put back */

static void pad_shortcuts_back(void)
{
    if (!InterlockedExchange(&s_shortcuts.off, 0)) return;
    if (s_shortcuts.sticky.cbSize) SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof s_shortcuts.sticky, &s_shortcuts.sticky, 0);
    if (s_shortcuts.toggle.cbSize) SystemParametersInfoW(SPI_SETTOGGLEKEYS, sizeof s_shortcuts.toggle, &s_shortcuts.toggle, 0);
    if (s_shortcuts.filter.cbSize) SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof s_shortcuts.filter, &s_shortcuts.filter, 0);
}
static LONG WINAPI pad_shortcuts_crashed(EXCEPTION_POINTERS* e)
{
    if (e && e->ExceptionRecord && e->ExceptionRecord->ExceptionCode != EXCEPTION_STACK_OVERFLOW) pad_shortcuts_back();
    return s_shortcuts.before ? s_shortcuts.before(e) : EXCEPTION_CONTINUE_SEARCH;      /* the crash goes on as it would have */
}
static void pad_shortcuts_focus(int focused)
{
    if (!focused) { pad_shortcuts_back(); return; }
    if (s_shortcuts.off) return;
    if (!s_shortcuts.armed) {
        const char* e = getenv("PS3_KEEP_SHORTCUTS");
        s_shortcuts.armed = e && *e && *e != '0' ? -1 : 1;
        if (s_shortcuts.armed > 0) { atexit(pad_shortcuts_back); s_shortcuts.before = SetUnhandledExceptionFilter(pad_shortcuts_crashed); }
    }
    if (s_shortcuts.armed < 0) return;
    int n = 0;
    PAD_SHORTCUT(SPI_GETSTICKYKEYS, SPI_SETSTICKYKEYS, sticky, SKF_STICKYKEYSON, SKF_HOTKEYACTIVE, SKF_CONFIRMHOTKEY)
    PAD_SHORTCUT(SPI_GETTOGGLEKEYS, SPI_SETTOGGLEKEYS, toggle, TKF_TOGGLEKEYSON, TKF_HOTKEYACTIVE, TKF_CONFIRMHOTKEY)
    PAD_SHORTCUT(SPI_GETFILTERKEYS, SPI_SETFILTERKEYS, filter, FKF_FILTERKEYSON, FKF_HOTKEYACTIVE, FKF_CONFIRMHOTKEY)
    InterlockedExchange(&s_shortcuts.off, 1);
    static int said;
    if (!said) { said = 1; fprintf(stderr, "[cellPad] Windows' shortcuts for sticky, toggle and filter keys are off while the game is in front (%d of 3 were on)\n", n); }
}
#undef PAD_SHORTCUT
#endif
#endif

/* No tap is lost between two looks of the game (../pad_taps.h): fingers that hammer a key, 4 to 14 times a second, with taps and gaps down to 8 ms,
 * and a game that looks 30 to 300 times a second and counts where the key was up at the last look and is down at this one.
 *   clang -std=gnu17 engine/libs/input/tests/test_pad_taps.c -o t.exe && t.exe */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../pad_taps.h"

static int s_bad;
static void want(const char* what, int is, int should) { if (is != should) { s_bad++; printf("BAD  %s: %d, wanted %d\n", what, is, should); } }

static volatile uint32_t live;
static PadTaps t;
static uint32_t look(void) { const uint32_t v = pad_taps_look(&live, &t); pad_taps_taken(&t); return v; }
static void key(int down) { pad_taps_set(&live, &t, 1u, down); }

/* -> presses the game counts; alone: with the key's state alone, as it was */
static int hammer(double rate, double down_ms, double up_ms, int taps, int alone)
{
    live = 0; memset(&t, 0, sizeof t);
    const double step = 1000.0 / rate;
    double look_at = step * 0.37; int n = 0; uint32_t was = 0;
    for (int i = 0; i < taps; i++)
        for (int down = 1; down >= 0; down--) {
            const double at = i * (down_ms + up_ms) + (down ? 0 : down_ms);
            for (; look_at < at; look_at += step) { const uint32_t v = alone ? live : look(); n += v & ~was & 1u; was = v; }
            key(down);
        }
    for (int i = 0; i < 4; i++) { const uint32_t v = alone ? live : look(); n += v & ~was & 1u; was = v; }
    want("the key is up in the end", (int)was, 0);
    return n;
}

int main(void)
{
    static const double rates[] = { 30, 60, 120, 144, 300 };
    int lost = 0;
    for (unsigned r = 0; r < 5; r++)
        for (int per_second = 4; per_second <= 14; per_second++)
            for (double down = 8; down < 1000.0 / per_second - 8; down += 7) {
                const double up = 1000.0 / per_second - down;
                const int n = hammer(rates[r], down, up, 40, 0);
                lost += 40 - hammer(rates[r], down, up, 40, 1);
                if (n != 40) { s_bad++; if (s_bad < 20) printf("BAD  %.0f looks a second, %d taps a second, %.0f ms down: %d of 40 counted\n", rates[r], per_second, down, n); }
            }
    printf("with the keys' state alone %d taps were lost in the same runs\n", lost);
    want("that is what this is for", lost > 0, 1);

    /* held: at once, and without a hole, also when the keyboard repeats it */
    live = 0; memset(&t, 0, sizeof t);
    want("nothing yet", (int)look(), 0);
    key(1); want("down at once", (int)look(), 1);
    for (int i = 0; i < 50; i++) { key(1); want("held", (int)look(), 1); }
    key(0); want("up at once", (int)look(), 0); want("and stays up", (int)look(), 0);
    /* asked more than once before the game takes a packet */
    key(1); key(0);
    want("a tap is there", (int)pad_taps_look(&live, &t), 1); want("still", (int)pad_taps_look(&live, &t), 1); want("for the game", (int)look(), 1); want("once", (int)look(), 0);
    want("and no more", (int)look(), 0);
    /* three taps between two looks are one, and nothing goes on afterwards */
    for (int i = 0; i < 3; i++) { key(1); key(0); }
    want("three at once", (int)look(), 1); want("are one", (int)look(), 0); want("only", (int)look(), 0);
    /* typed into the menu: not for the game. A key that is still held when it closes is held */
    key(1); key(0); pad_taps_drop(&live, &t); want("typed elsewhere", (int)look(), 0);
    key(1); pad_taps_drop(&live, &t); want("held from there", (int)look(), 1); key(0); want("until it comes up", (int)look(), 0);
    /* other keys of the word are left alone */
    pad_taps_set(&live, &t, 1u << 31, 1); key(1); key(0);
    want("another key beside a tap", (int)(look() == 0x80000001u), 1); want("and after it", (int)(look() == 0x80000000u), 1);
    printf("test_pad_taps: %s\n", s_bad ? "BAD" : "ok");
    return s_bad != 0;
}

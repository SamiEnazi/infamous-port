/* pad_taps.h -- no tap of a key is lost between two looks of the game.
 *
 * The game looks at its controller once a picture and counts a press where a button was up at the last look and is down at this one. A key's
 * state alone is not enough for that: a tap that begins and ends between two looks was never there, and a finger that comes up and goes down
 * again between two looks never let go. At 30 pictures a second that is every gap shorter than 33 ms, and who hammers a key makes such ones.
 *
 * So beside the state two notes are kept for each key: it went down, it came up, since the game last saw it do so. The game is shown each tap as
 * one look with the key down, and each gap as one look with the key up. What is held is shown at once and as long as it is held: no delay.
 * More than one tap between two looks count as one, as on a controller: nothing is stored up that would go on after the fingers stopped.
 *
 * One word of 32 keys each. pad_taps_set() on the thread where the keys arrive; the others where the game's controller is read. */
#ifndef PS3RECOMP_PAD_TAPS_H
#define PS3RECOMP_PAD_TAPS_H
#include <stdint.h>

typedef struct {
    volatile uint32_t down, up;           /* went down, came up, and the game has not been shown it */
    uint32_t shown, now;                  /* what the game's last packet said; what the next one says */
} PadTaps;

/* a key goes down or comes up. live: the word with the keys' state (a repeat of a held key changes nothing) */
static inline void pad_taps_set(volatile uint32_t* live, PadTaps* t, uint32_t bits, int down)
{
    if (down) {
        const uint32_t was = __atomic_fetch_or(live, bits, __ATOMIC_ACQ_REL);
        if (bits & ~was) __atomic_fetch_or(&t->down, bits & ~was, __ATOMIC_RELEASE);
    } else {
        const uint32_t was = __atomic_fetch_and(live, ~bits, __ATOMIC_ACQ_REL);
        if (bits & was) __atomic_fetch_or(&t->up, bits & was, __ATOMIC_RELEASE);
    }
}
/* the keys as the game is to see them. The same answer until a packet has gone out, however often it is asked */
static inline uint32_t pad_taps_look(const volatile uint32_t* live, PadTaps* t)
{
    const uint32_t is = __atomic_load_n(live, __ATOMIC_ACQUIRE), down = __atomic_load_n(&t->down, __ATOMIC_ACQUIRE), up = __atomic_load_n(&t->up, __ATOMIC_ACQUIRE);
    return t->now = (~t->shown & (is | down)) | (t->shown & is & ~up);
}
/* the game has taken a packet with what pad_taps_look() said last */
static inline void pad_taps_taken(PadTaps* t)
{
    const uint32_t rose = t->now & ~t->shown, fell = t->shown & ~t->now;
    if (rose) __atomic_fetch_and(&t->down, ~rose, __ATOMIC_ACQ_REL);
    if (fell) __atomic_fetch_and(&t->up, ~fell, __ATOMIC_ACQ_REL);
    t->shown = t->now;
}
/* the state has been written by other means (all keys up, or read afresh): what was noted is not true any more */
static inline void pad_taps_forget(PadTaps* t)
{
    __atomic_store_n(&t->down, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&t->up, 0u, __ATOMIC_RELEASE);
}
/* the keys are not the game's now (a menu, another window): what happens meanwhile is not for it */
static inline void pad_taps_drop(const volatile uint32_t* live, PadTaps* t)
{
    pad_taps_forget(t);
    t->shown = t->now = __atomic_load_n(live, __ATOMIC_ACQUIRE);
}
#endif

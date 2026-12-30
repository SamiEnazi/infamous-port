/* inf1_shadow_hold.h -- how long a far shadow map may be shown (inf1_shadowcache.c), by the clock and not by pictures: the shadows of
 * what moves far away move so many times a second at every frame rate, and a game that runs slower than that draws the map in
 * every picture, as ever. Plain arithmetic, tested by tests/test_shadow_hold.c. */
#ifndef INF1_SHADOW_HOLD_H
#define INF1_SHADOW_HOLD_H

typedef struct { double last, picture; int on, second; } hold_clock;    /* seconds: when the last picture was, how long one takes (smoothed); hold_worth, hold_second */

static inline void hold_tick(hold_clock* h, double now)
{
    const double d = now - h->last;
    h->last = now;
    if (!(d > 0.0) || d > 0.25) return;                 /* the first one, a load, a window that was moved */
    h->picture = h->picture > 0.0 ? h->picture + 0.125 * (d - h->picture) : d;
}
/* Is there a picture between two maps at all? hz: maps a second. From 1.7 pictures a map on, and until they are fewer than 1.58: a game near
 * the border does not go to and fro, and one that is held at 30 has its map in every picture with 20 maps a second, too */
static inline int hold_worth(hold_clock* h, double hz)
{
    const double maps = h->picture * hz;                /* in a picture */
    return h->on = maps > 0.0 && (h->on ? 1.58 : 1.7) * maps < 1.0;
}
/* A PC with few processors that does not get as far as hold_worth asks for: there every second picture shows the map of the one before, from
 * `from` pictures a second on and until they are 7 % fewer. The map is no older then than one of 30 a second gets at 144 pictures a second: one
 * picture, 20 to 29 ms. What gets less is how often it is made: half as often as the pictures, 17 to 25 times a second. from 0: never */
static inline int hold_second(hold_clock* h, double from)
{
    const double pictures = h->picture * from;
    return h->second = pictures > 0.0 && (h->second ? 0.93 : 1.0) * pictures < 1.0;
}
/* ... and this is when the next one is due (age: pictures since it was made, this one included). After a picture that took long it is, too */
static inline int hold_second_due(int age, double now, double drawn) { return age > 1 || !(now - drawn < 0.05); }
/* A map is due when the next picture would be nearer to its end than
 * this one: so one that comes a hair too early does not put it off by a whole picture */
static inline int hold_due(const hold_clock* h, double hz, double now, double drawn) { return !((now - drawn + 0.5 * h->picture) * hz < 1.0); }
/* pictures one map lasts for, its own included */
static inline int hold_pictures(const hold_clock* h, double hz)
{
    const double n = h->picture > 0.0 ? 1.0 / (hz * h->picture) + 0.5 : 1.0;
    return n < 1.0 ? 1 : n > 60.0 ? 60 : (int)n;
}
#endif

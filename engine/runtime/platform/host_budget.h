/* host_budget.h -- how much processor there is, from the counts Windows gives (host_place.c; tests/test_host_budget.c).
 * A small core (Intel's E) does about half of a big one's work: a laptop with 2 big and 8 small
 * ones is a six core PC, not one with ten. */
#ifndef PS3RECOMP_HOST_BUDGET_H
#define PS3RECOMP_HOST_BUDGET_H

/* fewer real cores than `below` (8: main, RSX and the jobs' threads, with the helpers): waits block, the picture's threads go first */
static inline int host_budget_scarce(int fast, int slow, int below) { return 2 * fast + slow < 2 * below; }

/* so few that a thread that asks in a loop takes the time from one that works: it sleeps soon instead. Up to 8 logical processors
 * (a quad core with two threads each); with small cores up to six big ones' worth, whose power a loop would also burn in a laptop */
static inline int host_budget_few(int logical, int fast, int slow) { return logical <= 8 || (slow > 0 && 2 * fast + slow <= 12); }

/* Linux: a few watts for the processor and the graphics card together, so that one more busy thread takes from all others. `watts`: what
 * the firmware lets the processor use for long (Intel says it), 0 = not known: then a battery decides */
static inline int host_budget_low_power(int handheld, int battery, int watts) { return handheld || (watts > 0 ? watts < 35 : battery); }

/* Linux: may the Vulkan recording have a thread of its own (vk_threaded_rec.h, vk_tq_default_on) */
static inline int host_budget_recorder(int cores, int logical, int low_power) { return cores >= 6 || (logical >= 8 && !low_power); }

#endif

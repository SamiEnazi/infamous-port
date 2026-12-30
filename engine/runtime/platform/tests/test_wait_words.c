/* test_wait_words.c -- Windows' events, semaphores, timers and waits for a number on Linux' futexes (win32_compat.c), under load with
 * threads that stop at the worst places. Passes when
 *   - no wake-up is lost (each wait has a time limit far beyond what it needs; one that runs out counts, a watchdog ends a hang);
 *   - what goes into a semaphore comes out once, also with threads that take from two at once or not at all;
 *   - an event may be closed as soon as the wait for it returns, while its SetEvent is still under way in another thread;
 *   - timers end a wait when they are due, also one that was set anew while somebody sleeps on it.
 * test_wait_words.py builds and runs it, all ways, then once more for each fault put in on purpose: each must be found.
 *   cc -O2 -std=gnu17 -Wall -I .. test_wait_words.c -lpthread -o t && ./t
 * The older ways have to pass, too: PS3_FUTEX_EVENTS=0 (one lock for all objects), PS3_FUTEX=4 and =0 (numbers through mutexes). */
static void pause_here(void);
#define WAIT_HERE() pause_here()
#ifndef COMPAT
#define COMPAT "../win32_compat.c"
#endif
#include COMPAT
#include <stdio.h>

static int s_bad;
static const char* volatile s_phase = "start";
static int s_first_ends;              /* TEST_SHORT: the first thing found ends the test */
static void bad(int line, const char* what)
{
    if (__atomic_fetch_add(&s_bad, 1, __ATOMIC_RELAXED) >= 10) return;
    fprintf(stderr, "line %d (%s): %s\n", line, s_phase, what);
    if (s_first_ends) _exit(1);
}
#define CHECK(x) do { if (!(x)) bad(__LINE__, #x); } while (0)
enum { LONG_ENOUGH = 3000 };          /* ms: no wait here needs a hundredth of it */

static int s_pauses;                  /* one of so many times a thread stops */
static _Thread_local uint32_t t_rand;
static uint32_t rnd(void)
{
    if (!t_rand) t_rand = 12345u + GetCurrentThreadId() * 7919u;
    t_rand = t_rand * 1664525u + 1013904223u;
    return t_rand >> 8;
}
static void pause_here(void)
{
    if (!s_pauses || rnd() % (uint32_t)s_pauses) return;
    const uint32_t how = rnd() % 16;
    if (how == 0) Sleep(1);
    else if (how < 5) SwitchToThread();
    else for (uint32_t i = rnd() % 3000; i; i--) YieldProcessor();
}

static double now_us(void) { return (double)mono_ns() / 1e3; }
static HANDLE s_thread[32];
static int s_threads_n;
static void go(PS3_THREAD_FN fn, size_t a) { s_thread[s_threads_n++] = CreateThread(NULL, 0, fn, (LPVOID)a, 0, NULL); }
static void join(void)
{
    CHECK(WaitForMultipleObjects((DWORD)s_threads_n, s_thread, TRUE, 60000) == WAIT_OBJECT_0);
    while (s_threads_n) CloseHandle(s_thread[--s_threads_n]);
}
static DWORD watchdog(LPVOID p)
{
    (void)p;
    const char* at = s_phase;
    for (int same = 0;; ) {
        Sleep(100);
        if (at != s_phase) { at = s_phase; same = 0; }
        else if (++same > 600) { fprintf(stderr, "FAILED: hangs in \"%s\"\n", at); _exit(2); }
    }
}

/* ---- turns: each thread sleeps until the other calls ---- */
static int s_rounds;
enum { PAIRS = 4 };
static HANDLE s_turn[2 * PAIRS];
static volatile LONG64 s_number;
static volatile uint16_t s_small;
static int s_shift;
static DWORD turns_event(LPVOID p)
{
    const size_t me = (size_t)p;
    for (int i = 0; i < s_rounds; i++) { CHECK(WaitForSingleObject(s_turn[me], LONG_ENOUGH) == WAIT_OBJECT_0); SetEvent(s_turn[me ^ 1]); }
    return 0;
}
static DWORD turns_semaphore(LPVOID p)
{
    const size_t me = (size_t)p;
    for (int i = 0; i < s_rounds; i++) { CHECK(WaitForSingleObject(s_turn[me], LONG_ENOUGH) == WAIT_OBJECT_0); ReleaseSemaphore(s_turn[me ^ 1], 1, NULL); }
    return 0;
}
/* among other objects that never come */
static DWORD turns_many(LPVOID p)
{
    const size_t me = (size_t)p;
    HANDLE never = CreateEventA(NULL, TRUE, FALSE, NULL), timer = CreateWaitableTimerA(NULL, FALSE, NULL);
    const HANDLE hs[3] = { never, s_turn[me], timer };
    LARGE_INTEGER due; due.QuadPart = -600000000LL;
    SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
    for (int i = 0; i < s_rounds; i++) { CHECK(WaitForMultipleObjects(3, hs, FALSE, LONG_ENOUGH) == WAIT_OBJECT_0 + 1); SetEvent(s_turn[me ^ 1]); }
    CloseHandle(never); CloseHandle(timer);
    return 0;
}
/* a number of 8 bytes; with s_shift 32 only its upper half moves, which the kernel does not compare */
static DWORD turns_number(LPVOID p)
{
    const LONG64 me = (LONG64)(size_t)p;
    for (LONG64 i = me; i < 2 * (LONG64)s_rounds; i += 2) {
        for (LONG64 t; (t = ReadAcquire64(&s_number)) != i << s_shift; ) CHECK(WaitOnAddress(&s_number, &t, sizeof t, LONG_ENOUGH));
        InterlockedExchange64(&s_number, (i + 1) << s_shift);
        WakeByAddressSingle((PVOID)&s_number);
    }
    return 0;
}
static DWORD turns_small(LPVOID p)
{
    const uint16_t me = (uint16_t)(size_t)p;
    for (int i = 0; i < s_rounds; i++) {
        for (uint16_t t; ((t = __atomic_load_n(&s_small, __ATOMIC_ACQUIRE)) & 1) != me; ) CHECK(WaitOnAddress(&s_small, &t, sizeof t, LONG_ENOUGH));
        __atomic_add_fetch(&s_small, 1, __ATOMIC_SEQ_CST);
        WakeByAddressAll((PVOID)&s_small);
    }
    return 0;
}
static void turns(const char* name, PS3_THREAD_FN fn, int pairs, int rounds, int pauses)
{
    s_phase = name; s_rounds = rounds; s_pauses = pauses; s_number = 0; s_small = 0;
    for (int i = 0; i < 2 * pairs; i++) s_turn[i] = fn == turns_semaphore ? CreateSemaphoreA(NULL, !(i & 1), 1, NULL) : CreateEventA(NULL, FALSE, !(i & 1), NULL);
    const double t0 = now_us();
    for (int i = 0; i < 2 * pairs; i++) go(fn, (size_t)i);
    join();
    s_pauses = 0;
    if (!pauses) printf("  %-44s %6.2f us a turn\n", name, (now_us() - t0) / (2.0 * rounds));
    for (int i = 0; i < 2 * pairs; i++) CloseHandle(s_turn[i]);
}

/* ---- a bell: the number first, then the event; who hears it looks at the number ---- */
static HANDLE s_bell;
static int s_manual;
static volatile LONG s_made, s_seen;
static DWORD ringer(LPVOID p)
{
    (void)p;
    for (int i = 0; i < s_rounds; i++) {
        const LONG n = InterlockedIncrement(&s_made);
        SetEvent(s_bell);
        pause_here();
        if (rnd() % 3 == 0) {                                  /* wait until it was heard: a ring that is lost has no other after it */
            const double t0 = now_us();
            while (ReadAcquire(&s_seen) < n && now_us() - t0 < 1e6 * LONG_ENOUGH / 1e3) SwitchToThread();
            CHECK(ReadAcquire(&s_seen) >= n);
        }
    }
    return 0;
}
static DWORD listener(LPVOID p)
{
    (void)p;
    while (s_seen < 2 * s_rounds) {
        if (s_manual) ResetEvent(s_bell);
        const LONG n = ReadAcquire(&s_made);
        if (n != s_seen) { WriteRelease(&s_seen, n); continue; }
        CHECK(WaitForSingleObject(s_bell, 2 * LONG_ENOUGH) == WAIT_OBJECT_0);
    }
    return 0;
}
static void bell(const char* name, int manual, int rounds, int pauses)
{
    s_phase = name; s_rounds = rounds; s_pauses = pauses; s_manual = manual; s_made = s_seen = 0;
    s_bell = CreateEventA(NULL, manual, FALSE, NULL);
    go(ringer, 0); go(ringer, 1); go(listener, 0);
    join();
    s_pauses = 0;
    CloseHandle(s_bell);
}

/* ---- semaphores: what goes in comes out once ---- */
static HANDLE s_a, s_b, s_dull;
static volatile LONG s_got_a, s_got_b;
static DWORD make(LPVOID p)            /* s_rounds of each */
{
    (void)p;
    int a = s_rounds, b = s_rounds;
    while (a || b) {
        const int n = 1 + (int)(rnd() % 3), first = rnd() & 1;
        int* const left = (first && a) || !b ? &a : &b;
        const int k = n < *left ? n : *left;
        CHECK(ReleaseSemaphore(left == &a ? s_a : s_b, k, NULL));
        *left -= k;
        pause_here();
    }
    return 0;
}
static DWORD take_one(LPVOID p)        /* 0: from a, 1: from b */
{
    for (int i = 0; i < s_rounds; i++) {
        CHECK(WaitForSingleObject(p ? s_b : s_a, 5 * LONG_ENOUGH) == WAIT_OBJECT_0);
        InterlockedIncrement(p ? &s_got_b : &s_got_a);
    }
    return 0;
}
static DWORD take_either(LPVOID p)     /* s_rounds / 2 of each, by whatever comes; the other handle first with p = 1 */
{
    int a = s_rounds / 2, b = s_rounds / 2;
    while (a || b) {
        HANDLE hs[3]; int na = -1, nb = -1; DWORD n = 0;
        if (p && b) { nb = (int)n; hs[n++] = s_b; }
        if (a) { na = (int)n; hs[n++] = s_a; }
        if (!p && b) { nb = (int)n; hs[n++] = s_b; }
        hs[n++] = s_dull;
        const DWORD r = WaitForMultipleObjects(n, hs, FALSE, 5 * LONG_ENOUGH);
        CHECK(r < n - 1);
        if ((int)r == na) { a--; InterlockedIncrement(&s_got_a); }
        else if ((int)r == nb) { b--; InterlockedIncrement(&s_got_b); }
        else return 1;
    }
    return 0;
}
static DWORD take_both(LPVOID p)
{
    const HANDLE hs[2] = { p ? s_b : s_a, p ? s_a : s_b };
    for (int i = 0; i < s_rounds / 2; i++) {
        CHECK(WaitForMultipleObjects(2, hs, TRUE, 5 * LONG_ENOUGH) == WAIT_OBJECT_0);
        InterlockedIncrement(&s_got_a); InterlockedIncrement(&s_got_b);
    }
    return 0;
}
static void semaphores(const char* name, int rounds, int pauses)
{
    s_phase = name; s_rounds = rounds; s_pauses = pauses; s_got_a = s_got_b = 0;
    s_a = CreateSemaphoreA(NULL, 0, 0x7FFFFFFF, NULL); s_b = CreateSemaphoreA(NULL, 0, 0x7FFFFFFF, NULL);
    s_dull = CreateEventA(NULL, TRUE, FALSE, NULL);
    /* in: 4 x rounds of each. out: 2 x rounds alone, 2 x rounds / 2 either, 2 x rounds / 2 both */
    for (size_t i = 0; i < 4; i++) go(make, i);
    for (size_t i = 0; i < 4; i++) go(take_one, i & 1);
    for (size_t i = 0; i < 2; i++) { go(take_either, i); go(take_both, i); }
    join();
    s_pauses = 0;
    CHECK(s_got_a == 4 * rounds && s_got_b == 4 * rounds);
    CHECK(WaitForSingleObject(s_a, 0) == WAIT_TIMEOUT && WaitForSingleObject(s_b, 0) == WAIT_TIMEOUT);
    CloseHandle(s_a); CloseHandle(s_b); CloseHandle(s_dull);
}

/* ---- a crowd: three sleep on one object, each has to get one, and nothing comes after that would wake who was forgotten ---- */
enum { CROWD = 3 };
static HANDLE s_one, s_had, s_gate[CROWD];
static DWORD crowd_taker(LPVOID p)
{
    const HANDLE hs[2] = { s_dull, s_one };
    for (int i = 0; i < s_rounds; i++) {
        if (p) CHECK(WaitForSingleObject(s_one, 2 * LONG_ENOUGH) == WAIT_OBJECT_0);
        else CHECK(WaitForMultipleObjects(2, hs, FALSE, 2 * LONG_ENOUGH) == WAIT_OBJECT_0 + 1);
        CHECK(ReleaseSemaphore(s_had, 1, NULL));
        CHECK(WaitForSingleObject(s_gate[(size_t)p], 2 * LONG_ENOUGH) == WAIT_OBJECT_0);
    }
    return 0;
}
static void crowd(const char* name, int is_event, int rounds, int pauses)
{
    s_phase = name; s_rounds = rounds; s_pauses = pauses;
    s_one = is_event ? CreateEventA(NULL, FALSE, FALSE, NULL) : CreateSemaphoreA(NULL, 0, CROWD, NULL);
    s_had = CreateSemaphoreA(NULL, 0, CROWD, NULL);
    s_dull = CreateEventA(NULL, TRUE, FALSE, NULL);
    for (int i = 0; i < CROWD; i++) s_gate[i] = CreateEventA(NULL, FALSE, FALSE, NULL);
    for (size_t i = 0; i < CROWD; i++) go(crowd_taker, i);
    for (int i = 0; i < rounds; i++) {
        if (!is_event && i & 1) CHECK(ReleaseSemaphore(s_one, CROWD, NULL));
        else if (!is_event) for (int k = 0; k < CROWD; k++) CHECK(ReleaseSemaphore(s_one, 1, NULL));
        for (int k = 0; k < CROWD; k++) {
            if (is_event) SetEvent(s_one);
            CHECK(WaitForSingleObject(s_had, LONG_ENOUGH) == WAIT_OBJECT_0);
        }
        for (int k = 0; k < CROWD; k++) SetEvent(s_gate[k]);
        pause_here();
    }
    join();
    s_pauses = 0;
    CloseHandle(s_one); CloseHandle(s_had); CloseHandle(s_dull);
    for (int i = 0; i < CROWD; i++) CloseHandle(s_gate[i]);
}

/* ---- two events that have to be there together, while others look at them and set them again ---- */
static HANDLE s_two[2], s_again[2];
static volatile LONG s_stop;
static DWORD set_two(LPVOID p)
{
    for (int i = 0; i < s_rounds; i++) {
        pause_here();
        SetEvent(s_two[(size_t)p]);
        CHECK(WaitForSingleObject(s_again[(size_t)p], LONG_ENOUGH) == WAIT_OBJECT_0);
    }
    return 0;
}
static DWORD wait_two(LPVOID p)
{
    (void)p;
    for (int i = 0; i < s_rounds; i++) {
        const HANDLE hs[2] = { s_two[i & 1], s_two[!(i & 1)] };
        CHECK(WaitForMultipleObjects(2, hs, TRUE, LONG_ENOUGH) == WAIT_OBJECT_0);
        CHECK(WaitForSingleObject(s_two[0], 0) == WAIT_TIMEOUT && WaitForSingleObject(s_two[1], 0) == WAIT_TIMEOUT);
        SetEvent(s_again[0]); SetEvent(s_again[1]);
    }
    InterlockedExchange(&s_stop, 1);
    return 0;
}
static DWORD look_two(LPVOID p)        /* waits for both and one that never comes: must take nothing */
{
    (void)p;
    const HANDLE hs[3] = { s_two[0], s_dull, s_two[1] };
    while (!s_stop) CHECK(WaitForMultipleObjects(3, hs, TRUE, rnd() % 3) == WAIT_TIMEOUT);
    return 0;
}
static void both(const char* name, int rounds, int pauses)
{
    s_phase = name; s_rounds = rounds; s_pauses = pauses; s_stop = 0;
    for (int i = 0; i < 2; i++) { s_two[i] = CreateEventA(NULL, FALSE, FALSE, NULL); s_again[i] = CreateEventA(NULL, FALSE, FALSE, NULL); }
    s_dull = CreateEventA(NULL, TRUE, FALSE, NULL);
    go(set_two, 0); go(set_two, 1); go(wait_two, 0); go(look_two, 0); go(look_two, 1);
    join();
    s_pauses = 0;
    for (int i = 0; i < 2; i++) { CloseHandle(s_two[i]); CloseHandle(s_again[i]); }
    CloseHandle(s_dull);
}

/* ---- closed as soon as the wait returns ---- */
static PVOID volatile s_given;
static DWORD set_given(LPVOID p)
{
    (void)p;
    for (int i = 0; i < s_rounds; i++) {
        HANDLE h;
        while (!(h = InterlockedExchangePointer(&s_given, NULL))) YieldProcessor();
        SetEvent(h);
    }
    return 0;
}
static void closing(const char* name, int rounds, int pauses)
{
    enum { NEXT = 40 };                /* more than are kept unused */
    HANDLE next[NEXT];
    s_phase = name; s_rounds = rounds; s_pauses = pauses;
    go(set_given, 0);
    for (int i = 0; i < rounds; i++) {
        HANDLE h = CreateEventA(NULL, i & 1, FALSE, NULL);
        InterlockedExchangePointer(&s_given, h);
        if (i % 3) CHECK(WaitForSingleObject(h, LONG_ENOUGH) == WAIT_OBJECT_0);
        else { const HANDLE hs[2] = { h, h }; CHECK(WaitForMultipleObjects(2, hs, FALSE, LONG_ENOUGH) <= WAIT_OBJECT_0 + 1); }
        CHECK(CloseHandle(h));
        if (i % 16 == 0) {
            for (int k = 0; k < NEXT; k++) next[k] = CreateEventA(NULL, k & 1, FALSE, NULL);
            for (int k = 0; k < NEXT; k++) CHECK(WaitForSingleObject(next[k], 0) == WAIT_TIMEOUT);
            for (int k = 0; k < NEXT; k++) CloseHandle(next[k]);
        }
    }
    join();
    s_pauses = 0;
}

/* ---- timers ---- */
static HANDLE s_timer;
static DWORD set_sooner(LPVOID p)
{
    (void)p;
    Sleep(30);
    LARGE_INTEGER due; due.QuadPart = -50000;                 /* 5 ms */
    SetWaitableTimer(s_timer, &due, 0, NULL, NULL, FALSE);
    return 0;
}
static void timers(void)
{
    s_phase = "timers";
    LARGE_INTEGER due;
    HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL);
    s_timer = CreateWaitableTimerA(NULL, FALSE, NULL);
    const HANDLE hs[2] = { e, s_timer };
    for (int many = 0; many < 2; many++) {
#define WAIT(ms) (many ? WaitForMultipleObjects(2, hs, FALSE, ms) - 1u : WaitForSingleObject(s_timer, ms))
        due.QuadPart = -100000;                               /* 10 ms */
        double t0 = now_us();
        SetWaitableTimer(s_timer, &due, 0, NULL, NULL, FALSE);
        CHECK(WAIT(LONG_ENOUGH) == WAIT_OBJECT_0);
        CHECK(now_us() - t0 >= 9990 && now_us() - t0 < 200000);
        CHECK(WAIT(0) != WAIT_OBJECT_0);                      /* taken */
        due.QuadPart = -100000000;                            /* 10 s, then somebody sets it to 5 ms */
        SetWaitableTimer(s_timer, &due, 0, NULL, NULL, FALSE);
        go(set_sooner, 0);
        t0 = now_us();
        CHECK(WAIT(LONG_ENOUGH) == WAIT_OBJECT_0);
        CHECK(now_us() - t0 >= 25000 && now_us() - t0 < 1000000);
        join();
        due.QuadPart = -50000;
        SetWaitableTimer(s_timer, &due, 5, NULL, NULL, FALSE);      /* 5 ms, and every 5 ms */
        t0 = now_us();
        for (int i = 0; i < 5; i++) CHECK(WAIT(LONG_ENOUGH) == WAIT_OBJECT_0);
        CHECK(now_us() - t0 >= 24900 && now_us() - t0 < 500000);
        CHECK(CancelWaitableTimer(s_timer));
        CHECK(WAIT(20) != WAIT_OBJECT_0);
#undef WAIT
    }
    /* both, and the timer is there long before the event */
    due.QuadPart = -10000;
    SetWaitableTimer(s_timer, &due, 0, NULL, NULL, FALSE);
    struct timespec c0, c1;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c0);
    CHECK(WaitForMultipleObjects(2, hs, TRUE, 100) == WAIT_TIMEOUT);
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c1);
    if (s_words) CHECK((c1.tv_sec - c0.tv_sec) * 1000000000L + c1.tv_nsec - c0.tv_nsec < 30000000L);      /* asleep, not looking all the time */
    SetEvent(e);
    CHECK(WaitForMultipleObjects(2, hs, TRUE, 100) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(e, 0) == WAIT_TIMEOUT && WaitForSingleObject(s_timer, 0) == WAIT_TIMEOUT);
    CloseHandle(s_timer); CloseHandle(e);
}

/* ---- the same handle again, limits, a handle that is closed, what is left behind ---- */
static void rules(void)
{
    s_phase = "rules";
    HANDLE e = CreateEventA(NULL, FALSE, TRUE, NULL), s = CreateSemaphoreA(NULL, 1, 2, NULL);
    const HANDLE twice[3] = { e, s, e };
    CHECK(WaitForMultipleObjects(3, twice, TRUE, 0) == WAIT_OBJECT_0);
    CHECK(WaitForMultipleObjects(3, twice, TRUE, 5) == WAIT_TIMEOUT && GetLastError() == ERROR_TIMEOUT);
    LONG was = 9;
    CHECK(ReleaseSemaphore(s, 2, &was) && was == 0);
    CHECK(!ReleaseSemaphore(s, 1, &was));
    CHECK(SetEvent(e) && SetEvent(e) && ResetEvent(e) && WaitForSingleObject(e, 0) == WAIT_TIMEOUT);
    CHECK(PulseEvent(e) && WaitForSingleObject(e, 0) == WAIT_TIMEOUT);
    if (s_words)
        for (int i = 0; i < 2; i++) {
            const ps3_obj* const o = (const ps3_obj*)(i ? s : e);
            CHECK(o->sleepers == 0 && !o->multis && o->refs == 1 && o->word == (i ? 2u : 0u));
        }
    CHECK(CloseHandle(e) && CloseHandle(s));
    if (s_words) CHECK(!SetEvent(e) && GetLastError() == ERROR_INVALID_HANDLE);
}

static void costs(void)
{
    enum { N = 2000000 };
    s_phase = "costs";
    HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL);
    double t0 = now_us();
    for (int i = 0; i < N; i++) SetEvent(e);
    double t1 = now_us();
    for (int i = 0; i < N; i++) WaitForSingleObject(e, 0);
    double t2 = now_us();
    for (int i = 0; i < N; i++) { SetEvent(e); WaitForSingleObject(e, 10); }
    double t3 = now_us();
    printf("  nobody waits: SetEvent %.1f ns, a look at an event %.1f ns, set and taken %.1f ns\n", (t1 - t0) * 1e3 / N, (t2 - t1) * 1e3 / N, (t3 - t2) * 1e3 / N);
    CloseHandle(e);
}

int main(void)
{
    const char *ev = getenv("PS3_FUTEX_EVENTS"), *num = getenv("PS3_FUTEX");
    printf("PS3_FUTEX_EVENTS=%s PS3_FUTEX=%s\n", ev ? ev : "(not set)", num ? num : "(not set)");
    s_first_ends = getenv("TEST_SHORT") != NULL;
    CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
    rules();
    timers();
    costs();
    for (int hard = 0; hard < 2; hard++) {
        const int p = hard ? 6 : 0;
#define N(easy, stops) (hard ? stops : easy)
        turns("turns by events", turns_event, 1, N(20000, 1500), p);
        turns("turns by events, four pairs at once", turns_event, PAIRS, N(20000, 1500), p);
        turns("turns by semaphores", turns_semaphore, 1, N(20000, 1500), p);
        turns("turns by events, among other objects", turns_many, 1, N(20000, 1500), p);
        s_shift = 0;  turns("turns by a number of 8 bytes", turns_number, 1, N(20000, 1500), p);
        s_shift = 32; turns("turns by its upper half", turns_number, 1, N(20000, 1500), p);
        turns("turns by a number of 2 bytes", turns_small, 1, N(20000, 1500), p);
        bell("a bell", 0, N(20000, 3000), p);
        bell("a bell that is put back by hand", 1, N(20000, 3000), p);
        semaphores("semaphores, one, either, both", N(4000, 600), p);
        crowd("a crowd at a semaphore", 0, N(10000, 3000), p);
        crowd("a crowd at an event", 1, N(10000, 3000), p);
        both("two events together", N(4000, 800), p);
        closing("closed at once", N(20000, 4000), hard ? 2 : 0);
    }
    s_phase = "end";
    if (s_bad) { fprintf(stderr, "FAILED: %d checks\n", s_bad); return 1; }
    printf("  passed\n");
    return 0;
}

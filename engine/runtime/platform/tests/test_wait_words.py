"""Linux: builds and runs test_wait_words.c the new way and the older ways, then once more for each fault put into a copy of
win32_compat.c: every one must be found.

    python3 engine/runtime/platform/tests/test_wait_words.py <folder for the programs> [--only <n> ..] [--clean-only]
"""
import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PLATFORM = os.path.dirname(HERE)
FAULTS = [
    ("nobody asleep is ever woken", "if (__atomic_load_n(&o->sleepers, __ATOMIC_SEQ_CST)) futex_wake(&o->word, most);", ";"),
    ("a sleeper does not say that it sleeps", "    __atomic_add_fetch(&o->sleepers, 1, __ATOMIC_SEQ_CST);\n", "    __atomic_add_fetch(&o->sleepers, 1, __ATOMIC_SEQ_CST);\n    __atomic_sub_fetch(&o->sleepers, 1, __ATOMIC_SEQ_CST);\n"),
    ("asleep on what the word was, not on \"not there\"", "o->kind == OBJ_TIMER ? __atomic_load_n(&o->word, __ATOMIC_SEQ_CST) : 0u;", "__atomic_load_n(&o->word, __ATOMIC_SEQ_CST);"),
    ("three into a semaphore wake one", "        word_wake(o, count);", "        word_wake(o, 1);"),
    ("a semaphore that was not empty wakes nobody", "        word_wake(o, count);", "        if (!(v & ~HELD)) word_wake(o, count);"),
    ("who waits for several is not rung", "if (__atomic_load_n(&o->multis, __ATOMIC_SEQ_CST)) multis_ring(o);", ""),
    ("the bell is put back after the look", "        if ((got = take(n, objs, &due)) >= 0) break;\n", "        if ((got = take(n, objs, &due)) >= 0) break;\n        WAIT_HERE();\n        __atomic_exchange_n(&bell, 0, __ATOMIC_SEQ_CST);\n"),
    ("taken without a comparison", "        if (__atomic_compare_exchange_n(&o->word, &v, v - 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return 1;", "        WAIT_HERE();\n        __atomic_store_n(&o->word, v - 1, __ATOMIC_SEQ_CST);\n        return 1;"),
    ("both or none, but one is taken", "    return all - 1;", "    if (!all && (__atomic_load_n(&objs[0]->word, __ATOMIC_SEQ_CST) & ~HELD)) word_take(objs[0], due);\n    return all - 1;"),
    ("nothing is kept while it looks at both", "    if (o->kind == OBJ_TIMER) pthread_mutex_lock(&o->lk);\n    else if", "    if (o->kind == OBJ_SEMAPHORE) __atomic_fetch_add(&o->word, HELD, __ATOMIC_SEQ_CST);\n    else if"),
    ("a timer set anew wakes nobody", "        word_wake(o, INT_MAX);\n        return TRUE;", "        return TRUE;"),
    ("an event goes back to the C library", "    if (s_words) {\n        o->next_free = NULL;", "    if (0) {\n        o->next_free = NULL;"),
    ("a number's wake is not counted", "        __atomic_add_fetch(&s_pl[b].wakes, 1, __ATOMIC_SEQ_CST);\n", ""),
    ("the count of wakes is read after the look", "        const uint32_t wakes = __atomic_load_n(&s_pl[b].wakes, __ATOMIC_SEQ_CST);\n        WAIT_HERE();\n        if (pl_equal(address, compare, size)) {\n            WAIT_HERE();\n",
     "        if (pl_equal(address, compare, size)) {\n            WAIT_HERE();\n            const uint32_t wakes = __atomic_load_n(&s_pl[b].wakes, __ATOMIC_SEQ_CST);\n"),
]

ap = argparse.ArgumentParser()
ap.add_argument("out")
ap.add_argument("--only", type=int, nargs="*")
ap.add_argument("--clean-only", action="store_true")
a = ap.parse_args()
os.makedirs(a.out, exist_ok=True)


def build(tag, fault):
    exe, source = os.path.join(a.out, tag), os.path.join(PLATFORM, "win32_compat.c")
    if fault:
        text = open(source, encoding="utf-8").read()
        if text.count(fault[1]) != 1:
            sys.exit(f"the text of the fault \"{fault[0]}\" is there {text.count(fault[1])} times")
        source = exe + ".c"
        with open(source, "w", encoding="utf-8") as f:
            f.write(text.replace(fault[1], fault[2]))
    r = subprocess.run([os.environ.get("CC", "cc"), "-O2", "-std=gnu17", "-I", PLATFORM, f'-DCOMPAT="{os.path.abspath(source)}"',
                        *([] if fault else ["-Wall", "-Wextra"]), os.path.join(HERE, "test_wait_words.c"), "-lpthread", "-ldl", "-o", exe], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{tag} does not compile:\n{r.stderr}")
    if r.stderr and not fault:
        print(r.stderr)
    return exe


def run(exe, **env):
    try:
        r = subprocess.run([exe], env=dict(os.environ, **env), capture_output=True, text=True, timeout=150)
        return r.returncode, r.stdout, r.stderr
    except subprocess.TimeoutExpired:
        return 3, "", "hangs"


missed = 0
if not a.only:
    exe = build("as_it_is", None)
    for env in ({}, {"PS3_FUTEX_EVENTS": "0", "PS3_FUTEX": "4"}, {"PS3_FUTEX_EVENTS": "0", "PS3_FUTEX": "0"}):
        code, out, err = run(exe, **env)
        print(out + err, flush=True)
        if code:
            sys.exit("the test itself fails")
if not a.clean_only:
    for i, fault in enumerate(FAULTS):
        if a.only and i not in a.only:
            continue
        code, out, err = run(build(f"fault{i}", fault), TEST_SHORT="1")
        said = [s for s in err.split("\n") if s]
        print(f"{'found ' if code else 'MISSED'} {i:2d} {fault[0]}: {said[0][:130] if said else f'ended with {code}'}", flush=True)
        missed += not code
sys.exit(1 if missed else 0)

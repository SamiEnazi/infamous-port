/*
 * A system module's table of functions also names places that are none, and some of them are addresses of the title's own
 * code. Loading the module must leave the title's functions alone, on both ways of loading.
 *
 *   clang -std=c11 -Iengine/runtime/prx engine/runtime/prx/tests/test_prx_functions.c engine/runtime/prx/prx_loader.c -o t.exe && t.exe
 */
#include "prx_loader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t* vm_base;

#define BASE 0x00200000u
#define SIZE 0x1000u
static uint32_t s_at[16];
static int s_n;
static void f(void* c) { (void)c; }
static void reg(uint32_t a, void (*host)(void*)) { (void)host; if (s_n < 16) s_at[s_n] = a; s_n++; }

static int check(const char* how)
{
    static const uint32_t want[] = { BASE, BASE + 0x40, BASE + SIZE - 4 };
    int bad = s_n != 3;
    for (int i = 0; i < 3 && !bad; i++) bad = s_at[i] != want[i];
    printf("%s %s: %d functions registered\n", bad ? "FAIL" : "ok  ", how, s_n);
    for (int i = 0; bad && i < s_n && i < 16; i++) printf("     %08X\n", s_at[i]);
    s_n = 0;
    return bad;
}

int main(void)
{
    static uint8_t image[SIZE];
    static const prx_func_entry funcs[] = {
        { BASE, f, "first" }, { 0x000BF220, f, "the title's code" }, { BASE + 0x40, f, "second" }, { BASE + 0x80, NULL, "a hole" },
        { BASE - 4, f, "just before" }, { BASE + SIZE - 4, f, "last" }, { BASE + SIZE, f, "just after" },
        { 0x100000000ull + BASE, f, "above 32 bits" },
    };
    prx_module m;
    memset(&m, 0, sizeof m);
    m.name = "test"; m.base = BASE; m.image = image; m.image_size = SIZE; m.funcs = funcs; m.func_count = sizeof funcs / sizeof funcs[0];
    vm_base = (uint8_t*)calloc(1, BASE + 2 * SIZE);
    if (!vm_base) return 2;
    int bad = 0;
    prx_place_module(&m, reg);
    bad += check("prx_place_module");
    const prx_load_result r = prx_load_module(&m, reg);
    bad += check("prx_load_module");
    if (r.funcs_registered != 3) { printf("FAIL it says %u\n", r.funcs_registered); bad++; }
    return bad ? 1 : 0;
}

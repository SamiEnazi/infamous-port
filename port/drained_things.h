/* A thing he drains is taken away while its current still flows.
 *
 * Every lamp, car and socket that can be drained has nodes of 128 bytes, and one manager has two lists of them: those that are switched on (a
 * chain, +0x28 and +0x2C of a node), and those that do something at this moment (an array of addresses at +0x38, the place in it at +0x24 of the
 * node). 000DAE80 steps through the second one in every frame.
 *
 * When a thing goes, 000D4A88 is called for each of its nodes: stop it, let go of its neighbours, take it out of the chain. But it does nothing at all
 * for a node that is not in the chain. One that was switched off (000D4B88: the thing is dead) is out of it, and 000D4F28 and 000DA2E8 start a node
 * without asking for that. So it goes on, its memory is given back, and from then on every frame steps a node in memory that is somebody else's: a call
 * to address 0, numbers written into another thing's memory, in the end "the game's memory is damaged". All of it is in the game itself, on the PS3, too.
 *
 *   drained::leaves   before 000D4A88: one that goes on and is not in the chain is stopped first, with the same three calls that the game has for it
 *   drained::ends     before 000D2510, where the nodes' memory is given back: whatever is in the two arrays even now is taken out
 *
 * G is where the game's memory is and how its functions are called: port/drained_things.cpp, and a test with the translated functions
 * (natives/main/tests/test_drained_things.cpp). */
#pragma once
#include <cstdint>

namespace drained {

enum : uint32_t { THINGS = 0x1C, LAST = 0x30, NODES = 0x38 };                                   /* the manager: the things' array, the chain's last node, the nodes' array; +4 of an array: how many */
enum : uint32_t { STATE = 0x10, NUMBER = 0x24, NEXT = 0x28, NODE_SIZE = 0x80 };                 /* a node */
enum : uint32_t { OWN_NUMBER = 8, OWN_NODES = 0xC, OWN_COUNT = 0x10 };                          /* a thing */

/* the array's place for somebody with this number, or 0 if it is not his */
template <class G> uint32_t place(G& g, uint32_t array, uint32_t number, uint32_t whose)
{
    if (number >= g.load(array + 4)) return 0;                  /* (-1: in none) */
    const uint32_t at = g.load(array) + 4 * number;
    return g.load(at) == whose ? at : 0;
}

template <class G> bool leaves(G& g, uint32_t manager, uint32_t node)
{
    if (g.load(node + NEXT) || g.load(manager + LAST) == node) return false;                    /* in the chain: the game does it */
    if (!place(g, manager + NODES, g.load(node + NUMBER), node)) return false;
    g.stop(node);
    return true;
}

template <class G> int ends(G& g, uint32_t manager, uint32_t thing)
{
    int n = 0;
    const uint32_t nodes = g.load(thing + OWN_NODES), count = g.load(thing + OWN_COUNT);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t node = nodes + i * NODE_SIZE;
        if (const uint32_t at = place(g, manager + NODES, g.load(node + NUMBER), node)) { g.store(at, 0); g.store(node + NUMBER, 0xFFFFFFFFu); n++; }
    }
    if (const uint32_t at = place(g, manager + THINGS, g.load(thing + OWN_NUMBER), thing)) { g.store(at, 0); g.store(thing + OWN_NUMBER, 0xFFFFFFFFu); n++; }
    return n;
}

}   /* namespace drained */

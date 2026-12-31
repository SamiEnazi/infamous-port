# Switches to find a fault

Every larger change of the port since v0.1.3 can be switched off alone. When a player sees something wrong, one of these says in a minute which part it is. They are
environment variables: on Windows `set NAME=0` in a command window before `"Play inFAMOUS.cmd"`, on Linux `NAME=0 ./setup.sh --play`. 1 is on, 0 is as it was before.

## Picture

| Switch | Normally | What it is |
|---|---|---|
| `PS3_PC_CITY` | 3 | the still city is kept on the graphics card. 0: the game's way draws all of it, slower. Letters behind a minus give single parts back to the game's way, `3-f`: a textures that move, g what glows, l lights in an object's own space, f the far districts across the water |
| `PS3_PC_CITY_ONECULL` | 1 | the city is culled once for all marks of a picture. 3 counts what that hides wrongly |
| `PS3_PC_CITY_CULL3`, `PS3_PC_CITY_PYR` | 1 | that cull in three steps, with a cheaper pyramid |
| `PS3_VK_INDIRECT_COUNT` | 1, with Intel's own driver 0 | the card reads from a buffer how many draws there are (the city, merged draws). 0: unused draws are empty instead, the same picture. On one PC with Intel Arc graphics the driver stopped at such draws |
| `PS3_PC_CITY_CULL` | 2, with Intel's own driver 1 | who finds what of the city is in sight: 2 the graphics card, 1 the processor, 0 the city is drawn the game's way |
| `PS3_PC_CITY_FADES` | 1 | lamps that get brighter, and lamps with a new colour, are drawn as they are at once |
| `PS3_PC_CITY_JOINTS` | 1 | parts of masts, sewer covers and gates that move leave the still city at once |
| `PS3_PC_CITY_EARLYZ` | 0 | the near depth laid first. Slower on the one AMD card that was tried |
| `PS3_VK_AA_NOCOPY`, `PS3_VK_AA_DIRECT` | 1 | anti-aliasing and sharpening on the picture itself, without copies |
| `PS3_VK_SMAA_NOCLEAR` | 1 | SMAA's weights without a clear before them |
| `PS3_VK_SMAA_STENCIL` | 0 | SMAA's weights only where an edge is. No gain seen |
| `PS3_VK_PRESENT_DIRECT` | 1 | the window's picture is made from the game's display buffer |
| `PS3_VK_CLEAR_LOAD` | 1, on AMD's own drivers 0 | a target is cleared by the pass that draws into it |
| `PS3_VK_NARROW` | 1 | between passes that only draw, pixel work waits for pixel work |
| `PS3_VK_UPCHAIN` | 1 | one barrier in front of all levels of a texture |
| `PS3_VK_ZPART_R32` | 1 | a shadow map is copied only where something was drawn. `PS3_VK_ZPART=2` compares it with a whole copy |
| `RSX_FP_SHADOW_GATHER` | 1 | a shadow's four texels in one read. 2: a pixel that comes out differently shines white |
| `PS3_VK_FP_WAVE` | 0 | a pixel program's constants loaded once for a whole wave. 2 and 3 test it |
| `RSX_FP_NAN_NCLAMP` | 0 | the card's own rules for numbers that are none |
| `PS3RECOMP_MSAA_LAYOUT` | 1 | multisampled images stay targets |
| `PS3RECOMP_MSAA_OWNREAD` | 1 | with MSAA a draw that reads its own target reads the multisampled image inside the pass; 2 = as an input attachment also where the feedback loop layout is offered; 0 = it reads a copy and ends the pass |

## Processor

| Switch | Normally | What it is |
|---|---|---|
| `PS3_NATIVE_JOBS_HELP` | by the processor | the waiting main thread runs jobs itself, where cores are few |
| `PS3_PC_SYNC` | 1 on Linux | the game's light locks and signals the PC's way |
| `PS3_PC_SIGNALS` | 0 | its signals go to the lock's own queue |
| `PS3_FUTEX_EVENTS` | 1 (Linux) | every event, semaphore and timer has a number of its own to wait for |
| `PS3_PC_WAKES`, `PS3_PC_AWAKE` | unset, 0 | fewer calls that wake a job thread; how long one waits awake |
| `PS3_PLACE_PRIO`, `PS3_PLACE_NICE` | by the processor, 3 | the picture's threads go before the ones that run jobs |
| `PS3RECOMP_VK_THREADED` | by the processor | commands for the card are recorded on a thread of their own |
| `PS3_PC_ARCHIVE`, `PS3_PC_ARCHIVE_SOON` | 1 | the game's archives read and unpacked by PC code; the disk is told of the next piece early (Linux) |
| `PS3_CODE_PREFETCH` | 1 | the program's code is read while the game starts |
| `PS3_LOW_POWER` | by the PC | 1: this is a handheld or a PC with a few watts, 0: it is not |

## In the menu, too

`PS3RECOMP_DETAIL_DISTANCE` (0.50 to 4.00), `PS3RECOMP_NOTICES` (`on`, `important`, `off`), `PS3_TROPHY_NOTICE`, `PS3_PLAY_TIMER`, `PS3_HUD_OPACITY` (0 to 100).
On top of these, for one kind of thing or one part of the HUD: `PS3_DETAIL_NEAR`, `PS3_DETAIL_FAR`, `PS3_DETAIL_PEOPLE` (percent, 50 to 400: small things and the finest shapes, buildings,
people and cars), `PS3_HUD_KARMA_OPACITY`, `PS3_HUD_ENERGY_OPACITY`, `PS3_HUD_MAP_OPACITY` (0 to 100), `PS3_HUD_METER_SIZE`, `PS3_HUD_MAP_SIZE` (50 to 200), and `PS3_HUD_METER_X`, `PS3_HUD_METER_Y`, `PS3_HUD_MAP_X`,
`PS3_HUD_MAP_Y` (percent of a 16:9 picture to the right and down, from the game's own place).

## For tests only

`PS3_CENSUS` (who stands where), `PS3_CENSUS_DEAD` (how the dead lie), `PS3_TEST_OPENING` (`PS3_TEST_MISSION` from a new game's opening), `PS3_PC_DETAIL_LOG`, `PS3_VK_GUARD` (1:
the log names every picture, buffer or descriptor set that is freed, used or written while the card still needs it, and the places in the program; slow). [TESTING.md](TESTING.md)
says how the runs are made.

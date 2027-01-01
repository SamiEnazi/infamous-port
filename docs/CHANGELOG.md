# What is new

## v0.1.7: updates find the port you have, and four bugs fixed

**Updates**
- **A new zip, unpacked into a folder of its own, asked for the game again and made a second copy of it.** Only the *Update* button put a new version in place. Now `inFAMOUS.exe` in the new folder finds the
  port that is on the PC already, says where, and puts the new version in there: your copy of the game, saves and settings stay, and nothing is downloaded. Afterwards the unpacked folder can be deleted.
  Installs of every earlier version are found, when the game was started in them once.
- `Setup.cmd` and *Install inFAMOUS* on Linux ask the same. Whoever wants a second copy can still have one.
- On Linux an update could stop when the port's folder has letters that the system's own encoding does not know.

**Keyboard**
- **Hammering a key was much harder than hammering a button.** A tap that began and ended between two of the game's looks at the keyboard was never seen, which happens most at low frame rates. Every tap
  counts now: of 40 taps of 4 milliseconds each at 30 pictures a second the game gets 40.
- **Shift five times opened Windows' question about Sticky Keys over the game.** That shortcut, and those for Filter Keys and Toggle Keys, are off while the game is in front, and as they were as soon as
  it is not. Whoever uses one of these helps keeps it. `PS3_KEEP_SHORTCUTS=1` leaves them alone.

**The game**
- **The game could end in the fight against Alden**, and anywhere else where something that Cole drains is taken away meanwhile. The game's own list kept such a thing when it had been switched off just before, and
  went on working with its memory after giving it back. It is stopped and taken off the list now.
- **The black card of a finished mission followed the karma meter** when that was moved or resized (new in v0.1.6). It stays in its place.

**The PlayStation Store's copy (NPUA80480)**
- **Ultrawide and 16:10 were switched off there.** One function that they hang on is put together differently in that copy, so Setup did not trust it. What it calls is the same, and that is what is checked now.

## v0.1.6: the HUD and the distances, each part on its own

**HUD (F2 > Interface)**
- **Karma, energy and the minimap each have an opacity of their own**, from solid to gone, on top of the HUD opacity.
- **Karma with energy, and the minimap, can be made smaller or larger (50 to 200 %) and moved** to another place on the screen. That works on every shape of screen, from 4:3 to 32:9.
- On 4:3 and 16:10 screens with the HUD in the middle, the dark ink behind the minimap went to the lower edge by itself. It stays behind the minimap now.

**Distances (F2 > World)**
- **Small things, buildings, and people with cars each have a distance of their own**, 50 to 400 %, on top of the detail distance. Lower ones help a slow PC, higher ones show more far away.
- All of it changes while you play. After a change the city needs about a second until every building follows.
- What they do not reach: where people and cars appear and vanish, parts of the city that are not loaded yet, and the skyline.

**The menu**
- **The game stood still for a moment when the menu closed after a change**, 0.2 to 1.3 seconds with the port on a hard disk: it waited until the settings were on the disk. They are written beside it now.

**Intel graphics in processors**
- **The game ended as soon as an upscaler or DLAA was chosen** on a laptop with UHD Graphics 620. Intel's driver had not made one of the programs of AMD's FSR 3.1, and AMD's library used it all the
  same. The port looks for that now, and takes FSR 2.2 when one is missing. Everywhere else FSR 3.1 stays what it was, and FSR 4 on the AMD cards that have it.

## v0.1.5: 0.1.4 was slower on fast graphics cards

**Speed**
- **On fast graphics cards v0.1.4 showed far fewer pictures a second than v0.1.3.** It gave those cards a new kind of smoothing (MSAA) by itself, and in this game that costs much more than it looks:
  75 pictures a second were left of about 240, measured with the released files of both versions on an RTX 2070 SUPER at 2560 x 1440. "Auto" gives it to nobody now. Whoever wants it finds it in F2 > Quality > Anti-aliasing.
- **MSAA itself is two to three times as fast**: 75 to 155 pictures a second at 2x in that test, and 32 to 99 at 2x and 29 to 94 at 4x in an earlier one, where the same card reached 167 without it.
- **The keys and the F2 menu stopped answering for seconds while the graphics card was at its limit**, and Windows could take the game for frozen and close it. The window is asked for its events after
  every picture now, however late the game is. The log says so should it ever be left alone for long again.

**Setup and updates**
- **Nobody plays an old version without knowing it.** `inFAMOUS.exe` looks for a newer version when it opens, shows a button for it and asks once before it starts the old one. Until now there was a small
  "Update" link that looked the same with and without news.
- **"Install again" built the version that was already there**, which read like an update. It says so now, and leads to the update when there is one.
- **A new zip unpacked over the old folder left the old game in place, and PLAY started that.** The window offers INSTALL then, and the start without the window says why it stops.
- **Setup checks every address it uses against your own copy.** Our code was written with one copy, and Setup finds the same places in yours. In the PlayStation Store version five of them were a few
  bytes off, and nothing said so. Where your copy says something else now, that piece of our code stays off, the game's own runs instead, and the report names it.

**Intel Arc**
- On one PC the graphics driver stopped the game in the first minute, twice at the same kind of drawing order: one whose length the card reads by itself. With Intel's own driver the port tells the length
  now, and the processor picks what is drawn of the city, so that no draw there reads what the card itself wrote. That it is this is likely, not proven; `docs/SWITCHES.md` has the
  switches (`PS3_VK_INDIRECT_COUNT`, `PS3_PC_CITY_CULL`).

**Controls**
- F2 > Controls inverts the camera left and right, too, for the mouse and for a controller each on its own. (The game's own Options page does it for both at once.)

**HUD**
- F2 > Interface > HUD opacity makes health, energy and the minimap as see-through as you like, down to nothing.

**Cheats**
- **Karma rank could only be set to the two ends.** It starts at the rank Cole has now and goes through all of them. The story still decides how far it may go.

**Picture**
- Very wide screens: the "!" over somebody with a mission stays over their head and keeps its shape, and the map's paper fills the screen also with the HUD in the middle.
- The details beside the list of saves no longer flicker between two layouts.
- **PlayStation Store version (NPUA80480): the sea is water again.** It was a white, glowing sheet: the port read the waves' clock and their jobs from the place next to the right one, so no wave was ever
  made. Setup builds the game anew with the update, by itself.
- **Buildings far across the water in flat green**, as one of you saw: the port took their light from memory that could already be used for something else, so it was any colour, or none (too dark, as on our
  PC). It takes it only from the picture that is being drawn now, which gives the game's own picture again, and the log names a light that cannot be right.
- Linux with Wayland: when a tiling desktop gave the window another size, the picture was squeezed into a strip. It follows the window now.
- **Linux with an AMD card: the game could end by itself**, most often a few seconds after full screen, the window's size or the resolution changed. With Mesa up to 24.3 the driver was not told that the port uses one big table of textures, so it went through all its rows and also touched pictures that were gone. It is told now. This also saves that walk at every use of the table.
- Changing the window's size while playing: two threads could write the same texture list of the picture's last steps at once. Each has its own now.

**When something goes wrong**
- **PlayStation Store version (NPUA80480): Cole and others fell through the street.** Of every move the port told the game's clock instead of the part that knows what touches what: one address of that version
  was carried over 8 bytes beside the right one. With the same mistake built in on purpose our own copy shows the same fall, at the opening's start and in the middle of a street; without it nobody falls.
- Should somebody fall on another version, the log says now what was under him, whether it was loaded and what he passed. We do not know of a cause there.

## v0.1.4: the Steam Deck and other new Linux systems build

**People**
- **On American discs people hung in the air, lay on their backs or slid over the street after a shock wave, and stayed so.** It was the port's own mistake, not the disc's. The PS3's
  system library that the game loads names 500 places as functions that are none, and the port put them over whatever was there. In the American program one of them is the
  step that makes somebody who falls land. The library's functions go only into the library's own memory now (`engine/runtime/prx/prx_loader.c`).
- **Cole himself stayed on his back after a hit that knocks him over, and when he died the game never went back to the checkpoint.** The same mistake, on American discs only: he falls
  by the same step as everybody else.
- Six functions of the American program were replaced like this, and three of the European one. Only those that the game calls through a table could go wrong: that step and one
  other in the American program, one in the European. All are the game's own again.
- The log says so at once should a function of the game ever be replaced again.

**Linux**
- **Setup stopped at "SDL3 could not be built"** on a Steam Deck, and would have on every system that has only the newer libxml2 (SteamOS, Arch, Ubuntu from 25.10 on): the
  downloaded linker does not start without `libxml2.so.2`, which it only needs for Windows programs. Setup puts a stand-in beside it now, on every PC the same
  (`tools/lld_xml.py`).
- A system without a linker of its own (`ld`) builds, too. SDL3's first test had asked for it.
- Every downloaded build tool is started once before the long work, and a small program is compiled and run. What this system cannot start is named at once, with what it misses.
- When SDL3 cannot be built, the window says why in a sentence. It showed the names of all its parts before. Everything is in `work/logs/sdl3.log`, and in the report.
- **A part of SDL3 that does not compile with a system's own, newer headers is left out**, and Setup goes on: without Wayland's the game runs through X11, and a camera or a second way to
  the sound is nothing the game needs. Setup stopped before.

**Speed**
- **About 19 % more pictures a second than v0.1.3 where the processor is small** (four cores at their base clock: 197 to 236 in one street, 179 to 212 in another), 6 to 10 % more with all
  processors (367 to 391, 335 to 368). Measured in turns with an RTX 2070 SUPER, no limit; where the graphics card is at its limit the gain is smaller.
- Setup compiles our own code with the counts of a training run (`docs/COUNTS.md`). They were meant to come with the port before and did not.
- On PCs with few processors the main thread does jobs itself while it waits, and shadow maps far away are drawn less often when a picture takes too long. On Linux only the thread that waits is
  woken, and the engine is compiled for the processor it runs on.
- The graphics card clears less, copies less and waits less between two passes.

**Languages**
- **Russian, Polish, Portuguese, Korean, Chinese and more on copies that do not offer them.** A disc holds the texts and film subtitles of far more languages than its box says (looked at: the European one), and the game
  shows only those of the copy's region. F2 offers them all now, and "Automatic" follows the PC's language there, too. The voices stay those of the copy (`port/languages.cpp`,
  `PS3_PC_LANGUAGES=0`: only what the copy offers).

**Cheats**
- **Endless energy, higher jumps, longer glides and the batteries did nothing in the whole opening of a new game.** They waited for the game's clock of the time played, and that
  begins only when the game asks for the difficulty, after the bridge. They work from the first moment now in which one can move.

**Picture**
- **Masts that fall when they are shot came down in pieces**: some parts hung in the air for up to two seconds, then jumped after the rest. A sewer cover stayed shut while Cole climbed through it.
  The port draws the still parts of the city itself, and took these for still. It looks at each part that could move now (`docs/CITY.md`).
- **The lights of a battery stood on red while it was charged and were all green at once**: the port heard of their new colours up to four seconds late. They go on one after the
  other again.
- **Detail distance** (F2, World): from half to four times the game's distance. Further away, things keep their detail longer, and small things, people and cars disappear later, their
  shadows too. 100% is the game's; the Ultra level has 150% now. Far parts of the city still load as you come closer. Where a picture would get too full, the port takes some of it back by itself.
- **"100%" is the screen's own size on every screen.** The size went in steps of 60 lines: right for 1080p, 1440p and 4K, but a screen of 2560 x 1600 or 1280 x 800 got a little more,
  squeezed to fit and slightly soft. It goes in single lines now. **Internal resolution** has 900p, 1260p, 1620p and 1800p as well.
- **Water that glowed pure white.** Seen on one player's PC: the texture of the waves was empty, and empty water has the sun shining from every side. What empties it is not known yet.
  The port looks at the texture before each picture now, has it made again at once when it is empty, and writes to the log how it came to that.
- Where a window offers a picture format that brightens colours and another one that does not, the port takes the other one, and the log says so when there is none.

**Menu**
- **Messages on screen** (F2, Interface): all, only important ones, or off. "Only important" leaves out what comes by itself (the hint at the start, news of an update, advice, progress)
  and keeps errors and answers to a key you pressed. "Off" keeps only what tells you that something could not be saved, and the game's own notices.
- **Trophy popup** (F2, Interface) can be switched off. The Trophies page has them all either way.

**For reports**
- The log says which side the hero is on and what was bought, and how many people the game made light, by a shock wave or by its scripts.
- It says who falls and does not land, who hangs in the air with nothing under the feet, and when the hero is suddenly below the ground or high above it, with what he stood on and whether that part of the city was loaded (`port/people_watch.cpp`,
  `PS3_PEOPLE_WATCH=0`: off).

## v0.1.3: American discs build

**More copies of the game**
- **Building the game from an American disc stopped with an error** in v0.1.2 ("use of undeclared identifier `func_FF55D64C`", Setup: "compiling the game"). The game calls the
  PS3's system library through small jumps that all look the same. In the American program they lie in another order, and Setup did not know which one is which. It goes by
  the number now that every library function has on the PS3, the same in every copy. The Store version would probably have met the same.
- **What a copy's program does not have is left out, and the game still builds.** Before it compiles, Setup compares what the port's own code calls with what is there. Where something
  is missing, the game's own code does that work.
- The report says which of these jumps were not found.

**For everybody who works on the port**
- `tools/tests/test_edition_compiles.py`: the port's own code goes through the compiler for programs that differ from ours as other pressings do. Our test copies were too much alike,
  so nothing here had ever met this error.

## v0.1.2: American discs and the Store version, music at high frame rates, the right buttons

**More copies of the game**
- **Every American disc (BCUS98119) was refused** ("This file of the game is not whole", or Setup said that the game is incomplete). That was our mistake: the disc that
  the port was made with calls itself American, but is a European one, and Setup expected its exact file sizes of every American disc. Now each file says itself how long it has to be.
- **The PlayStation Store version (NPUA80480) was refused** ("the port did not find everything in the program that it needs"), although 95 of 100 functions of its program
  are the very same. What looks for the port's addresses in a program took one kind of pointer for the address of a thing. In a program whose files lie further apart these
  contradicted each other, and what is read there was given up. The American disc's program would probably have met the same.
- It believes a function that looks like others only where something says which one it is: a wrong address is worse than none.
- An American disc's own program is looked at like that of every other copy, before the 5.7 GB are copied.
- Setup still refuses your copy? The report (REPORT A PROBLEM) now brings along how its program is built, in hashes: nothing of the game, but enough to add it.

**Sound**
- **Music that comes in slowly stayed silent** above about 100 pictures a second, first of all in the crater at the very beginning. The game tells its sound driver a volume only when
  it moved by a thousandth since the picture before, and in short pictures it moves by less. That limit goes by the length of a picture now.

**Keys instead of PlayStation buttons**
- The round button that appears beside a person or a thing you can use showed the PlayStation's triangle, circle, cross and square to everybody. It shows your key, your mouse
  button or your Xbox button now, as the texts did before. So do L1, R1 and L2 there.

## v0.1.1: installs on more PCs, more copies, better logs

**Installs on more PCs**
- **The Windows download brings the finished engine.** Setup compiled it on your PC before, and that stopped on PCs with a newer Visual Studio 2022
  (`std::initializer_list was not found`). Now only your own game is compiled, with a small compiler that is in the download. No Visual Studio, no build tools, no
  license of Microsoft to accept.
- Setup downloads about 200 MB instead of 1.1 to 1.6 GB, all of it from Sony, and is done sooner.
- NVIDIA DLSS and AMD FSR 3.1 are always there. Before, you had to tick them before the install.
- After an update from v0.1.0 the old build tools are deleted. Nothing needs them any more.
- Setup had stopped? Unpack the new version over the old folder and press INSTALL.

**More copies of the game**
- The PlayStation Store version (NPUA80480) was refused at step 3 ("the port did not find everything in the program that it needs"). Setup is much less strict now: where another
  edition's program differs, only the part of the port that depends on that place is left out and the game's own code runs there. Before, any one of 152 places could
  stop everything, now 12 can. We do not have a Store copy, so please tell us how yours goes.
- A Store copy finds its files where it looks for them, in its own folder of the PS3's hard disk.

**Logs that say what is wrong**
- Setup's log names the PC, the version of the port, and every place in the game's program that did not fit.
- The game's log begins with the version, the edition of the game, the system, the processor, the memory, all graphics cards with their drivers, the screen and the settings
  that were changed. No names and no folders are in these lines.
- What goes wrong while you play (a shader that fails, memory that runs out, a picture that takes too long, sound that stops, files that cannot be read) gets a line of its
  own, and the log ends with a list of it, or with "[problems] none".
- Once a minute the log says how fast the game ran: average, 1 % low, the slowest picture.

## v0.1.0: the first version

The first inFAMOUS as a PC game, built on your PC from your own copy of the PS3 game.

**The game**
- Runs without an emulator on Windows and Linux.
- 30, 60, 72, 120 or 144 pictures a second, or no limit. The speed of the game stays the same.
- Loads in seconds. The story films can be skipped: hold START or ✕.
- English, French and Spanish text, English voices.

**Picture**
- 720p to 4K inside, dynamic resolution, 21:9, 32:9, 16:10 and 4:3, field of view from 70 to 130 %.
- FSR 1 and FSR 2 built in. On Windows also NVIDIA DLSS and DLAA and AMD FSR 3.1, if you want them.
- FXAA, SMAA, temporal SMAA, MSAA, texture filtering up to 16x, finer shadows, effects at full resolution. F3 shows the PS3's look.

**Controls**
- Mouse and keyboard with a camera made for the mouse, and controllers through SDL. Every key and button can be changed.

**Saves**
- More than nine saves, with pictures, names and notes, and one kept for every mission.
- Saves from RPCS3 are copied when you say yes. Copies of your saves are made by themselves, and a damaged one can be replaced by its newest good copy.

**Cheats** (F2, all off by themselves)
- Invincibility, infinite energy, max battery, super jump, longer glide, one-hit kills, enemies hold fire, enemy speed, XP, all powers, karma, the powers of both sides, a
  saved spot (F7), the colour of the lightning.

**Setup**
- `inFAMOUS.exe`: drop your copy of the game on it, press INSTALL, press PLAY. It is the launcher afterwards, with the main settings, updates, *Add to Steam*, shortcuts and a report. `Setup.cmd` does
  the same in a text window. Nothing is installed into the system.
- On Linux *Install inFAMOUS* and *Play inFAMOUS* to double-click, or `./setup.sh` in a terminal.
- Takes a disc of any region as a folder or an image, and the PlayStation Store version with your license. [Which copies we have tried](../README.md#which-copies-work).
- Newer versions: from the window, the F2 menu or `./setup.sh --update`. The version you had comes back when one does not work.
- The first start picks the quality for your PC.
- Ready for RecompLauncher on Windows and Linux.
- The settings menu (F2) speaks English, Arabic and Simplified Chinese.

**Known limits**
- Copies other than the US disc have hardly been tried. Nobody has played the whole story on the port yet. What else has not been tried stands in the README under
  [Not tested yet](../README.md#not-tested-yet).

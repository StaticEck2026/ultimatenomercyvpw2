# Ultimate No Mercy PS1 (work in progress)

A PlayStation 1 wrestling game: a new engine written for the PS1 (PSn00bSDK, the GTE, fixed-point math), not the N64 game
recompiled. The N64 game itself can't run on the PS1: it has half the RAM and no floating-point unit, and its GPU can't
draw what the N64's RDP draws. The engine plays like a PS1-era wrestling game. It can use wrestlers converted from the
player's own No Mercy ROM.

**No game data is in this folder, and none is ever committed.** The disc builds and plays with the engine's own built-in
wrestlers (six original box-figure designs). The wrestler pack, `ROSTER.BIN`, is made on the player's machine from the
ROM they supply, like everything else in this project.

## What plays now (a first playable slice)

- One-fall singles match, pinfall only, in a ringside arena (mat, ropes, posts, crowd), with a camera that follows the
  action. 1P vs CPU or 1P vs 2P.
- Physics: wrestlers build up speed running (lighter men faster) and slide to a stop; the ropes give where a body hits
  them, bend visibly and fling a runner back a little faster; blows push a man back by the two men's weights; falls and
  slams speed up into the mat (gravity) and bodies bounce once on landing; a big impact shakes the ropes; the referee
  gets shoved out of the way. All the animation eases in and out of each pose, and a standing wrestler turns his head
  (and a little of his chest) to watch the other man.
- The arena: a crowd on all four sides (a generated picture of fans that stand and cheer on big moments), a padded
  barricade with a steel rail, ringside mats, an entrance ramp up to a stage with a big screen and a lighting truss, an
  announce table, steel steps at two corners. The ring is built like a real one: the canvas runs out past the ropes onto a 2 ft
  apron and turns down over its edge; round steel posts stand at the four corners of the apron, from the floor up,
  padded above the apron with a corner-coloured band; three turnbuckles at each corner are hooked to the post and their
  pads turn to face the middle of the ring where the ropes meet; the black skirt with a red band and the logo hangs
  between the posts down to the floor.
- The original wrestlers are rounded, shaded figures (lofted cross-sections: shoulders, chest, waist, tapering limbs,
  a face, hair, knee pads, boots) at a 6'2" scale.
- Real-life proportions: everything is built to one scale (1 m = 367 units, a 6'2" wrestler stands 690 tall). The
  ring is a standard 20 ft inside the ropes with a 2 ft apron; the mat is 4 ft off the floor, the ropes are at 2, 3 and
  4 ft, and there's about 12 ft of floor to the barricade. Wrestlers fill the ring the way they do on TV.
- Strikes (punch, kick, running clothesline), a grapple tie-up decided by mashing, grapples from behind and on the run,
  the Irish whip, ground attacks (stomp, elbow drop), pins with a 1-2-3 count and button-mash kick-outs.
- Every wrestler has his own moveset of 29 moves: 8 weak and 8 strong tie-up grapples (two sets of four directions), a
  finisher, two back grapples, a running grapple, four ground moves, and the names of his strikes. A clear win of the
  tie-up (or plenty of HEAT) gives the strong version. Each move is played by one of the engine's own motions, one per
  family of wrestling moves, chosen from the move's name:
  - slam, powerslam, suplex, German suplex (bridging, from behind), belly-to-belly, backbreaker (across the knee);
  - powerbomb, piledriver, lift (choke lift);
  - DDT, neckbreaker, facebuster (face first), jawbreaker (a sit-out jolt), spear;
  - hip toss / arm drag (over the hip), takedown, roll-up (straight into a pin);
  - standing hold, bear hug, and on the mat a hold beside him or one sitting on his back;
  - clinch strikes: headbutt, knee lift, chop.
  Holds wear the victim down until he mashes free. The original wrestlers each have their own finisher; ROM wrestlers carry their own moveset from the ROM.
- Damage and HEAT meters: a full HEAT meter unlocks the finisher (and fades if he sits on it for 20 seconds).
- Counters: R1 raises a guard. Timed early, it counters a strike, reverses a grab or a running grapple into your own
  move, and catches a man diving off the top; late, it just blocks. R1 at the start of a throw can reverse it (the
  finisher is hard to stop, and it gets harder the more worn down you are). Counters swing HEAT your way.
- On the mat: pin him, haul him up (he comes up dizzy), or put him in a ground hold or a ground strike: four of each
  wrestler's own, at the head or the legs, face up or face down.
- Submissions: holds standing or on the mat wear him down; he mashes to escape, crawls for the ropes for a rope break,
  or, worn out, gives up (SUBMISSION).
- The turnbuckle: in a corner, CROSS climbs; from the top, any attack button dives: a splash onto a lying man, a
  crossbody into a standing one, a crash onto the mat if he moved. A strike knocks a man off the top.
- A CPU wrestler; a title screen with CPU-vs-CPU demo matches; wrestler select with a turning preview; result screen.
- Collision (`src/collide.c`): the arena's solid things -- the apron, the corner posts, the steel steps, the announce
  table and the barricade -- are boxes and round posts, each over a range of heights, built from the same layout numbers
  the drawing uses (`src/arena.h`), so what you see is what you bump into. Each wrestler is an upright cylinder; the
  floor is cut into an 8 x 8 grid of zones and a wrestler only tests the solids listed in his zone. Walking into
  something pushes him out the shortest way, so he slides along it; whipped into it at speed on the floor he crashes
  (INTO THE STEEL STEPS!, the ring post, the barricade...: damage, HEAT for the man who whipped him). Two wrestlers push
  each other apart by weight: the lighter man gives more ground.
- Ring-outs: push against the ropes to roll out to the floor, against the apron to roll back in. Fighting continues on
  the floor (no pins there); the referee counts to 10 from the ropes, and a count-out (or a double count-out) ends it.
- A referee (an original striped-shirt figure) who follows the action and has to get down beside a pin before he counts.
- Weight: each wrestler's weight (from the ROM for converted wrestlers) changes how hard they hit and how fast they
  move, and a much heavier man can't be lifted for a slam, suplex or finisher.
- Synthesised sound effects on the SPU (impacts, rope, count, bell, crowd).
- Up to 64 wrestlers from the player's ROM, loaded from the disc into one of two VRAM slots at the select screen.

## Controls

| Button | Standing | In the tie-up (mash; the last button picks the move) | Opponent down |
|---|---|---|---|
| D-pad | move | picks the direction of the grapple (none / up / left-right / down) | |
| SQUARE | punch | A grapple (by direction) | stomp |
| TRIANGLE | kick | finisher (HEAT full) | elbow drop |
| CIRCLE | grapple (from behind: back grapple at once) | B grapple (by direction) | pin; + UP: haul up; + DOWN: legs move; + side: head move |
| CROSS (hold) | run (SQUARE while running: clothesline; CIRCLE: running grapple); tap in a corner: climb | Irish whip | |
| L1 | taunt (fills HEAT) | finisher (HEAT full) | |
| R1 | guard / counter | | |

On the turnbuckle: SQUARE, TRIANGLE or CIRCLE dives, CROSS climbs down. In a hold: mash to escape, hold a direction to
crawl for the ropes. R1 at the start of his throw: reverse it.

Down or pinned: mash any button to get up or kick out. Press START on pad 2 at the select screen to join as 2P.

## Building

You need [PSn00bSDK](https://github.com/Lameguy64/PSn00bSDK) (built and installed), a MIPS GCC, CMake and Ninja.
On Debian / Ubuntu, `gcc-mipsel-linux-gnu` works: the CMake script detects it and runs elf2x through
`tools/elf2x_wrap.py`, which drops the stack header such a linker adds. The SDK's usual `mipsel-none-elf` GCC needs
nothing extra.

```
export PSN00BSDK_LIBS=<sdk install>/lib/libpsn00b
cmake -S psx -B psx/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PSN00BSDK_LIBS/cmake/sdk.cmake \
      -DPSN00BSDK_TARGET=mipsel-linux-gnu            # (or mipsel-none-elf)
cmake --build psx/build                              # -> psx/build/unm_psx.bin + .cue
```

### The wrestlers from your ROM (optional)

```
python psx/tools/psxconv.py "<your WWF No Mercy (USA) (Rev 1) ROM>" psx/build/roster/ROSTER.BIN
cmake -S psx -B psx/build -DUNM_ROSTER=psx/build/roster/ROSTER.BIN && cmake --build psx/build
```

The converter uses the project's own ROM readers (`tools/handlers`, `tools/romrender`). It runs the game's model
builder on each stock wrestler's looks, puts every model part on the engine's 11-bone skeleton with pivots measured
from that wrestler's own parts, and converts the N64 textures to 4- or 8-bit CLUT pictures. It also reads each
wrestler's moveset (29 of its 292 slots) with the move names from the game's move tables, and picks one of the engine's
motion families for each move from generic wrestling words in its name (`ARC_WORDS` in the converter). Only names
and slots are read: every motion is the engine's own, written from scratch. Its docstring describes the
file format. A pack holds 64 wrestlers in about 2.7 MB of disc space and up to 45 KB of RAM each.

## Testing in an emulator

`test/retro_run.c` is a headless libretro frontend: it runs the disc in a PS1 core (tested with PCSX ReARMed and its
built-in HLE BIOS, so no BIOS file is needed), presses scripted buttons and saves screenshots. Its header has the script
format.

```
cc -O2 -o retro_run psx/test/retro_run.c -ldl -I<pcsx_rearmed>/deps/libretro-common/include
./retro_run pcsx_rearmed_libretro.so psx/build/unm_psx.cue script.txt
```

## Layout

| File | What |
|---|---|
| `src/main.c` | screens, frame loop, pads, camera, HUD |
| `src/fighter.c` | the match rules: states, strikes, tie-up, throws, pins, the CPU |
| `src/anim.c` | poses, keyframed animations, paired throw animations |
| `src/model.c` | the model format, VRAM packing, the skeletal GTE renderer |
| `src/builtin.c` | the built-in wrestlers |
| `src/stage.c` | the arena |
| `src/roster.c` | the built-in roster plus `ROSTER.BIN` read from the CD |
| `src/sound.c` | SPU sound effects |
| `tools/psxconv.py` | the player's ROM -> `ROSTER.BIN` |

## Next steps

More motion families (moonsaults, apron and springboard moves), corner whips; tag and
triple-threat matches; entrances and music (CD-DA / XA); per-vertex lighting with the GTE (instead of baked shading);
memory-card saves; tuning on real hardware.

# UNM Move Editor

A move editor for **WWF No Mercy (USA, Rev 1)**, written in Rust (egui), for Windows, Linux and Android. It reads your
own ROM while it runs and never stores or ships anything from it: every name, record and animation comes out of the ROM
you open. The figures are plain stand-in mannequins on the game's own 19-bone skeleton, posed by the game's keys; the
editor does not draw the game's wrestler models.

## What it does

* **Every move, listed one by one**: its number, its name and its kind. Search by name or number, and filter by *Pair*
  (attacker and opponent), *Team* (three men), *Dive*, *Hold*, *Solo* or *Edited*.
* **Plays them** the way the game does: a key every other frame, and half way to the next key in between. You can play,
  pause, step a frame at a time, or scrub. The **Opponents** box shows or hides the other men in the move: the defender,
  or the partner and the man in a double team. **Gap** sets how far apart they stand (75 by default, the usual grapple).
  A step with more files has **parts**: a dive's five, or a hold and its three endings.
* **Edits them**:
  * **Pose**: a bone's three angles (tap a joint or pick it from the list), and the place of the hips and of the
    bones placed on their own.
  * **Keys**: copy, paste, duplicate, add a key half way between two, or delete. The animation's length follows.
  * **Move**: the stance the man ends in, the speed and the length (the header); the step's move record; the
    animation's own record (when it's struck, its sounds).
  * **Bytes**: the key as raw bytes, beside what they decode to. A change that doesn't read as a pose is refused.
  * **Undo and redo** (Ctrl+Z, Ctrl+Y), **Reset this bone**, **Revert the move**.
* **Exports**: this move, every move (with your edits) as one `.nmmove` file each, every animation file, every
  animation's positioning as JSON, and the skeleton. **Import** takes a `.nmmove` back.
* **Into the game** (Windows and Linux): puts a move into a wrestler's folder of Ultimate No Mercy as one of his own
  moves, and names it in his moveset in place of the move it was (below).

## Build

    cargo build --release                  the program (Windows or Linux: target/release/move-editor)
    android/build.sh                       the Android app: android/build/unm-move-editor.apk

On Linux the window needs the usual X11 or Wayland libraries (`libxkbcommon-x11`, an OpenGL driver). The Android build
needs the NDK (r27), the SDK's platform 34 and build-tools 35, and a JDK. Its first run makes a signing key,
`android/build/editor.keystore`; keep it, so later builds install over the first.

## On Android

**Moves**, **View** and **Edit** are pages, one at a time. **Open ROM...** and **Import .nmmove...** use the phone's own
file picker; the ROM is copied into the app and reopened on the next start. Every export also goes to
**Downloads/UNM Move Editor**. Putting a move into the game is a job for the PC: export the move, then install it there.

## Command line

    move-editor info            <rom>
    move-editor list            <rom>
    move-editor export-move     <rom> <number> <out.nmmove>
    move-editor export-all      <rom> <dir>      every move as its own .nmmove, plus index.json
    move-editor export-anims    <rom> <dir>      every animation file (anim_XXXXX.bin) plus index.json
    move-editor export-poses    <rom> <dir>      every animation's positioning as JSON (poses_XXXXX.json) plus index.json
    move-editor export-physics  <rom> <out.json> the collision and physics as one JSON file
    move-editor export-control  <rom> <out.json> the control logic as one JSON file
    move-editor export-movesets-csv <rom> <dir> the moveset data as CSV (movesets, slots, options)
    move-editor export-skeleton <rom> <out.json>
    move-editor verify          <rom>            every key decoded and encoded again: all must come back the same
    move-editor check           <file.nmmove>
    move-editor import          <file.nmmove> <dir>
    move-editor install         <rom> <file.nmmove> <wrestler folder> [name] [--keep-moveset]
    move-editor snapshot        <rom> <move> <out.png> [step] [frame] [yaw] [pitch]

## Into the game

`install` (or **Into the game** in the window) writes the move into a wrestler folder (the one with his
`wrestler.json`), in the form the game reads:

    moves/movex.json      {"moves": {"<name>": {"on": <the move's number>, "anims": [...], "records": [...], "then": {...}}}}
    moves/anims/*.bin     the animations, as the game plays them

His `moves.json` (his moveset) then names `own:<name>` in every slot that had the move, unless `--keep-moveset` is
given. Changes to the move's first step and to the hold it goes on to are what the game plays. Its other steps play as the
game has them, because the move's record leads on to them. A one-man move takes the game's own defender file with it. A
move with more than two men (a double team, a dive) needs the game's exe from this branch on, which reads 2 to 8
animations for a folder's own move.

## The positioning JSON (`export-poses`)

One file per animation, `poses_XXXXX.json`: its header (end stance, speed, length in frames), its record, the moves that
use it, and for each key (`frame` = 2 × key) every bone 1–19:

* `angles`: its three angles in degrees;
* `place`: for a bone the key places itself, where (`place_kind` "new" for the hips, "step" for one stepped from them);
* `joint`: where its joint is, as the game builds the skeleton.

All of it is in the man's own axes: y up, facing −z, in the game's units (a man is about 150 tall). `index.json` holds the
skeleton (bones, names, parents, rest offsets), how to read the files, and every animation with its moves.

## The collision and physics JSON (`export-physics`)

Read from the match overlay (ovl_e: ROM 0x144BE0, loaded at 0x800D9960) as the game has it once a match is set up:
the setup writes of `link_collision_walls` applied, every chain linked, every normal worked out.

- `walls`: every wall record (0x30 bytes in the game): its four corners, the unit normal (pointing to the side a man
  may stand on: walls are one-sided), the plane, its box, the side flags (+0x26) and kind flags (+0x28) with the bits
  named, the next record, a group name, and which tables reach it.
- `chains`: the master list 0x8014D06C; `ring_zone`, `zone_table` (0x8014D290: four zone lists per row, one per
  quadrant), `floor_zones` (0x8014DA6C), `floor_pieces` (0x8014675C, per match area) and `wall_push_table` (0x8014D70C).
- `logic`: what the game's functions do with them (the push out of walls, the probes, the floor test, the relink when
  the steps or the table break, gravity), the numbers (mat height 90, ring bounce, probe distances) and the states the
  walls send a man to (crash 21, teeter 193 ...).

Like everything else read from the ROM, the file stays with you: it isn't in this repository.

## The control JSON (`export-control`)

- `buttons`: the N64 pad bits; the button layout (the default from the menu overlay, and the match overlay's
  table that turns each place's pad button into the game's), and what each game button does.
- `moveset_menu`: every entry of the game's own moveset editor (139), by page and section, with the buttons it
  names ("(U+A)", "(C)+(B)") and the moveset slot it sets: each button combination's slot.
- `moveset_layout`: how a moveset is packed, and which moves each slot can hold (the value lists).
- `movesets`: every Superstar entry's moveset unpacked from his moves file: slot -> move, with the menu's label.
- `states` and `input_handlers`: the wrestler state machine and the helpers that read the buttons, with what each
  does. These descriptions come from the reverse engineering in this repository (`nmrom/src/control_doc.rs`, made by
  `tools/gen_control_doc.py` from `exe/WWFNoMercyRecomp/src/game/lifted.cpp`).

The file is read from your ROM, so it stays with you.

`export-movesets-csv` writes the same moveset data as three CSV files: `movesets.csv` (one row per Superstar entry
and slot: the buttons, the move, its flags and where it sits in the lists), `moveset_slots.csv` (each packed slot's
page, section, label and buttons) and `moveset_options.csv` (every move each slot can hold).

## The `.nmmove` file

One move per file, JSON (`"format": "unm-move", "version": 2`): its number and name, and for each step the move record
and, for each man in it, the animation file number, its 4-byte header, its 36-byte record and its keys as hex. `check`,
`import` and `install` refuse a damaged file: a key that isn't 0x62 bytes or doesn't read as a pose, a bad header or
record, or a missing man. Version 1 files (no records) are still read.

## What's in the ROM (as read here)

| what | where |
|---|---|
| move names | files 0x6A–0x6E (strings), file 0x69 (20-byte entries, one per 10 moves) |
| a move's steps | file 0x1F0 (s16 animation index per step, file = index + 0x3322), file 0x1F1 (record number) |
| move records | file 0x1EF, 36 bytes each (+4 the move it goes on to, +0x20 flags) |
| animations | files 0x2DD9 on (5787): a 4-byte header (end stance << 10 \| speed, then the length in frames), then keys of 0x62 bytes |
| animation records | file 0x2BF, 36 bytes per animation file |
| skeleton | main code at 0x80047ED0 (offsets), 0x80047EF8 (order), 0x80047F0C (parents) |

### A key (0x62 bytes)

Bones 1 to 19 in order, each a big-endian word: three 10-bit angles (bits 0–9, 10–19 and 20–29, in 1024ths of a
turn), bit 31 "a place follows", bit 30 "it's a small step". A new place is three sign-and-size numbers (11, 11 and 10
bits) in whole units. A small step is three sign-and-size bytes in half units from the last new place. Every key in the
game has the same shape:

* the hips (bone 1) take a new place;
* bones 2, 3, 7, 12, 14 and 19 take a small step from it;
* the other twelve bones have angles only.

That is 8 + 6 × 7 + 12 × 4 = 98 bytes. The game's decoder is func_800135D0 (the port's
`exe/WWFNoMercyRecomp/src/main/arcade_bones.cpp`). `move-editor verify` decodes and re-encodes all 152,690 keys of the
ROM, and every one comes back byte for byte.

# UNM Move Editor

A move editor for **WWF No Mercy (USA, Rev 1)**, written in Rust (egui). It reads your own ROM at runtime and
never stores or ships anything from it: every name, record and animation comes out of the ROM you open.

## Build

```
cargo build --release
```

On Linux the window needs the usual X11/Wayland libraries (`libxkbcommon-x11`, an OpenGL driver).

## The window

    move-editor

* **ROM**: type the path or drop the `.z64`/`.n64`/`.v64` on the window (any byte order). It is remembered.
* **Moves**: every named move, listed one by one with its number and kind. Search by name or number and filter by
  *Pair* (attacker + opponent), *Team* (three men), *Dive*, *Hold*, *Solo* or *Edited*.
* **Viewport**: drag to orbit, scroll to zoom. A plain floor, no arena. The **Opponents** box shows or hides the
  other men in the move (the opponent, or both opponents for a team move).
* **Timeline**: play, pause and scrub the frames of the selected step.
* **Details**: the move's steps, each man's animation file, its end stance and speed (editable), the 36-byte
  move record and the raw 0x62-byte keys (editable as hex). **Revert** puts the ROM's values back.
* **Exports**: this move, all moves (with your edits), all animations, the skeleton; **Import** takes a `.nmmove`.

The figures are plain stand-in mannequins built on the game's own 19-bone skeleton; the editor does not draw the
game's wrestler models.

## Command line

    move-editor info            <rom>
    move-editor list            <rom>
    move-editor export-move     <rom> <number> <out.nmmove>
    move-editor export-all      <rom> <dir>      every move as its own .nmmove, plus index.json
    move-editor export-anims    <rom> <dir>      every animation file (anim_XXXXX.bin) plus index.json
    move-editor export-skeleton <rom> <out.json>
    move-editor check           <file.nmmove>
    move-editor import          <file.nmmove> <dir>
    move-editor snapshot        <rom> <roles> <out.png>

## The `.nmmove` file

One move per file, JSON (`"format": "unm-move", "version": 1`): its number and name, and for each step the move
record and, for each man in it, the animation file number, its 4-byte header and its keys as hex. `check`
and `import` refuse a damaged file (a key that isn't 0x62 bytes, a bad header, a missing man).

## What's in the ROM (as read here)

| what | where |
|---|---|
| move names | files 0x6A–0x6E (strings), file 0x69 (20-byte entries, one per 10 moves) |
| a move's steps | file 0x1F0 (s16 animation index per step, file = index + 0x3322), file 0x1F1 (record number) |
| move records | file 0x1EF, 36 bytes each (+4 the move it goes on to, +0x20 flags) |
| animations | files 0x2DD9.. (5787 of them): 4-byte header (end stance << 10 \| speed), then keys of 0x62 bytes |
| skeleton | main code at 0x80047ED0 (offsets), 0x80047EF8 (order), 0x80047F0C (parents) |

## Status

* Done: reading the ROM, the move list, the per-man files of each step, export/import of single moves,
  export of every animation and the skeleton, the viewport and timeline, header/record/key editing.
* Next: decoding the 0x62-byte key poses so the figures move, then a loader on the game side for edited moves.

# Creature Shock player

An open-source player for *Creature Shock* (Argonaut Software / Virgin Interactive, 1994), the DOS CD-ROM
version. It reads the files of your own copy of the game and runs them on a modern machine: no DOS, no
emulator. The rules are read out of the original program.

No game files are included, and none will be. You need the two CDs.

## What works

- The video format (`.AVS` and `.DAT`), with sound.
- The three walking levels: moving around, fights, shield, bombs, pick-ups, ambushes, deaths, and the way
  each level ends.
- The status panel and the animated cursor.
- The story sequences, from the intro to the endings.

Not there yet: music, sound effects, the score screens, the credits, the light-gun scene in level 1 and the
two flying stages. The player skips those stages and goes on with the story.

## Getting the game files

Make one folder and copy the `CRSHOCK` directory of **disc 1** into it, then the `CRSHOCK` directory of
**disc 2** on top. Both discs carry most of the same files; the level videos are split between them. You end
up with:

```
gamedata/
  LEVEL1.DAT  LEVEL1.POS      (disc 1)
  LEVEL2.DAT  LEVEL2.POS      (disc 2)
  LEVEL3.DAT  LEVEL3.POS      (disc 1)
  BIN/  BRIEF/  FLY/  INTRO/  PAL/  SPR/  STILLS/  VOC/  ...
```

That is about 1.1 GB. On Linux, keep the names in capitals.

## Playing

```
creature-shock-player --gamedata path/to/gamedata
```

This opens the window; pick *Playthrough* in the Launch menu. Add `--playthrough` to start right away, or
`--play 2` to start at level 2. `--help` lists the rest.

| Input | Action |
| --- | --- |
| Left button | fire, or choose where to go; skips a story scene |
| Right button, held | shield (uses ammunition) |
| Middle button | bomb |
| Escape | quit |

## Building

Clone with the submodules: `git clone --recursive https://github.com/rixnobis/creature-shock-player`

**Linux**: a C++23 compiler, `make`, `pkg-config` and SDL 3.
```
make
```
If your distribution has no SDL 3 package, build the bundled copy first:
```
make sdl
make
```

**Windows**: open `vsprojects/crshock.slnx` in Visual Studio 2026 and build.

Every push is built for both on the [Actions page](https://github.com/rixnobis/creature-shock-player/actions);
the downloads are attached to each run.

## Licence

MIT, see [LICENSE](LICENSE). SDL and Dear ImGui are submodules with their own licences. *Creature Shock* belongs to
its owners; this project is not connected to them.

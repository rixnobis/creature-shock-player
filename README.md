# Creature Shock player

An open-source player for *Creature Shock* (Argonaut Software / Virgin Interactive, 1994), the DOS CD-ROM
version. It reads the files of your own copy of the game and runs them on a modern machine: no DOS, no
emulator. The rules are read out of the original program.

No game files are included, and none will be. You need the two CDs.

## What works

- The three walking levels: moving around, fights, shield, bombs, pick-ups, ambushes, deaths, and the way
  each level ends.
- The two flying missions: through space with its asteroids and creatures, and through the canyon.
- The eight light-gun scenes of levels 1 and 2, and a ninth that is on the disc and that the game never shows.
- The story, from the first logo to the endings, with the two briefings, the statistics and the credits.
- The menus, in the six languages of the discs. French and German are also spoken.
- Sound effects, and the music as a Sound Blaster or a Gravis UltraSound plays it.

## Download

Windows and Linux (x86-64) builds are on the
[Releases page](https://github.com/rixnobis/creature-shock-player/releases). There is nothing to install.

## Getting the game files

Any of these will do, and you can give more than one:

- a disc image (`.cue`, `.bin` or `.iso`), or a folder with the images of both discs in it;
- a folder with the contents of a disc, or with one folder for each disc;
- the folder the game was installed in, together with the discs.

`SHOCK.EXE`, on disc 1, is needed too. The menus, the credits, the briefings and the light-gun scenes keep
part of their data in the program itself. The credits play a CD track, which only a `.cue` image has.

## Playing

Start the player and show it where the game files are, once: type the path or use *Browse...*. *Play the game*
then starts from the beginning. `--help` lists what can be started from the command line.

| Input | Action |
| --- | --- |
| Left button | go where the arrow points, or fire |
| Right button, held | shield (uses ammunition) |
| Space, or middle button | smart bomb |
| P | pause; also frees the mouse in the light-gun scenes, to reach the menus |
| S, M | sound, music on and off |
| Tab | map |
| F11, Alt+Enter | full screen |

In the flying missions the ship goes where you push the mouse and drifts on when you stop. Pulling the mouse
towards you lifts the nose. The left button fires, and P pauses and frees the mouse. The arrow keys and Space do
the same as the mouse; the original did not have that.

In the story, the left button or any key ends the sequence and the right button goes to the next scene. In a
level, the right button skips a scene that has no controls.

The original has no map, and its levels are mazes: people drew their own on paper. The *Map* menu gives you
paper and a pencil beside the picture, and keeps the drawings. It also has the answers, for those who want
them: maps worked out from the game's files by [`tools/maps.py`](tools/maps.py).

The *Sound* menu picks what the music plays on: the FM chip of a Sound Blaster, a Gravis UltraSound with the
instruments from the disc, or any SoundFont (`.sf2`) you have. FluidR3 GM, a free one, suits the game well.

The *System* menu has the original's 4:3 picture or square pixels, the game in a window of its own, and a
debug window that shows the state of the level.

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

clangd works without setting anything up once the submodules are there: `compile_flags.txt` has the flags.

## Licence

MIT, see [LICENSE](LICENSE). SDL, Dear ImGui and [Nuked-OPL3](https://github.com/nukeykt/Nuked-OPL3) are
submodules with their own licences, and so is
[TinySoundFont](https://github.com/schellingb/TinySoundFont). Nuked-OPL3, which makes the Sound Blaster's music, is LGPL 2.1.
*Creature Shock* belongs to its owners; this project is not connected to them.

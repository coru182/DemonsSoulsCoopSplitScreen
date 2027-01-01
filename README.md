# Demon's Souls: split screen co-op (PS5 remake)

A mod for the PS5 remake of Demon's Souls that adds a second player on the same console, with the screen split in two. It is a
payload: it changes the running game's memory and never its files. Closing the game removes it.

**Work in progress.** The latest source is test 11.

| | State |
|---|---|
| Second character, moved with controller 2 | works on the console |
| Split screen, each player with their own camera | works on the console, 60 fps in the Nexus |
| Player 2's camera stays in front of walls | works on the console |
| Ground with relief complete for player 2 | new in test 11, only tried in an emulator so far |
| HUD and name tags for each half, lock-on, player 2's damage, boss fog, deaths, area changes, saves | not done |

## What you need

- Your own copy of the game, PPSA01341, update **1.007**. With any other version nothing is changed.
- A PS5 that can run payloads. Developed on a PS5 Pro, firmware 14.23.
- Two controllers, each signed in with its own user (or a guest).

Back up your save first.

## How to use it

1. Send `des-split-test.elf` with your usual payload sender, before or after opening the game.
2. Load your character. A message says when it is ready.
3. On controller 2:

| Buttons | |
|---|---|
| Touchpad | join; later, come back to player 1 |
| L1 + touchpad | leave |
| L2 + touchpad | split screen on / off |
| R2 + touchpad | fast pictures / full-wide pictures (slower) |
| L2 + R2 + touchpad | ground fix on / off, to compare |

The log is in `/data/des-coop/log.txt`.

## Build

Needs clang, lld and the llvm tools (18), and the **master branch** of
[ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk), both installed and as source. The build stops if the SDK does not know
firmware 14.23.

```sh
cd source
PS5_PAYLOAD_SDK=/path/to/installed/sdk PS5_SDK_SOURCE=/path/to/sdk/source ./build.sh
```

`emu.py` runs the built routine against the game's code in an emulator (Python with `unicorn` and `capstone`, and `gcc`). It needs the
decrypted executable from your own copy, which is not and will not be in this repository:

```sh
python3 emu.py /path/to/eboot.elf
```

## How it works

- `main.c`: the payload. Finds the game, checks every byte it is about to change, pauses it, installs the routine, then follows it and writes the log.
- `blob.c`: the routine that runs inside the game.
- `state.h`: what both share. `syms.ld`: addresses of the game's functions, as offsets in 1.007.

The second character is made by the game's own code for online co-op players and given a second pad. The renderer can already draw several
views per picture, so the routine adds one more, with its own camera and history pictures, each half as wide.

Some work is done once per picture, for player 1's camera only, and has to be corrected for two players:

- **Detail and skinning** of objects: measured from the nearer of the two cameras, and done once.
- **Surfaces with relief** (ground, rocks, walls): the game cuts them into small triangles on the graphics chip and drops what player 1
  does not see, which left holes in the ground for player 2. They are cut again with player 2's camera before their half is drawn.

## License

GPL-3.0, see [LICENSE](LICENSE). No game files or code from the game are included. Not affiliated with Sony, Bluepoint or FromSoftware.

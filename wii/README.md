# Wii version

Plays the game on a Wii: picture, sound and controls. Movies are left out. The game saves only when asked: the fifth line of its home menu.
Before it starts, + opens the options: Japanese or English, and what each button does. They are kept in `options.txt`.
− in a song saves a screenshot (`tools/shot.py` makes a PNG of it) and lists that frame's draws in the log.
HOME leaves. With Debugging on in the options it first shows what was measured, and writes it to `log.txt` and `frames.csv` on the SD card.
Photos taken in the game (R in Miku's Room) are PNGs in `screenshots`; in Dolphin they need `run.ps1 -Memory`.
The SD card's own test: `WII_SDTEST` in `files.c`. `log_before.txt` is the log of the time before.
`make -C wii TEST=1` measures the title screen's two demo songs by itself, the second aiming for 60 fps;
`KEYS=` and `LEAVE=` press buttons and leave by themselves (touch `pads.c` and `main.c` when changing them).

Nothing here changes the PC version, and `third_party/psprecomp` is used as it is.

## Building

Needs devkitPro (devkitPPC, libogc, libfat), Python, a PC build of `allegrexrecomp` and the decrypted
`ULJM05472_EBOOT.BIN`. `setup.ps1` does all of it for a player; `build.ps1` converts the program, trims it and
makes `build/wii/fast/diva.dol`. `-Check` makes `build/wii/check/diva.dol`, which counts returns that
are not returns: the fast build takes on trust that there are none.

English needs two files on the SD card, in `apps/divawii/english`: `words.txt`, which is `lang/en.txt`, and
`pictures.bin`, made from your copy of the game and as private as it is:

    python wii/tools/english.py <folder holding PSP_GAME> lang/en_images.txt build/wii/en_png build/wii/english.bin

`make -C wii CHECK=1 tests` makes `build/wii/tests/tests.dol`, psprecomp's own tests. `run.ps1` runs
a .dol in Dolphin and shows its log.

**Never commit or share** `build/`, the disc's files or the .dol: it holds the game's program.

## How it differs from the PC version

| | |
| --- | --- |
| Memory | The PSP's 32 MB and its video memory are mapped at their own addresses, in MEM2, and stay little-endian: every access swaps bytes. No bounds checks. (`wii_mem.h`, `mmu.c`) |
| Code | `trim.py` drops the entries into the middle of functions that nothing refers to, which more than halves it. It fits in MEM1. |
| Threads | On libogc's own kernel. libogc has no thread-local storage, so psprecomp's four such variables are found through the thread. (`wii_threads.h`) |
| Graphics | The game's vertices go straight to GX, which transforms them; only skinning is done by the CPU. Textures stay 8-bit with 16-bit palettes. (`ge_gx.inc`, `gx.c`) Vertices that stay the same become display lists once. (`keep.c`) |
| Pace | In step with the TV, two refreshes a frame at least; the vblank interrupt comes 2 ms after the refresh, or the game misses every other one. (`refresh.c`) |
| Files | The game's memory is at addresses that the SD card's hardware does not know, so what is read or written there goes by way of ordinary memory. Dolphin does not complain when it does not: look at what was written. (`files.c`) |
| Archives | Read by a thread ahead of the game where it streams, so that it does not wait for the SD card. (`archive.c`) |
| Sound | Mixed and stretched to 48 kHz in the audio interrupt, about 40 ms behind the game. (`sound.c`) |
| Controls | Remote on its side, with a Nunchuk, Classic Controller or GameCube controller. Flicking the Remote at notes is an option, off unless chosen. (`pads.c`, `options.c`) |
| English | `lang/en.txt` as on the PC, without its font: letters keep the game's own widths. Pictures of words are read in place of the game's as it reads its archive. (`english.c`) |
| Movies, network | Left out. |
| Life gauge | As on the PSP; kept full only in TEST and KEYS builds. |

A frame's CPU time is the time it took less what a lowest-priority thread got. (`meter.c`)

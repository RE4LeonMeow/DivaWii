# DivaWii

*Hatsune Miku: Project DIVA* (PSP, 2009), recompiled to run on the Nintendo Wii, by me.
It runs from the Homebrew Channel, at about 30 fps in songs, in Japanese or English.

This is an unofficial fan project, not made or endorsed by SEGA or Crypton Future Media.
It is based on [Project Diva Recomp](https://github.com/Rhalekey/ProjectDivaRecomp) by Rhalekey,
a PC version made the same way.

**The game is not included.** You need your own copy of the Japanese version 1.01 (ULJM05472).

Found a problem? Tell me on [Discord](https://discord.gg/5PVsXAgvM2). If you can, turn on
**Debugging** in the options, make it happen again, leave with HOME and send `log.txt` from `apps/divawii`.

## Controls

These are the usual buttons. You can change them in the options: press **+** on the start screen (START on a
GameCube controller).

| In the game | Remote on its side | Remote + Nunchuk | Classic Controller | GameCube |
|---|---|---|---|---|
| Move | D-pad | D-pad or stick | D-pad | D-pad or stick |
| Circle (OK) | 2 | A | a | A |
| Cross (back) | 1 | B | b | B |
| Triangle | A | 2 | x | X |
| Square | B | 1 | y | Y |
| L | none | C | L | L |
| R | - | Z | R | R |
| START (pause) | + | + | + | START |
| SELECT | none | - | - | Z |

- With only a Remote, the D-pad hits the notes during a song: up Triangle, left Square, down Cross, right Circle.
- HOME goes straight back to the Homebrew Channel. It does not save.
- **In Miku's Room**, Triangle changes the music, Square changes the layout and R takes a photo. Photos go to
  `apps/divawii/screenshots`.
- **Flicking the Remote** at notes can be turned on in the options: low, medium or high. It is for fun and not
  recommended: fast songs are too quick for it.

## Saving

The game does not save by itself. Choose **Save** in the home menu before you leave.

## Install

DivaWii is made on your own PC, from your own copy of the game. You need:

- A Wii with the Homebrew Channel, and an SD card with about 1.5 GB free.
- A Windows 10 or 11 PC with about 5 GB free.
- The game's ISO: Japanese, **ULJM05472 v1.01**.
- [PPSSPP](https://www.ppsspp.org/), for step 1.
- [Python 3](https://www.python.org/downloads/). Tick **Add python.exe to PATH** in its installer, then run
  `python -m pip install pillow` in a command prompt.
- [devkitPro](https://devkitpro.org/wiki/Getting_Started) with **Wii Development**, in `C:\devkitPro`.

1. In PPSSPP, go to **Settings > Tools > Developer tools** and turn on **Dump Decrypted EBOOT.BIN on game boot**.
   Start the game, wait for its first screen and close it. The file is in PPSSPP's `PSP\SYSTEM\DUMP` folder, with
   `ULJM05472` in its name.
2. Download **DivaWii-1.0.zip** from Releases and extract it.
3. Double-click **Build.bat**. It asks for the ISO and the file from step 1, then makes everything. This can take
   a long time, but only the first time.
4. Copy the `apps` folder from `DivaWii-SD` to your SD card, and start **DivaWii** from the Homebrew Channel.

**Do not share what it makes**: `boot.dol`, `english/pictures.bin` and the `game` folder hold parts of the game.

If you use the source instead of the release zip, you also need `allegrexrecomp.exe` next to `Build.bat`. It is in the
release zip, or build it yourself with CMake from `third_party/psprecomp`. How the Wii version works is in
[wii/README.md](wii/README.md).

## Not in this version

The movies and Ad Hoc mode.

## About AI usage

AI was used for assistance in this project as i had issues with stutters, saving, and few others.

Thanks for understanding hope u enjoy it neverless.

## License

MIT, as Project Diva Recomp and psprecomp, whose code is in here: see [LICENSE](LICENSE). The game, its music and its characters belong to their owners.

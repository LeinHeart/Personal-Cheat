# Personal Cheats

A small Modtopia code mod for Pokémon Pokopia 3.0.0 on Recompia and other compatible Modtopia hosts. Created by Doker, updated to 3.0.0 by Leinheart1688 and published under the unique mod id `personal_cheats_update_by_leinheart1688`.

## Features

- Press **F5** to add 1,000 Life Coins. Each key press adds another 1,000.
- Refill existing bag stacks to a configurable count (1–99). This does not create new items.
- ~~Keep PP full, so moves never run Ditto out of stamina and the fatigue slowdown never starts.~~ Dropped for now: the PP refill does not work on 3.0.0 and is still being worked on.
- Set the Water Gun area to 25 nearby cells (the game default) or 52 cells, the most the 3.0.0 cell buffer holds.

The mod only changes gameplay in an offline world. It does not change walking speed, running speed or jump height.

## Install

1. Download `personal_cheats_update_by_leinheart1688-3.0.0a-windows-x64.pkmod` from [Releases](https://github.com/LeinHeart/Personal-Cheat/releases).
2. Place it in your game's `mods` folder.
3. Enable it in the launcher. If the launcher asks to rebuild the game code or approve a changed code mod, follow its prompts.
4. Open the in-game Mods settings to change bag stacks or the Water Gun area.

Back up your save before using code mods. This release targets game version 3.0.0, main build ID `24b7f2793553d9d274609fdd0db4b90f032c50db`.

## Notes on 3.0.0

- Life Coins moved to `Save+0x75f794` and the bag holder to `Save+0x1401df0`, so both offsets were re-derived from the 3.0.0 build.
- The Water Gun stops are the same two instructions as in 2.0.1, relocated to `main+0x608984` and `main+0x608a94` inside the water cell builder.
- The old 2.0.1 ability PP refill was dropped: its offset landed inside the character-look preset records rather than on a PP field, so there was nothing correct to port.
- The 3.0.0 PP refill is currently disabled. Each save slot keeps one current-PP word at `Save+0x25d150 + slot*0x3e0` (u16 at `+8`, plus the session copy at `+0xa`), and the cap is read from the five-entry tier table reached through `*(*(main+0x35fa578))` (`+0x264`, `+0x284`, `+0x288`, `+0x28c`, `+0x290`). The tier comes from the shop upgrade abilities `0x66`–`0x69` in the ability bitset at `Save+0x4aebac`, which is exactly how the game's own refill (`main+0x329040`) and shop handler (`main+0x11a268`) resolve it. The implementation stays in `mod.c` behind `#if 0` until it is fixed.

## Build

Windows x64 only. The Modtopia SDK header is included under `sdk/` (MIT license). You can set `MODTOPIA_INCLUDE` to another SDK include directory containing `modtopia/modtopia.h`.

From a Visual Studio x64 Developer Command Prompt, run `build.cmd`. It builds `mod.dll` and `dist/personal_cheats_update_by_leinheart1688-3.0.0a-windows-x64.pkmod`.

The package contains only `mod.toml` and the native library. No game files, game code, keys or DLC are included.

## License

MIT. See [LICENSE](LICENSE).

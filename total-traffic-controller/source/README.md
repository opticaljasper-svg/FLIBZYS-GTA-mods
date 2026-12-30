# FLIBZY's Total Traffic Controller 1.0: source code

This is the source code of `totaltrafficcontroller.asi` and `totaltrafficcontrollermenu.asi`.

| Folder | What it is |
|---|---|
| `src/` | The mod: `plugin.cpp` (main part), `mixer.h` and `brain.h` (which vehicles, how often), `groups.cpp` (the game's own traffic lists), `panel.cpp`, `overlay.cpp` and `canvas.cpp` (settings menu), `pads.cpp` and `controls.h` (controllers and keys) |
| `src/data.h`, `src/paints.h` | Lists of vehicles, places and paints. A script made them; to change them, edit them here |
| `pause/` | The small second file that puts the mod in the pause menu |
| `tests/` | Tests that run without the game |

## Building it

You need Visual Studio 2022 with "Desktop development with C++", CMake 3.21 or newer, the [ViceHook](https://github.com/0x000NULL/vicehook) SDK (0.27.0 was used for 1.0) and `kerosene_addon.h` 1.3 from [Kerosene](https://github.com/ACDevkit/Kerosene). From this folder:

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DVICEHOOK_SDK="C:/path/to/vicehook-sdk" -DKEROSENE_ADDON="C:/path/to/kerosene-addon"
cmake --build build --config Release
```

Both files end up in `build/Release`. Kerosene is only needed to build it, not to play.

## What it does and doesn't do

- It doesn't change any of the game's files, and it doesn't use the internet.
- It only works with game version 1.0.2.1 in story mode. With any other version it changes nothing.
- It writes its settings to `TotalTrafficController\config.ini` next to the mod, and a few lines to VODKA's log.

Licenses of what it uses: [LICENSES.txt](LICENSES.txt).

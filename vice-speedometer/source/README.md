# Vice Speedometer 2.6.3: source code

This is the source code of `vicespeedo.asi` and `vicespeedomenu.asi`.

| Folder | What it is |
|---|---|
| `src/` | The mod: `plugin.cpp` (main part), `source.cpp` and `gamemem.cpp` (what the vehicle is doing), `logic.h` and `mileage.h` (settings and miles), `dial.cpp`, `craft.cpp`, `canvas.cpp` and `overlay.cpp` (the gauges), `panel.cpp` (settings menu), `page.cpp` (Kerosene), `pads.cpp` and `controls.h` (controllers and keys) |
| `pause/` | The small second file that puts the mod in the pause menu |
| `updater/` | Keeps the mod up to date: reads a signed list on the GitHub page, checks a new version's signature and hash, and puts it in place. Also the cards with messages on the screen (`toast.cpp`) |

## Building it

You need Visual Studio 2022 with "Desktop development with C++", CMake 3.21 or newer, the [ViceHook](https://github.com/0x000NULL/vicehook) SDK (0.27.0 was used for 2.6.3) and `kerosene_addon.h` 1.3 from [Kerosene](https://github.com/ACDevkit/Kerosene). From this folder:

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DVICEHOOK_SDK="C:/path/to/vicehook-sdk" -DKEROSENE_ADDON="C:/path/to/kerosene-addon"
cmake --build build --config Release
```

Both files end up in `build/Release`. Kerosene is only needed to build it, not to play.

## What it does and doesn't do

- It doesn't change any of the game's files or your save.
- At the start it asks FLIBZY's GitHub page for a newer version, and downloads it from there if there is one (`updater/`). Nothing else goes online, and nothing about the player or the game is sent. Off: `automatic=0` in `FLIBZY updates.ini`.
- It is made for game version 1.0.2.1 in story mode.
- It writes its settings and the miles to the `Speedometer` folder next to the mod, and a few lines to VODKA's log.

Licenses of what it uses: [LICENSES.txt](LICENSES.txt).

# FLIBZY's Unlocked Menu Framerate 1.1.1: source code

This is the complete source code of `menuframerate.asi`.

| File | What it does |
|---|---|
| `src/plugin.cpp` | Loads the mod, watches whether the pause menu or the map is open |
| `src/cap.cpp`, `src/cap.h` | Finds the frame rate limit of VODKA, Darner, Suspect or Victory, raises it while a menu is open, and puts it back |
| `tests/tests.cpp` | Tests that run without the game |
| `updater/` | Keeps the mod up to date: reads a signed list on the GitHub page, checks a new version's signature and hash, and puts it in place |

## Building it

You need Visual Studio 2022 with "Desktop development with C++", CMake 3.21 or newer, and the [ViceHook](https://github.com/0x000NULL/vicehook) SDK (0.27.0 was used for 1.1.1). From this folder:

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DVICEHOOK_SDK="C:/path/to/vicehook-sdk"
cmake --build build --config Release
```

The mod ends up in `build/Release/menuframerate.asi`.

## What it does and doesn't do

- It doesn't change any of the game's files.
- At the start it asks FLIBZY's GitHub page for a newer version, and downloads it from there if there is one (`updater/`). Nothing else goes online, and nothing about the player or the game is sent. Off: `automatic=0` in `FLIBZY updates.ini`.
- It only works with game version 1.0.2.1 in story mode. With any other version it changes nothing.
- It writes a few lines to VODKA's log.

# FLIBZY's Unlocked Menu Framerate

![FLIBZY's Unlocked Menu Framerate](thumbnail.png)

**[Download 1.1.1](Unlocked-Menu-Framerate-1.1.1.zip?raw=true)** · [What's new](CHANGELOG.md)

Smooth menus, even with a frame rate limit.

If you cap your framerate to keep the game steady, the pause menu and the map are stuck at that cap too. This mod lifts it while you're in them. Open the pause menu or the map and the limit goes up to your screen's refresh rate. Close it and your own limit comes right back.

## What it does

- **Smooth pause menu and map,** up to your screen's refresh rate
- **Your limit comes back by itself** when you go back to playing
- **The map moves at its normal speed**
- **Nothing to set up:** no menu, no keys. Install it and it works

## What you need

- GTA VI 1.0.2.1, offline story mode
- One of these builds of the game:
  - **VODKA Continued**, with either renderer, Native or Legacy. This is the one the mod is made on, and it includes ViceHook and VISE
  - **Darner**, **Suspect Native** (3.3.0) or **Victory NVIDIA** (1.1.0), with [VISE](https://github.com/letilav0/VISE) added. Tested with VISE 1.2.5

## How to install

1. Close the game.
2. Press **Windows + R**, paste `%LOCALAPPDATA%\VODKA\plugins` and press Enter.
3. Copy `menuframerate.asi` from the zip into that folder.
4. Start the game.

**On Darner, Suspect or Victory:** install [VISE](https://github.com/letilav0/VISE) there first. Then copy the mod's files into the `plugins` folder next to VISE's own files (`vise_core.dll`), which is inside the build's `native` folder.

**To remove it:** close the game and delete `menuframerate.asi`.

## Updates by itself

From 1.1 on, the mod keeps itself up to date. When you start the game, it looks for a newer version on [my GitHub page](https://github.com/opticaljasper-svg/FLIBZYS-GTA-mods). If there is one, the mod downloads it, checks that it really comes from me and puts it in place. You have it the next time you start the game, and your settings stay as they are.

Nothing about you or your game is sent. GitHub sees your IP address, as any website does. Don't want it? Open `FLIBZY updates.ini` in your plugins folder and change `automatic=1` to `automatic=0`. Then the mod never goes online. The version before stays in the `FLIBZY updates` folder with `.previous` at the end of its name: to go back, copy it to the plugins folder without that ending, and turn updates off.

## Good to know

- It works with a limit chosen in VODKA's **F10** menu.
- V-Sync, or a limit set in your graphics card's own settings, still counts.
- How smooth the menus get depends on what your PC can reach.
- Don't use it together with another mod that changes the menu's frame rate.
- With a version of the game or of its build that it doesn't know, it changes nothing and tells you so on the screen.

## Source code

The source code is in the [source](source) folder, with how to build it.

Fan-made, for offline story mode only. Not made or approved by Rockstar Games.

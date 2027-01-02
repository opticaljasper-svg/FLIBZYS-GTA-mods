# FLIBZY's Total Traffic Controller

![FLIBZY's Total Traffic Controller](thumbnail.png)

**[Download 1.0.3](Total-Traffic-Controller-1.0.3.zip?raw=true)** · [What's new](CHANGELOG.md)

You decide what drives around in GTA VI story mode: how busy the roads are, how much there is of each kind of vehicle, and how often you see 39 extra vehicles that the game never puts in traffic by itself.

## What it does

- **A slider for everything on the road:** traffic density, vanilla vehicles, pickups and off-road, sports and muscle, supercars, classics, work and business, motorcycles, and parked cars. From off, through normal, up to a flood
- **Mix it your way:** nothing but motorcycles, empty roads, or supercars everywhere. If you want it, you can have it
- **39 extra vehicles in traffic,** with a slider of their own: classics like the '50 Hermes and the '64 Mamba GT, supercars, pickups, work vehicles and motorcycles
- **They show up where they fit:** the expensive ones mostly in the wealthy areas, the old and rough ones in the country, and rare vehicles stay rare
- **The '92 Patriot, civilian version:** in many colors, without a military tracker. You can take it to the mod shop, and it has engine upgrades there
- **Nothin' but Patriots:** all the Patriots. All the time.
- **Missions stay the game's:** there it picks its own vehicles again. Your traffic density and parked cars still count, up to twice the normal amount

## What you need

- GTA VI 1.0.2.1, story mode, offline
- One of these builds of the game:
  - **VODKA Continued**, with either renderer, Native or Legacy. This is the one the mod is made on, and it includes ViceHook and VISE
  - **Darner**, **Suspect Native** (3.3.0) or **Victory NVIDIA** (1.1.0), with [VISE](https://github.com/letilav0/VISE) added. Tested with VISE 1.2.5
- The row in the pause menu needs VISE 0.9.8 or newer; the shortcut works without it
- Kerosene is optional. With it, the settings also appear in its menu

## How to install

1. Close the game, then unzip the download.
2. Press **Windows + R**, paste `%LOCALAPPDATA%\VODKA\plugins` and press Enter.
3. Copy `totaltrafficcontroller.asi` and `totaltrafficcontrollermenu.asi` into that folder.
4. Start the game.

**On Darner, Suspect or Victory:** install [VISE](https://github.com/letilav0/VISE) there first. Then copy the mod's files into the `plugins` folder next to VISE's own files (`vise_core.dll`), which is inside the build's `native` folder.

**To remove it:** close the game and delete those two files. Your settings are in the `TotalTrafficController` folder.

## How to use it

Open the pause menu and go to **VISE Plugins > FLIBZY's Total Traffic Controller**, or use a shortcut:

| | Open or close settings | Move and change | Select | Back |
|---|---|---|---|---|
| **Keyboard** | Home | Arrow keys | Enter | Esc |
| **PlayStation** | Hold R3 + d-pad right | D-pad | Cross | Circle |
| **Xbox** | Hold RS + d-pad right | D-pad | A | B |

You can choose other keys or buttons in the **Controls** tab. In **Test** you can park the extra vehicles in front of you, and some special ones that never come in traffic, see only the added ones, or turn on Nothin' but Patriots.

## Updates by itself

From 1.0.1 on, the mod keeps itself up to date. When you start the game, it looks for a newer version on [my GitHub page](https://github.com/opticaljasper-svg/FLIBZYS-GTA-mods). If there is one, the mod downloads it, checks that it really comes from me and puts it in place. You have it the next time you start the game, and your settings stay as they are.

Nothing about you or your game is sent. GitHub sees your IP address, as any website does. Don't want it? Open `FLIBZY updates.ini` in your plugins folder and change `automatic=1` to `automatic=0`. Then the mod never goes online. The version before stays in the `FLIBZY updates` folder with `.previous` at the end of its name: to go back, copy it to the plugins folder without that ending, and turn updates off.

## Good to know

- A change takes a minute or two of driving to show everywhere. Parked cars change on streets you haven't been to yet.
- With a kind on Max you'll see the same models more often: there are only so many of each.
- If you use another mod that changes traffic, use only one of the two.
- A '92 Patriot you drive also gets more power with the higher engine upgrades, four gears with the level 3 transmission, and its own grip with a lift kit. Keep that in mind if you use a handling mod.
- Something wrong? Put `[log]` and under it `detailed_log=1` in `TotalTrafficController\config.ini`, and the log says much more.
- With a game version it doesn't know, it changes nothing.

## Source code

The source code is in the [source](source) folder, with how to build it.

## Credits

- Places on the map: [GTA VI Landmarks Data](https://map.gtadb.org) by gtadb.org and contributors, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Reduced to positions and areas.
- VISE's plugin interface: letilav0, MIT License.

Fan-made, for offline story mode only. Not made or approved by Rockstar Games.

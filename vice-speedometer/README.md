# Vice Speedometer

![Vice Speedometer](thumbnail.png)

**[Download 2.6.3](Vice-Speedometer-2.6.3.zip?raw=true)** · [What's new](CHANGELOG.md)

Working gauges and a fully functional odometer for GTA VI story mode. Every vehicle has its own mileage, and it goes up as you drive. Twelve styles for cars, motorcycles, boats, planes, helicopters, bicycles and more.

## What it does

Vice Speedometer puts a working dashboard on your screen whenever you're in a vehicle. Cars and motorcycles, boats, planes and helicopters all have gauges made for them, and even bicycles, kayaks, canoes and the city's rental scooters have their own little display. Pick the styles you like, put them where you want, and go.

## A fully functional odometer

Every vehicle has its own mileage, and it's saved.

- **It counts as you drive.** Every tenth of a mile adds up, and on The Mechanical Vice and The Classic Vice the number wheels really roll.
- **Every vehicle is different.** Take an old beater and it may have well over 100,000 miles on it. A new car may have only a few thousand.
- **The mileage makes sense.** It depends on the vehicle's age and type: motorcycles are ridden less than cars, and supercars and military vehicles have been driven less than the rest.
- **It remembers.** Come back to a car later and its miles are where you left them, even after you close the game.
- **Your cars start fresh.** Register a car as your own and it starts again from zero, so every mile on it is yours.
- **Boats and aircraft count hours,** just like the real ones.
- Reads in miles or kilometers.

## Twelve styles

**For the road**
- **The Digital Vice:** a modern neon dial
- **The Mechanical Vice:** two gauges with needles and a rolling odometer
- **The Watch Vice:** three dials inspired by the Lexus IS300's watch-style gauges, with green digital screens
- **The Classic Vice:** chrome and walnut, straight out of the late sixties

**For motorcycles**
- **The Superbike Vice:** a clean, pale digital screen like a modern sport bike
- **The Street Vice:** a molded dash with green screens and a row of rev lights
- **The Track Vice:** a white rev counter with a needle, an amber screen and a shift light that comes on before the red line

**For everything else**
- **The Yacht Vice:** brass and navy instruments with a compass, hull condition and engine hours
- **The Pilot Vice:** a cockpit with airspeed, altitude, climb, heading and an artificial horizon
- **The Heli Vice:** a green head-up display with your heading, altitude and engine
- **The Rental Vice:** the small LED display of a rental scooter, round or wide, with speed and battery. Only on the city's electric scooters
- **The iFruit Vice:** a small smartwatch-style display with your speed and distance. Only on bicycles, kayaks and canoes

The Digital Vice and The Mechanical Vice also have their own versions for boats, planes and helicopters, with the instruments each one needs.

## Everything else it does

**What it shows**
- Speed in MPH or KPH on the road, and in knots on the water and in the air
- RPM and the current gear, matched to each vehicle
- Fuel, plus nitrous when the vehicle has it
- Turn signals, headlights, parking brake and check engine light

**A style for every vehicle**
- Choose a default style for everything
- Give all cars, all motorcycles, all boats, all planes or all helicopters a different one
- Or give one particular vehicle a style of its own

**Electric cars are different**
- CHG, ECO and POWER replace the RPM numbers
- A battery gauge replaces the fuel gauge
- A REGEN light comes on when you brake

**Make it yours**
- Change the size, position, background opacity and ten colors
- Move each gauge separately in The Mechanical Vice, The Watch Vice and The Classic Vice
- Turn off the gauges you don't want
- Choose your own key or button combo to open the settings
- Works at any resolution, including 4K and ultrawide

It hides by itself in menus, cutscenes, cinematic cameras, mod shops and Pay 'n' Sprays, while your phone is out, and when a text or a call would be behind it. In a race, the game's race info moves up when the speedometer would be in its way.

## Coming in 3.0

Version 3.0 is on the way, and it's all about the manufacturers. Different brands will get gauges of their own, including brands like Grotti, Bravado, Canis, Karin, Annis and more, so what you see on screen fits the car you're driving.

## What you need

- GTA VI 1.0.2.1, story mode, offline
- One of these builds of the game:
  - **VODKA Continued**, with either renderer, Native or Legacy. This is the one the mod is made on, and it includes ViceHook and VISE
  - **Darner**, **Suspect Native** (3.3.0) or **Victory NVIDIA** (1.1.0), with [VISE](https://github.com/letilav0/VISE) added. Tested with VISE 1.2.5
- VISE 0.9.8 or newer for the pause menu entry
- Kerosene is optional. With 0.13.5 or newer, the settings also appear in its menu.

## How to install

1. Close the game.
2. Press Windows + R, paste `%LOCALAPPDATA%\VODKA\plugins` and press Enter.
3. Copy `vicespeedo.asi` and `vicespeedomenu.asi` into that folder. If you had version 1.0, delete the old `Speedometer.asi`, but keep the `Speedometer` folder: it holds your settings and miles.
4. Start the game and get into a car.

**On Darner, Suspect or Victory:** install [VISE](https://github.com/letilav0/VISE) there first. Then copy the mod's files into the `plugins` folder next to VISE's own files (`vise_core.dll`), which is inside the build's `native` folder.

To remove the mod, delete those two files.

## How to use it

Get into a vehicle and the speedometer appears. To change it, open the pause menu and go to **VISE Plugins > Vice Speedometer**, or use a shortcut while you drive:

| | Open or close settings | Move and change | Select | Back |
|---|---|---|---|---|
| **Keyboard** | End | Arrow keys | Enter | Esc |
| **PlayStation** | Hold R3 + d-pad left | D-pad | Cross | Circle |
| **Xbox** | Hold RS + d-pad left | D-pad | A | B |

Pick styles in the **Styles** tab. Boats, planes and helicopters use your default style until you choose another one there, or The Digital Vice if your default is only for the road. The rental scooters, bicycles, kayaks and canoes always have their own.

You can keep driving or walking while the settings are open. With a mouse, you can also drag the speedometer to where you want it (press F6 first to get the pointer).

## Updates by itself

From 2.6.1 on, the mod keeps itself up to date. When you start the game, it looks for a newer version on [my GitHub page](https://github.com/opticaljasper-svg/FLIBZYS-GTA-mods). If there is one, the mod downloads it, checks that it really comes from me and puts it in place. You have it the next time you start the game, and your settings stay as they are.

Nothing about you or your game is sent. GitHub sees your IP address, as any website does. Don't want it? Open `FLIBZY updates.ini` in your plugins folder and change `automatic=1` to `automatic=0`. Then the mod never goes online. The version before stays in the `FLIBZY updates` folder with `.previous` at the end of its name: to go back, copy it to the plugins folder without that ending, and turn updates off.

## Good to know

- If the game has no fuel/battery reading for a vehicle, the mod estimates it. Any reading with a ~ is an estimate.
- After a game update, some readings may be estimated until the mod is updated.
- If you don't see the speedometer, use borderless window instead of exclusive full screen.

## Source code

The source code is in the [source](source) folder, with how to build it.

## Credits

- **VISE** by letilav0
- **ViceHook** by Ethan Aldrich
- **Kerosene** by ACDevkit and contributors
- **GTA VI NativeDB**, from ScriptHook VI (CC BY 4.0)

Fan-made mod, not made or approved by Rockstar Games.

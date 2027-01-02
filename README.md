# Sekiro Recomp for Android

An unofficial app that plays the PC version of *Sekiro: Shadows Die Twice* on Snapdragon phones and handhelds. You bring your own copy of the game. There are no game files here or in the app.

**[Download](https://github.com/Lazaer-YZY/sekiro-recomp/releases/latest)** (version 0.4.0) | [Install](INSTALL.md) | [Known issues](docs/KNOWN_ISSUES.md)

<p align="center">
  <img src="media/thor_hero.jpg" alt="Sekiro on the AYN Thor: the red maple at Fountainhead Palace" width="800">
</p>

## What you need

- Your own Steam copy of the game, version 1.06. Steam itself does not run in the app: you play offline, without achievements, and there is nothing to set up for it.
- A phone or handheld with a Snapdragon chip, 8 GB of memory and Android 11 or newer. 6 GB may work since 0.3.6, but nobody has tried a real 6 GB phone yet
- About 19 GB of free storage: 14 for the game, 5 for the app

## Install

1. Copy the whole game folder from your PC to `Games/Sekiro` on the phone.
2. Install the APK from the [release page](https://github.com/Lazaer-YZY/sekiro-recomp/releases/latest). Its SHA-256 checksum is there too.
3. Open the app and allow access to all files, so that it can read the game folder.
4. Leave the phone on the charger. The app downloads about 380 MB once, then rebuilds the game's code for your phone. The first part takes 10 to 30 minutes, and then the game starts. The rest is done in the background while you are not playing, 1 to 2.5 hours in all.

[INSTALL.md](INSTALL.md) has the details, what the app does on your phone, how to back up your save, and help when something fails.

## How it runs

| Device | Preset | Speed |
|---|---|---|
| AYN Thor (Adreno 740) | Medium: 540p upscaled to 720p, 40 fps limit | 40 fps on average in our tests: a walk, a group of enemies and three bosses |
| Galaxy S25 (Adreno 830) | High: 720p upscaled to the screen's resolution, 40 fps limit | Installs, starts and loads a save. Not measured in long play; it got hot while charging |
| Galaxy S10 (Adreno 640) | Low: 360p upscaled to 720p, 30 fps limit | About 20 fps in a boss fight, 15 in a large hall |

These are the only devices we have tried. The app picks a preset for other Adreno chips too, but those are untested. It has never run on Mali, PowerVR or Xclipse and may not start there. More in [which phones](docs/PHONES.md).

40 fps looks slightly uneven on a 60 Hz screen. You can set the limit to 30 in the Menu.

## Two screens

On a handheld with two screens, health, posture, items, combat art and ninjutsu move to the lower one. Its art is read from your own game files. This is on by default, and you can turn it off in the Menu. Tested on the AYN Thor.

<p align="center">
  <img src="media/dual_fountainhead.jpg" alt="Both screens at Fountainhead Palace: the game above, health, posture and items below" width="420">
  <img src="media/dual_idol_flame.jpg" alt="Both screens, beside an idol" width="420">
</p>
<p align="center">
  <img src="media/dual_title.jpg" alt="Both screens at the title" width="420">
</p>

## Controls and Menu

Use a controller, or the touch buttons, which you can move and resize. The Back key or Select + Start opens the Menu, with the presets, resolution, frame limit, quality and controls.

<p align="center">
  <img src="media/menu_performance.jpg" alt="The Menu: Performance" width="420">
  <img src="media/menu_secondscreen.jpg" alt="The Menu: Second screen" width="420">
</p>

## Screenshots

<p align="center">
  <img src="media/thor_gyoubu.jpg" alt="AYN Thor: Gyoubu Oniwa" width="420">
  <img src="media/thor_butterfly.jpg" alt="AYN Thor: Lady Butterfly" width="420">
</p>
<p align="center">
  <img src="media/thor_ashina.jpg" alt="AYN Thor: Ashina Outskirts" width="420">
  <img src="media/thor_hirata.jpg" alt="AYN Thor: Hirata Estate" width="420">
</p>
<p align="center">
  <img src="media/thor_fountainhead.jpg" alt="AYN Thor: Fountainhead Palace" width="420">
  <img src="media/thor_temple.jpg" alt="AYN Thor: Dilapidated Temple" width="420">
</p>
<p align="center">
  <img src="media/s10_gyoubu.jpg" alt="Galaxy S10: Gyoubu, with the touch buttons" width="560">
</p>

<sub>Taken on the AYN Thor and the Galaxy S10 with different versions and settings.</sub>

## Known issues

- An area can stutter on your first visit, while its shaders are prepared.
- Android may close the game when memory runs out, mostly while loading. Close other apps before you play.
- Once in a while the game may stop by itself. It then continues from its last save.
- Saves from the PC work: Menu > Game > Import a save.

The [full list](docs/KNOWN_ISSUES.md) has the rest. If you find something new, or if it just works on your phone, please [open an issue](https://github.com/Lazaer-YZY/sekiro-recomp/issues/new/choose) and attach the report from Menu > Advanced > Save report. Never attach game files.

## Credits

The app is a changed version of [Winlator-Ludashi](https://github.com/StevenMXZ/Winlator-Ludashi) by StevenMXZ. The game's code is rebuilt by a changed version of the [Bloodborne Android Rebuild Tool](https://github.com/ducvd89/Bloodborne-android-rebuild-tool) by [ducvd89](https://github.com/ducvd89). The touch controls come from [Lost Odyssey Recomp](https://github.com/freefrank/LostOdysseyRecomp) by freefrank, and a few small parts from [Bloodborne-Android](https://github.com/ducvd89/Bloodborne-Android), also by ducvd89. Wine, changed versions of [FEX](https://github.com/FEX-Emu/FEX) and [DXVK](https://github.com/doitsujin/dxvk), and Mesa's Turnip driver run the game. All the others are in the [notices](THIRD_PARTY_NOTICES.md).

None of them made this app or supports it, so please report problems here.

## Source and licence

Our code and patches are in this repository, under the [GNU GPL 3.0](LICENSE). The other parts keep their own licences. [BUILDING.md](docs/BUILDING.md) explains how the parts fit together and how to build the app.

*Sekiro: Shadows Die Twice* belongs to FromSoftware, Inc. and is published by Activision outside Japan. This project is not affiliated with them or with Valve.

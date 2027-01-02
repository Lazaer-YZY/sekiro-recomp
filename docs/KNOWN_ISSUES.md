# Known issues

What we know of, worst first. When the game stops, it goes on from its last save: what you did since then is lost, nothing else. We have not seen a damaged save from any of these.

## The game stops or stands still

- **Android closes the game while a save or an area loads,** mostly with many other apps open or on phones with 8 GB or less. Close other apps before you start. When less than 4 GB is free at the start, the app uses smaller textures to avoid it. It can still happen.
- **The game ends right after "Continue"** without a message. It was seen in 3 of 161 starts on the AYN Thor before we repaired the most likely cause, and in none of about 290 starts since. Android can still close the game for lack of memory at the same moment (first point above); that happened in 3 of those 290 starts. In many of the 290 a tool that frees memory was running on our device; without one it may happen more often. To a player both look the same.
- **A loading screen that never ends** was seen once on a Galaxy S10. The likely cause is repaired. If it happens: swipe the app away and start again.
- **The game may stop once in a long while during play,** by a fault in its own drawing code. We saw this once, on a PC, and not on a phone so far.
- **After "Quit Game" the game can, rarely, stop with an error while it closes.** The app may then say "The game stopped unexpectedly"; you can close that screen. Seen once, on a Galaxy S10, in 13 recorded full quits on a PC and on phones. This fault (another one than the drawing fault above) also stopped the game once on a PC, during a loading screen. The cause is not known yet. Your save should not be touched by it: after that stop on the S10, "Continue" went on at the same place.
- **If the game stops again and again at the same place,** try once with Menu > Performance > "Recompiled code (AOT)" set to Off. The game is slower then, but it tells us where the fault is. The app does not do this by itself.
- **The first start without internet** cannot finish. Connect and start again.
- **"The GPU stopped responding":** the phone's graphics driver failed. Start again, with a lower preset if it comes back.

If one of these hits you, please send a report (Menu > Advanced > Save report): these are the reports that help most.

## Speed and stutter

- **The picture is wrong, flickers or stays black:** open the Menu, Advanced, set "Display method" to DisplayX or, if that does not help, to Classic, and restart. If you cannot reach the Menu, send us a [report](https://github.com/Lazaer-YZY/sekiro-recomp/issues). DisplayX was tried on an AYN Thor and a Galaxy S10, "Direct" (new in 0.4.0, on by itself on Adreno 7xx) in long tests only on the AYN Thor.
- **The first visit to an area stutters** while shaders are prepared. Later visits are smoother. The app prepares more than 800 of them at the first start (about 1,000 at Low on Adreno 6xx chips), which takes about a minute on a Galaxy S10; what is not among them still stutters once. In our one test of this, the opening of a boss fight on the AYN Thor at High, new smoke and spark effects caused no hitch. Loading an area still gave some slow frames. Medium and Adreno 8xx phones were not part of that test.
- **The frame limit is not reached everywhere.** In our tests the AYN Thor averaged 40 fps on a walk, against a group of enemies and in three boss fights, with up to 4 frames in 100 late; in our newest test of a boss fight, with 0.4.0, it was 7 to 8 in 100. Heavier places can be slower, and we have not measured long sessions at 40 fps. The Galaxy S10 stays well below its 30. See [which phones](PHONES.md).
- **40 fps looks slightly uneven on a 60 Hz screen,** even when it is held. Set the limit to 30 if it bothers you (Menu > Performance > Frame rate).
- **High on Adreno 8xx phones is new and not measured.** If the game is slow or the phone gets hot, choose Medium.
- **Travelling and dying** freeze the picture for a moment before the loading screen (about a quarter of a second on the AYN Thor).

## Picture

- The dark background of tutorial windows covers only the 16:9 middle on wider screens.
- Low and Medium use the game's own quality settings at Low (High uses Medium), and the Low preset shows no shadows. You can raise single settings in the Menu (Quality), at a cost.
- At Low, GSR 2 can show fine dots; SGSR (the preset's own choice) does not.

## Settings

- When you leave the game's own graphics options, the game may write four of our preset's values back to values it knows. Choose the preset in our Menu again if the picture or the speed changed.

## Not there, or not tried

- **Saves for the PC:** "Export for the PC" writes your own Steam number into the copy. We have not tried such a file with the real game on a PC yet, so keep a copy of the save you have there.
- **No online functions and no achievements.** The app is offline on purpose.
- **SD cards:** the game should run from one, but this was only tried with Android's virtual test card.
- **Mods:** the app looks for common mod files, but no real mod was tried. Reports with mods: please say so, and try without them first.
- **Controller vibration** was never confirmed on a phone.
- **Winlator's own screens** (behind "Advanced") are still in the app. Changes there can stop the game from starting. Some of their links lead to the Winlator-Ludashi project: please do not report this app's problems there.

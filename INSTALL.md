# Install and first start

Plan about an hour, most of it waiting. Keep the phone on the charger, on Wi-Fi and not under a pillow: the first start makes it work hard. What the app reads, downloads and writes is listed in [section 9](#9-what-the-app-does-on-your-phone).

## 1. What you need

- **Your own copy of the PC game** *Sekiro: Shadows Die Twice* from Steam, **version 1.06** (the last one; Steam installs it by itself). About 14 GB. Other versions were never tried.
- **An arm64 phone or handheld with Android 11 or newer.** Tested: Android 12 (Galaxy S10) and Android 13 (AYN Thor). Best with a Snapdragon chip (Adreno graphics): see [which phones](docs/PHONES.md).
- **8 GB of memory or more.** 8 GB works, but it is close to the limit: close other apps first. With 6 GB the app uses smaller textures and the Low preset. That worked on an 8 GB phone with the extra memory taken away; nobody has tried a real 6 GB phone yet.
- **Free storage: about 14 GB for the game and 5 GB for the app** (our estimate: download, rebuilt code, caches).
- For the first start: internet, about 380 MB. Without it the first start cannot finish; later starts need none.

## 2. Copy the game to the phone

1. On the PC, open the game's folder: in Steam, right-click the game > Manage > Browse local files. It holds `sekiro.exe`, `Data1.bdt` to `Data5.bdt` with their `.bhd` files, and the folders `movie` and `sound`.
2. Copy the **whole folder** to the phone, for example to `Games/Sekiro` in the internal storage, by USB cable or with a memory stick.

Do not rename or leave out files. An SD card should work too, but nobody has tried it with a real card yet; the internal storage is faster.

## 3. Install the app

1. On the phone, download the `.apk` from the [latest release](https://github.com/Lazaer-YZY/sekiro-recomp/releases/latest).
2. Open it. Android asks whether your browser or file manager may install apps: allow it.
3. Google Play Protect may stop and ask to scan the app, because it does not come from the Play Store. Let it scan; after that you can install it. The release page gives the file's SHA-256, so that you can check that you have the right one.

## 4. First start

1. Start **Sekiro Recomp** and **allow access to all files** when Android asks. Some phones show a list of apps ("All files access") instead of a question, for example a Samsung with Android 12: switch on "Sekiro Recomp" there, then go back. Without this the app cannot read your game folder.
2. **Your `sekiro.exe`:** the app finds the game by itself when it lies in `Games/Sekiro` or `Sekiro`, in the internal storage or on an SD card. If it does not find it, it asks: choose the `sekiro.exe` in the folder you copied.
3. **Let it download** its Windows runtime (about 380 MB, once). On mobile data the app asks first. A stopped download goes on where it stopped.
4. **Let it rebuild the game's code.** The first part takes 10 to 30 minutes, depending on the phone (15 on a Galaxy S10). Then the game starts by itself, if you stayed on that page; if you left it, open the app again. The rest is done in the background while you are not playing: one to two and a half hours in all, depending on the phone. It is quickest on the charger. On battery it runs too, and waits below about 20 to 30 %, or while the phone is warm. Until it is done, a small line at the top right of the game says so (Menu > Game hides it). The notification shows the progress and has a Stop button; after Stop it goes on the next time you have played. After you quit the game it can also wait up to ten minutes for free memory.
   "Play now" starts at once, but the game runs slower until the first part is done.
5. The first minutes in the game can stutter while the phone prepares its shaders. Each new area stutters on the first visit and is smoother after that.

**Tip:** in the game's own Settings > Network Settings, set Launch Settings to **Offline Mode**. That should save some notices at every start (seen on a PC).

## 5. Playing

- **Menu:** the Back key, or Select + Start on a controller. There you find the preset (Auto picks one for your phone), the resolution, the upscaler, the frame limit and the controls. Some rows apply only at the next start; the Menu says so and offers to restart.
- **Presets:** Low is limited to 30 fps, Medium and High to 40. For a more even picture, or a cooler phone, set Menu > Performance > Frame rate to 30.
- **Fill screen** is on by itself at Medium and High when the screen is wider than 16:9: the game fills it, and its bars and icons stay in the 16:9 middle. You can switch it off in Menu > Image, or on by hand on tablets and unfolded phones (not tried there).
- **Two screens:** when the app finds a second screen, it shows vitality, posture, items, combat art and ninjutsu there and hides them on the main screen. To have them back on top, switch off "Hide HUD on main screen" in Menu > Second screen.
- **Touch controls** hide while a controller is connected. "Edit layout" moves and sizes the buttons.
- **Quit Game** in the game's own menu closes the app. Swiping the app away ends the game too; the game goes on from its last save.

## 6. Saves

- The save lives in the app. **Uninstalling the app deletes it.**
- **Bring your save from the PC:** copy `S0000.sl2` from `%APPDATA%\Sekiro\<your Steam number>` to the phone, then Menu (Back key) > Game > **Import a save**. It works with a save of any Steam account: the game ties a save to a Steam number, and the app puts its own number into the copy. The game restarts, and Continue loads it. The save you had before goes to `saves/backup` in your game folder.
- **Keep a copy, or move to another phone:** Menu > Game > **Export the save**, and **Import a save** on the other phone.
- **Take it back to the PC:** Menu > Game > **Export for the PC**. It asks for your Steam number (the name of the folder above) and puts it into the copy. On the PC, close the game, keep a copy of your old `S0000.sl2`, and put the new one in its place. Steam's cloud may bring the old one back: switch it off for the game while you do this.
- At every start the app also copies your save to `saves/export/S0000.sl2` in your game folder.

## 7. When something fails

| What you see | What to do |
|---|---|
| "... has no Data*.bdt files" | Choose the `sekiro.exe` inside the complete game folder, not a copy of the exe alone |
| "This version of sekiro.exe is not supported" | Your `sekiro.exe` is another version than 1.06 from Steam. Let Steam check the game's files (Properties > Installed Files > Verify) and copy it again. If the message stays, open an issue, without attaching the file |
| The download does not work | Try again on Wi-Fi. If a link is gone, the app says which file and lets you pick it yourself ("Pick the files"); only the right file is accepted |
| "... of free memory needed" before the rebuilding | Close other apps and try again. For the part in the background: Menu > Game > "Try again"; it goes on where it stopped |
| "The GPU stopped responding" | Start again; choose a lower preset if it comes back |
| "The game stopped unexpectedly" | Restart. If it happens again, choose Save report on that screen |
| "The phone ran out of memory", or the game was closed while an area was loading | Android closed it to free memory. Close other apps before you play |

**To report a problem:** Menu > Advanced > **Save report**. It writes a text file to the `reports` folder in your game folder, and sends nothing. The app tries to blank out Steam numbers, mail addresses and network addresses in it. Please read it before you attach it to an [issue](https://github.com/Lazaer-YZY/sekiro-recomp/issues/new/choose).

## 8. Updates and removing it

- Install a newer version over the old one: saves, settings, the download and the rebuilt code stay. When a new version can build faster game code, as 0.4.0 does, Menu > Game offers "Rebuild": press it once and quit the game. It is built in the background, and until that is done the old code is used.
- To remove it: copy your save first (section 6), then uninstall the app. Your game folder stays as it is, with the added folders `saves` and `reports`.

## 9. What the app does on your phone

- It asks for access to all files, because the game stays in the folder you copied and is read from there.
- It downloads about 380 MB once: Wine, a small Linux system, graphics drivers and Microsoft's Direct3D helper files. They come from the GitHub pages that Winlator-Ludashi itself uses. A file with the wrong checksum is refused. The [notices](THIRD_PARTY_NOTICES.md) have the list.
- It works on its own copy of your `sekiro.exe`, changed so that the game starts without Steam. Your file stays as it is. The app does not contact Steam and does not know your account. [BUILDING.md](docs/BUILDING.md#how-the-parts-fit-together) says how this works.
- It rebuilds the game's code and keeps the result in its own storage.
- On a device with two screens it reads the pictures and the lettering for the lower screen out of your game files, once, and keeps them in its own storage.
- It adds two folders to your game folder: `saves` (copies of your save) and `reports` (only when you make a report). If the game is on a card the app may not write to, `saves` goes to `Games/Sekiro` in the phone's own storage.

Our part of the app needs no account and sends nothing about you or your phone. It goes online only for that download. Winlator's own screens, which you can still reach under "Advanced", are not our work, and we have not checked what they contact.

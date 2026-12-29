# Which phones

The app has been measured on two devices and played on a third. For all other chips the table only says what Auto picks and what we expect. Reports help, also "it just works".

| Graphics chip | Chips (examples) | State | What we know |
|---|---|---|---|
| **Adreno 740** | Snapdragon 8 Gen 2 | **tested** (AYN Thor, Android 13) | Medium, limited to 40 fps: 40 fps on average in a walk and in a boss fight. The device the app is made on |
| **Adreno 640** | Snapdragon 855 | **tested** (Galaxy S10, Android 12, 8 GB) | Low, limited to 30 fps: about 20 fps walking and in a boss fight, about 15 in a large hall. Playable for the patient; the graphics chip is the limit and memory is tight |
| Adreno 730, 735, 750 | Snapdragon 8 Gen 1, 8s Gen 3, 8 Gen 3 | not tested | same family and driver as the Adreno 740; Auto picks Medium |
| Adreno 702 to 722 | Snapdragon 4, 6 and 7 class | not tested | Auto picks Low |
| Adreno 650, 660 and other 6xx | Snapdragon 865, 870, 888 and others | not tested | same driver as the Adreno 640; Auto picks Low |
| **Adreno 830** | Snapdragon 8 Elite | **played** (Galaxy S25) | an earlier version (0.2.4, not public) ran well there, at its own settings; nobody took figures. Auto now picks High, limited to 40 fps: **not measured yet,** neither the speed nor how warm the phone gets. If it is too much, choose Medium |
| Other Adreno 8xx | Snapdragon 8 Elite Gen 5 and others | not tested | Auto picks High |
| Mali, PowerVR, Xclipse | Dimensity, Tensor, Exynos | **never run** | the app uses the phone's own driver there. It may show errors or not start. We have no such device |

**Memory:** 8 GB is the least we have tried. **Android:** 11 or newer; tried on 12 and 13. (The app also installs on 9 and 10, but nobody has tried it there.) **32-bit phones:** not possible.

## What Auto picks

| Chip | Preset | Picture | Limit | Fill screen (only on screens wider than 16:9) |
|---|---|---|---|---|
| Adreno 8xx | High | 1280x720, upscaled with GSR 2 to the screen's own resolution | 40 fps | on |
| Adreno 7xx from 723 up | Medium | 960x540, upscaled with GSR 2 to 1280x720 | 40 fps | on |
| Adreno 6xx, 702 to 722, Mali, PowerVR | Low | 640x360, upscaled with SGSR to 1280x720, no shadows | 30 fps | off |
| Xclipse, and chips the app does not know | Safe | 1280x720 without upscaling, the game's low quality with shadows | 30 fps | off |

Whatever you set yourself in the Menu stays.

**40 fps on a 60 Hz screen** is not perfectly even: 40 does not divide into 60, so some pictures stay on the screen twice as long as others. With 30 every picture stays equally long. We recommend a 60 Hz screen setting all the same: one test at 120 Hz ended with a hanging screen, and the cause is not known.

**Heat and battery:** the game keeps a phone busy, and 40 fps more than 30. If the phone gets hot, set the limit to 30 in the Menu.

## Where the numbers come from

Our own runs, on a charged device. "Late" means that a frame took longer than 33 milliseconds; at 40 fps the goal is 25.

- **AYN Thor, walk at 40 fps:** four times 94 seconds in a late area, version 0.2.4 as installed with the limit set to 40 (this version does that by itself): 40.0 fps, 0.16 to 0.40 % of the frames late, none over 50 milliseconds.
- **AYN Thor, boss fight at 40 fps:** five fights of 5 to 20 minutes with Gyoubu, with a test build of the same parts in which the player cannot die: 40 fps on average, 1.1 to 2.3 % of the frames late.
- **AYN Thor, long session:** 55 minutes with eleven boss fights, travels and deaths, but at 30 fps: no slower at the end than at the start.
- **AYN Thor, loading:** 6 to 7 seconds for most travels and for a Continue, about 27 seconds into a large late area.
- **Galaxy S10 (Low, limit 30):** Gyoubu's arena 19 to 20 fps, the dojo hall in the castle about 15. The walk (20 fps) is from an older version.

**Not measured at 40 fps:** groups of enemies, bosses with many effects, and an hour of play in one go. These are a few places in a large game; in heavier ones, or in a warm room, it can be less.

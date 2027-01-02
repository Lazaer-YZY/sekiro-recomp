# Which phones

The app has been measured on two devices and played on a third. For all other chips the table only says what Auto picks and what we expect. Reports help, also "it just works".

| Graphics chip | Chips (examples) | State | What we know |
|---|---|---|---|
| **Adreno 740** | Snapdragon 8 Gen 2 | **tested** (AYN Thor, Android 13) | Medium, limited to 40 fps: averaged 40 fps on a walk, against a group of enemies and in three boss fights. The device the app is made on |
| **Adreno 640** | Snapdragon 855 | **tested** (Galaxy S10, Android 12, 8 GB) | Low, limited to 30 fps: about 20 fps walking and in a boss fight, about 15 in a large hall. Playable for the patient; the graphics chip is the limit and memory is tight |
| Adreno 730, 735, 750 | Snapdragon 8 Gen 1, 8s Gen 3, 8 Gen 3 | not tested | same family and driver as the Adreno 740; Auto picks Medium |
| Adreno 702 to 722 | Snapdragon 4, 6 and 7 class | not tested | Auto picks Low |
| Adreno 650, 660 and other 6xx | Snapdragon 865, 870, 888 and others | not tested | same driver as the Adreno 640; Auto picks Low |
| **Adreno 830** | Snapdragon 8 Elite | **played** (Galaxy S25) | an earlier version (0.2.4, not public) ran well there. Auto picks High, limited to 40 fps. 0.4.0: 39 fps on average over a few minutes in the first area, and the battery reached 43.5 °C after about 20 minutes of starts and tests on the charger. Long play is **not measured.** If the phone gets too warm, choose Medium |
| Other Adreno 8xx | Snapdragon 8 Elite Gen 5 and others | not tested | Auto picks High |
| Mali, PowerVR, Xclipse | Dimensity, Tensor, Exynos | **never run** | the app uses the phone's own driver there. It may show errors or not start. We have no such device |

**Memory:** 8 GB is the least we have tried on a real phone. For 6 GB we took the extra memory away from the Galaxy S10: 0.3.5 was closed while loading, 0.3.6 played three rounds of six loads and two boss fights each. If you have a 6 GB phone, please tell us how it goes. 4 GB is not enough. **Android:** 11 or newer; tried on 12, 13 and 16. (The app also installs on 9 and 10, but nobody has tried it there.) **32-bit phones:** not possible.

## What Auto picks

| Chip | Preset | Picture | Limit | Fill screen (only on screens wider than 16:9) |
|---|---|---|---|---|
| Adreno 8xx | High | 1280x720, upscaled with GSR 2 to the screen's own resolution | 40 fps | on |
| Adreno 7xx from 723 up | Medium | 960x540, upscaled with GSR 2 to 1280x720 | 40 fps | on |
| Adreno 6xx, 702 to 722, Mali, PowerVR | Low | 640x360, upscaled with SGSR to 1280x720, no shadows | 30 fps | off |
| Xclipse, and chips the app does not know | Safe | 1280x720 without upscaling, the game's low quality with shadows | 30 fps | off |

Whatever you set yourself in the Menu stays.

**40 fps on a 60 Hz screen** is not perfectly even: 40 does not divide into 60, so some pictures stay on the screen twice as long as others. With 30 every picture stays equally long. On a 120 Hz screen 40 divides evenly. Our AYN Thor now runs at 120 Hz and has woken more than 70 times without trouble. Before that its screen hung once, probably because a test had changed the refresh rate while the screen was off. If you change it, do it with the screen on.

**Heat and battery:** the game keeps a phone busy, and 40 fps more than 30. In fights at 40 fps the whole AYN Thor used 7 to 10 W, measured on the cable. If the phone gets hot, set the limit to 30 in the Menu.

## Where the numbers come from

Our own runs, on a charged device. "Late" means that a frame took longer than 33 milliseconds; at 40 fps the goal is 25.

- **AYN Thor, walk at 40 fps:** four times 94 seconds in a late area, version 0.2.4 as installed with the limit set to 40 (this version does that by itself): 40.0 fps, 0.16 to 0.40 % of the frames late, none over 50 milliseconds.
- **AYN Thor, a group of bandits at 40 fps:** 40.0 fps, 0.7 and 3.0 % of the frames late. With the faster processor cores slowed by 11 to 12 %: 0.6 and 0.9 %.
- **AYN Thor, bosses at 40 fps, with the cores slowed like that:** 40.0 fps. Late frames: Gyoubu 0.6 and 0.9 %, Divine Dragon 0.35 % twice, True Monk 0.2 % in a single start. In the last test builds before 0.3.0, with the cores not slowed, Gyoubu had 1.1 to 3.8 %.
- **These fights were test starts** with the parts of version 0.3.0 and the second screen off. The player could not die and only guarded.
- **AYN Thor, Gyoubu with 0.4.0 as installed,** at the preset's own settings and with nothing slowed: 40.0 fps, 7.2 and 7.8 % of the frames late, the slowest 1 % at 27 to 29 fps, about 8.3 W. 0.3.4 in the same test: 12.7 and 13.5 % late, 25 fps, 8.5 W. These are more late frames than in the older tests above, which ran under other conditions.
- **AYN Thor, 0.4.0 in one go:** about 40 minutes with 25 loads and eight fights with Gyoubu: 40.0 fps in each fight, no slower at the end.
- **AYN Thor, long session:** 55 minutes with eleven boss fights, travels and deaths, but at 30 fps: no slower at the end than at the start.
- **AYN Thor, loading:** 6 to 7 seconds for most travels and for a Continue, about 27 seconds into a large late area.
- **Galaxy S10 (Low, limit 30):** Gyoubu's arena 19 to 20 fps, the dojo hall in the castle about 15. The walk (20 fps) is from an older version.

**Not measured at 40 fps:** an hour of play in one go, a warm room, the later phases of a boss, a player who attacks, and High on Adreno 8xx. These are a few places in a large game, and heavier ones can be slower.

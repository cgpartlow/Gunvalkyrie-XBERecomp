<div align="center">

# Gunvalkyrie - XBE Recomp

**The 2002 Xbox jetpack shooter, running natively on your PC.**

Widescreen and ultrawide. High frame rates. Strafing. Keyboard and mouse.

[![Latest release](https://img.shields.io/github/v/release/cgpartlow/Gunvalkyrie-XBERecomp?style=for-the-badge&color=c8963c)](../../releases)
[![Downloads](https://img.shields.io/github/downloads/cgpartlow/Gunvalkyrie-XBERecomp/total?style=for-the-badge&color=c8963c)](../../releases)
![Windows 64-bit](https://img.shields.io/badge/Windows-64--bit-001144?style=for-the-badge)
![Linux 64-bit](https://img.shields.io/badge/Linux-64--bit-001144?style=for-the-badge)
[![MIT license](https://img.shields.io/badge/License-MIT-001144?style=for-the-badge)](LICENSE)

[**Download**](../../releases) · [**Install**](#installation) · [**What's new**](#whats-new-in-101) · [**Features**](#features) · [**Settings**](#settings) · [**Build**](#building) · [**Report a bug**](../../issues)

<img src="docs/media/hero.jpg" alt="A boss fight in widescreen: boosting toward a winged boss through a burst of flame" width="100%">

</div>

An unofficial native port of the original Xbox version of Gunvalkyrie (Smilebit, 2002), made by static recompilation with TGP482's [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp). It is not an emulator: the game's x86 code is translated to C++ ahead of time and built as a 64-bit Windows program, with an experimental Linux one beside it. It draws with Direct3D 12 (or, for testing, Vulkan) and plays sound through XAudio2.

> [!NOTE]
> This project does not include any game assets or game code. You must provide the files from your own legally acquired copy of the game to build or play. The recompiled code is built on your PC from your own copy.

## At a Glance

| | Original Xbox | This port |
|---|---|---|
| **Picture** | 4:3 | 4:3, 16:9, 21:9 and 32:9, with more of the world at the sides |
| **Frame rate** | Up to 60 | Up to your monitor's refresh rate, at the game's normal speed |
| **Resolution** | 640 x 480 | Your display's, with a render scale setting |
| **Anti-aliasing** | None | FXAA, SMAA and MSAA up to 8x |
| **Movement** | Left stick turns | Left stick turns, or strafes |
| **Aiming** | View springs back to the middle | The same, or the view stays where you leave it |
| **Keyboard and mouse** | No | Yes, in play and in the menus, and every key can be changed |
| **Menus and HUD** | Original art | Original, or upscaled 4x on your own PC |

## Showcase

### Widescreen and Ultrawide
In play, the 3D shows more at the sides at the same height, with nothing stretched or cropped, and the HUD moves out to the edges of the screen. The same spot in all three shapes:

<table>
<tr><td align="center"><b>4:3, as on the Xbox</b></td><td align="center"><b>16:9</b></td></tr>
<tr>
<td width="43%"><img src="docs/media/aspect_4x3.jpg" alt="The original 4:3 picture: one insect ahead"></td>
<td width="57%"><img src="docs/media/aspect_16x9.jpg" alt="The same spot in 16:9: a second insect is in view on the right"></td>
</tr>
<tr><td colspan="2" align="center"><b>21:9 ultrawide</b></td></tr>
<tr><td colspan="2"><img src="docs/media/aspect_21x9.jpg" alt="The same spot in 21:9, with the canyon walls in view on both sides" width="100%"></td></tr>
</table>

### Strafing
The original has no strafe: the left stick turns you. Here you can move any way at full speed while you keep facing your target. The keyboard and mouse play this way from the start; for a controller, turn on **CONTROLS > MODERN CONTROLS** and set **LEFT STICK** to **STRAFE**.

<div align="center">
<img src="docs/media/strafe.gif" alt="Kelly strafes left and right, firing, while she keeps facing the insects" width="80%">
</div>

### Settings Without Leaving the Game
Press **F1**, or **Back + Start** on a controller, for the quick menu. The game pauses, and every change is applied and saved as you make it.

<div align="center">
<img src="docs/media/quick_menu.jpg" alt="The quick menu's graphics page over a paused stage" width="80%">
</div>

### Upscaled UI
Menus, HUD, briefings and text, sharp at any resolution, made on your own PC from your own copy of the game. Build it once with **GRAPHICS > BUILD UPSCALED UI**. A close-up of the hub's menu:

<table>
<tr><td align="center"><b>Original</b></td><td align="center"><b>Upscaled</b></td></tr>
<tr>
<td width="50%"><img src="docs/media/ui_original.jpg" alt="The hub's menu as the game has it: soft letters"></td>
<td width="50%"><img src="docs/media/ui_upscaled.jpg" alt="The same menu upscaled: sharp letters"></td>
</tr>
</table>

## What's New in 1.0.3

**New**
- **Add to Steam** from the quick menu, on Windows and with Linux Native, with artwork made from your own copy of the game. See [Add to Steam](#add-to-steam).
- **Exit Game** in the quick menu. Both are on its new **SYSTEM** page, where the updates are now too.
- **Linux Native** updates itself and builds the upscaled UI, as on Windows.

**Changed**
- New Steam artwork, in the Linux Proton launcher too: the painting from the game's box, and Kelly and Saburouta together.

**Fixed**
- The first start on Windows could stop with "Setup failed" on a PC without Microsoft's Visual C++ runtime.

<details>
<summary><b>What was new in 1.0.2</b></summary>

**Fixed**
- Loading screens could flicker as they came up.

</details>

<details>
<summary><b>What was new in 1.0.1</b></summary>

**New**
- **Linux Native** (experimental): the game as a Linux program, without Wine or Proton. See [Linux Native](#linux-native).
- **Linux Proton launcher**: choose whether Steam goes straight into the game or opens the launcher first.
- **Vulkan renderer**: pipelines are prepared at the start, as with Direct3D 12, for fewer stutters.

**Changed**
- **Saves** are in a `saves` folder beside the game. Yours are moved there the first time you start this version. See [Your Saves](#your-saves).

**Fixed**
- The SEGA logo was smeared over a purple background with the upscaled UI on.
- Naglfar's Pit's water could turn black on the first visit, or after changing the render scale or MSAA there.
- Naglfar's Pit's water had a grid of squares with the Vulkan renderer at render scales above 100%.
- Save times were in UTC instead of your local time.

</details>

<details>
<summary><b>What was new in 1.0.0</b></summary>

**New**
- **Updates**: the port can check for new versions and install them. It asks first.
- **Quick menu**: a new look, built like the game's own menus.
- **Mouse in the game's menus**: point, click and scroll.
- **A and D** can strafe or turn the character.
- **God mode**: no damage and endless energy, under DEBUG.
- **Async shaders**: the game keeps running while a new shader is made, instead of stopping for it.
- **Sharper upscaled UI**: the words are drawn again from the game's own typeface.
- **MSAA** works with the Vulkan renderer too.
- **Pause in background** and a choice of **monitor**, both under DISPLAY.
- **Sound** is closer still to the console's, with TGP482's new audio engine.

**Changed**
- Cutscenes fill the width of the screen by default, with nothing cut off. **CUTSCENE ZOOM: FILL SCREEN** still fills all of it.
- Frame rates above 60 take less work from the graphics card (Direct3D 12).
- The 5.1 subwoofer setting is on the SOUND page. The other switches for comparing the sound are only in the settings file now.

**Fixed**
- A crash that could happen while a stage was loading.
- The insertion machine's electricity could go silent partway through.
- Faint squares on the water in Naglfar's Pit as its ripples died away.
- Uneven frame pacing above 60 fps when the graphics card is working hard.
- Cutscene zoom did nothing with the Vulkan renderer.
- With modern controls, turning on the spot could walk the character in a circle.
- A bumped mouse no longer takes over from a controller.
- Fine-step mouse wheels and touchpads missed notches.
- Upscaled UI did not show with replacement textures off.
- A cancelled or failed UI upscale no longer loses the one you had.
- Shader lists cut short by a crash repair themselves.
- Stage select stopped working after returning from a stage.

</details>

## Installation
The latest version can be downloaded from the [Releases](../../releases) page. There are three downloads:

| | Download | Best for |
|---|---|---|
| **Windows** | `Gunvalkyrie-XBERecomp.v1.0.3.zip` | Windows PCs |
| **Linux Proton** | `Gunvalkyrie-XBERecomp-Linux-Proton.tar.gz` | Steam Deck and Linux, with every feature. Start here if you're not sure. |
| **Linux Native** (experimental) | `Gunvalkyrie-XBERecomp-Linux-Native.v1.0.3.tar.gz` | Trying the game on Linux without Wine or Proton |

### Windows
1. Extract the zip anywhere you like.
2. Put your game files in the `assets` folder: a disc image (`.iso`), or the extracted files, `default.xbe` with the `data` and `Media` folders beside it.
   Or keep the game where it is: if `assets` has no game, a box says so, with **Browse...** to choose the disc image or the `default.xbe` of the extracted files (the place is kept in `settings.toml` as `game_path`), **Try Again** after putting the game in `assets`, and **Exit**. `assets` is always looked in first.
3. Run `Gunvalkyrie.exe`. The first start compiles the game's code for your PC behind a progress window. This only happens once.

### Linux Proton
`Gunvalkyrie-XBERecomp-Linux-Proton.tar.gz` on the [Releases](../../releases) page has a launcher that installs the port, gets [GE-Proton](https://github.com/GloriousEggroll/proton-ge-custom) for it and updates both. Steam is not needed, and a controller works all of it.

1. Extract it anywhere you like and run `Gunvalkyrie`.
2. Choose **INSTALL**, then **PLAY**.
3. The first time, a box says there is no game yet: choose **Browse...** and show it your disc image (`.iso`) or `default.xbe`. Your own folders are under `Z:`.

**Latest** follows new GE-Proton releases. If one gives you trouble, pick an older one from the list. The port, its settings and your saves are in `~/.local/share/xbe-recomp/games/gunvalkyrie`, or wherever you choose under **Install folder**: an installed game is moved there, saves and all.

**ADD TO STEAM**, on the **STEAM** tab, puts the game in your Steam library, for the Steam Deck's Gaming Mode. Restart Steam to see it. Under **Steam starts**, choose whether Steam goes straight into the game or opens the launcher first. Its artwork is made on your PC from your own copy of the game, so press **PLAY** and choose your game first. If you'd rather have [SteamGridDB](https://www.steamgriddb.com)'s, save your own free key in the launcher first. Artwork you have set yourself is kept. **REMOVE FROM STEAM** takes the game out again.

Not using Steam? **CREATE SHORTCUT** puts the game on your desktop and in your menu. It starts the game directly, without the launcher.

**UNINSTALL** removes the port and its Wine prefix. Your saves, settings and game files stay in the install folder for the next time.

If something goes wrong, the details are in `launcher.log`, beside `Gunvalkyrie`. The launcher needs SDL2, curl, tar and Python 3, and `kdialog` or `zenity` for **CHOOSE...**. Steam installed as a Flatpak is not supported.

### Linux Native
This download is the game as a Linux program. It is new and experimental: if it gives you trouble, use Linux Proton.

1. Extract it anywhere you can write to.
2. Put your game files in the `assets` folder, as on Windows, or choose them when the game asks.
3. Run `Gunvalkyrie`. The first start compiles the game's code, which takes a minute or two.

It draws with Vulkan alone and needs a graphics card with Vulkan 1.3, and Ubuntu 22.04, Debian 12 or newer (glibc 2.35). From 1.0.3 it updates itself and builds the upscaled UI, as on Windows; both download through the system's libcurl, which nearly every distribution has. To play it in Gaming Mode, see [Add to Steam](#add-to-steam).

### Add to Steam
From 1.0.3, on Windows and with Linux Native: open the quick menu (**F1**, or **Back + Start**), go to **SYSTEM > STEAM** and choose **ADD**. Restart Steam to see the game in your library. If it isn't there, close Steam completely, start the game from its folder and add it again.

- Its artwork is made on your PC from your own copy of the game. Artwork you have set yourself is kept.
- If you move the game to another folder, start it there and choose **UPDATE**.
- **REMOVE** takes the game out again.
- Your other non-Steam games are left as they are, and the list as it was is kept beside it as `shortcuts.vdf.bak`.

With Linux Proton, use the launcher's **STEAM** tab instead. On Linux, Steam installed as a Flatpak is not supported.

### Your Saves
Saves are in the `saves` folder beside the game. Copy that folder to back them up or take them to another PC.

Before 1.0.1 they were in `hdd\E`. The game moves them to `saves` the first time it starts, and never replaces a save that is already there. If you put a new version in a new folder, copy your old `hdd` or `saves` folder into it before you start it. To go back to an older version, copy what is in `saves` to `hdd\E`.

### Which version of the game you need
The port is made from the **North American (NTSC-U) release** of Gunvalkyrie for the original Xbox:

| | |
|---|---|
| Region | North America (NTSC-U) |
| Title ID | SE-011 (`5345000B`) |
| `default.xbe` version | 1, certificate dated 2002-02-01 |
| `default.xbe` SHA-1 | `ed24196edf52103d03bd294c123ae0ad2e41d346` |

To check extracted files, run `certutil -hashfile default.xbe SHA1` in the folder with your `default.xbe`. Another release (another region or version) will most likely crash.

## Status
Playable, from the title screen through the hub, the stages and the bosses. The game was built with a very early XDK (4134, January 2002), older than any game the SDK had ported before (4831 and later), so the SDK has a new `sdk/xdk/4134` and some runtime work for it. See [PORTING.md](PORTING.md) for what was done and how.

Goals, in order:
1. Run exactly as on the Xbox, without bugs or visual glitches. Please report anything that looks or plays differently from the console in the [Issues](../../issues).
2. Then modern PC features: widescreen, high frame rates (by frame interpolation), higher resolutions (render scale), anti-aliasing, modern controls and keyboard and mouse are done.

## Features
Open a section for the details.

<details>
<summary><b>Quick menu</b></summary>

Press **F1**, or **Back + Start** on a controller, at any time, or choose **PC GRAPHICS** in the game's own OPTIONS screen (a row in the gap between EFFECTS VOLUME and BACK TO THE DEFAULT SETTING, made from the screen's own art). It is built like the game's own menus: worn copper frames, a brass pipe with a tube plugged into it for each page, the one shown lit blue with electricity in it, circuits and springs, a red beam the page's name hangs from, a pressure gauge, and the options screen's lamps. The art is the port's own (the `art` folder), made for 4K and fitted to your screen, so it is sharp at any resolution. The lettering is the game's own typeface, Eden Mills, from the `fonts` folder. Its pages:

| Page | Settings |
|---|---|
| **DISPLAY** | Aspect ratio, ultrawide, HUD, cutscene zoom, display mode, monitor, resolution, frame rate cap, frame interpolation, V-Sync, HDR output, FPS counter, mouse cursor, pause in background, skip logos |
| **GRAPHICS** | Renderer, render scale, texture filtering, UI filter (the HUD, menus and text sharp or smoothed), anti-aliasing (FXAA, SMAA), MSAA, async shaders, upscaled UI, UI font, build upscaled UI, replacement textures, texture dumping |
| **SOUND** | Audio output, 5.1 subwoofer |
| **CONTROLS** | Modern controls, the left stick strafing or turning, look sensitivity, invert the right stick's up and down (the camera and aim), keyboard and mouse on or off, mouse sensitivity, invert the mouse's up and down |
| **KEYS** | The keyboard's and mouse's bindings: two keys (or mouse buttons, or the wheel) for each of the controller's buttons and stick directions, and for the quick menu |
| **BUTTONS** | The controller's buttons swapped round: which of its buttons each of the game's buttons comes from |
| **DEBUG** | Stage select, god mode, water ripples |
| **SYSTEM** | Add the game to Steam, check for new versions at startup or now, install one, exit the game |

A controller, the keyboard (arrows, Enter, Q and E for the pages, Esc to close) or the mouse works it, and every change is applied and saved at once. The game stands still while it is open (paused, still drawn behind the menu) and gets no input, nor after it closes until every button and key is let go.

</details>

<details>
<summary><b>Widescreen, ultrawide, HUD and cutscene zoom</b></summary>

Gunvalkyrie only ever drew a 4:3 picture. On a 16:9 or wider display the port draws it in the display's shape: the 3D shows more at the sides at the same height (Hor+), not stretched and not cropped. The game's culling is widened while a frame is drawn, so nothing pops in or out at the new edges, but its logic still sees the original 4:3 view: enemies, aiming and the attract mode's recorded demos play exactly as at 4:3. The HUD, menus and text were made for a 4:3 screen and keep their shape. Menus and text stay in the middle of the screen; the HUD's gauges and weapons move out to the screen's sides (see **HUD** below). Full screen pictures (the loading screens) stay 4:3 between black bars. Fades and screen effects (the boost jets' heat distortion) still cover the whole screen.

- **ASPECT RATIO: AUTO** is widescreen on a 16:9 or wider display and 4:3 on a 4:3 one. **4:3** keeps the original picture between black bars, **WIDESCREEN** is widescreen on any display.
- **ULTRAWIDE: FILL** (default) fills a display wider than 16:9 (21:9, 32:9) with more at the sides again. **16:9** keeps a 16:9 picture between black bars.
- **HUD: WIDE** (default) puts the HUD's sides at the screen's sides, as far in as on a 4:3 TV: the shield gauge, the shield and fuel bars on the left, the weapons on the right. The sights and warnings stay in the middle. **4:3** keeps the whole HUD in the 4:3 middle.
- **CUTSCENE ZOOM**: the cutscenes (the story's stills and its in-engine scenes) are letterboxed by the game, a picture about 2:1 between black bands at the top and bottom of the 4:3 screen. **FILL SCREEN** zooms them to fill the display with no bars at all; the sides of the picture are cut a little (about 7% each on 16:9) so it fills the height. **FIT WIDTH** (default) zooms them to exactly the width they had on the console, nothing cut, with thin bands at the top and bottom. **OFF** leaves them as drawn: the wider 3D between the game's tall bands. Subtitles and text keep their place. The zoom starts one frame into a cutscene, as the game draws its bands after the scene.
- A change takes effect at the next camera change (a new scene, or the camera cutting to a new view).
- Targets are rendered at full resolution across as well as down, so the wider picture is as sharp as the 4:3 one.

</details>

<details>
<summary><b>High frame rates</b></summary>

Gunvalkyrie's logic takes one step per frame, so drawing more frames used to speed the whole game up. The game now always runs at its own 60 steps a second, whatever the frame rate cap. With **FRAME INTERPOLATION** on (default) and **FRAME RATE CAP** above 60 (MONITOR'S REFRESH RATE, 75, 90, 100, 120, 144, ...), frames are drawn between the game's: the camera, the level, enemies and the characters move smoothly at the higher rate, at the game's normal speed.
- Each game frame is drawn again with every object part way between where it was and where it is now, so what you see is up to one game frame (16 ms) behind.
- Any rate above 60 works, not only multiples of 60: each frame drawn shows the game the right fraction of the way between two of its frames (at 90, two frames for every three drawn: 2/3, then 1/3 and the frame itself, then 2/3 ...), so a 90 Hz screen such as the Steam Deck OLED's gets 90 even frames with the game at its normal speed. With V-Sync on the rate is the cap within the monitor's refresh rate; under it (or with V-Sync off) the frames are spread evenly by the game's own clock. On the Steam Deck, set FRAME RATE CAP to MONITOR'S REFRESH RATE or 90, and leave the Deck's own frame limit off or at 90. If the game reads the screen as 60 Hz there (no frames between with V-Sync on), set the cap to 90 and V-Sync off.
- The HUD and things made afresh every frame (sparks, some effects) still move 60 times a second.
- A cap of 60 or below draws the game's own frames only.

</details>

<details>
<summary><b>Modern controls and strafing</b></summary>

**CONTROLS > MODERN CONTROLS** (off by default: the console's controls) changes the sticks during play only (menus, cutscenes and the in-game menu work as on the console):
- The **right stick moves the view and the gun sight, and they stay where you leave them** when the stick is let go, up and down and to the sides, instead of springing back to the middle.
- The stick is read as one direction, so turning it round in a circle moves the view round in a circle, with the same speed at every angle and no catch as it crosses the middle, with **INVERT RIGHT STICK Y** on or off.
- Held all the way to the left or right and pushed on, the **character turns**, as the left stick does, easing in near the edge. Not while the left stick is clicked: a boost goes the way the left stick points.
- **LOOK SENSITIVITY** (25% to 300%) sets how fast it moves.
- **LEFT STICK: STRAFE**: the left stick moves the character the way it points from the view (where the camera and sight look, up to 40 degrees off the way the character faces), any way at the same speed, back as fast as ahead, while it keeps facing ahead, so the stick turned round makes a smooth circle. Turning is the right stick's, at the edge of the view as above. Pointed more back than across, the character plays its back step, moved at the run's speed. Changes of direction are smoothed: pushed from one side to the other, or flicked through the middle, the character slows and speeds up again, and let go, it slows to a stop the way it was going. The game has no strafe of its own, so sideways the character plays its forward run, and its back step is a slower move than the run, so the steps do not quite keep up with the ground.
- **LEFT STICK: TURN** (the default): the left stick is the console's, ahead and back moving and across turning.
- Either way, with the left stick clicked the boost moves (dash, side step, back step) go the way it points, as on the console, and **clicking it turns the character to face where the sight is**, so a dash goes straight ahead of the view, a side step straight across it and a back step straight back; the view stays where it was. Clicking the right stick for a quick turn reads the right stick as on the console.
- **Walking ahead, the character turns to face where the view looks**, over about half a second, while the view stays where it is, so it is never left running a little to one side of the sight.

</details>

<details>
<summary><b>Keyboard and mouse</b></summary>

The keyboard and mouse play like a PC shooter's, beside any controller (whichever was used last plays):
- **The mouse looks**: across it turns the character and the view with it at once, up and down it aims the view. The game's camera swings round after where you look over about a third of a second; with the mouse it is put there at once. The cursor is hidden and held in the window while you play, and let go in menus, in the quick menu and when the window is not in front.
- **CONTROLS > MOUSE SENSITIVITY** (1 to 40, 10 at first: 0.05 degrees a count of the mouse's movement) and **INVERT MOUSE Y**.
- The keys play with modern controls' ways whatever CONTROLS says. **CONTROLS > A AND D: STRAFE** (the default): **WASD** moves the way it points from the view (strafing). **A AND D: TURN**: W and S move ahead and back and A and D turn the character, as the console's left stick (the mouse turns it too).
- **The game's menus** work with the mouse too: the item under the cursor is selected at once, **left click** chooses it (or goes on from a message or a page of text), **right click** goes back and the **wheel** moves the selection. In OPTIONS, click or drag a volume and click VIBRATION's ON or OFF. In a list with more than fits, the arrows above and below it scroll. A click does not skip a cutscene (Enter does).
- **KEYBOARD AND MOUSE: OFF** leaves the game to the controllers.

Every one of them can be changed on the quick menu's **KEYS** page: choose an action and its key or alternate, then press the key, mouse button or wheel notch for it (a key another action had is taken from it; Delete, or X on a controller, clears one). They are kept in `settings.toml`'s `[keys]` table.

</details>

<details>
<summary><b>Controller buttons</b></summary>

The quick menu's **BUTTONS** page swaps the controller's buttons round: choose one of the game's buttons, then press the controller's button it is to come from (the game button that had that one gets the old one, so every button still does something). The quick menu itself always reads the controller as it is. They are kept in `settings.toml`'s `[buttons]` table.

</details>

<details>
<summary><b>Updates</b></summary>

The first time you start a release, it asks whether to check for new versions when the game starts. Until you say yes it never contacts GitHub for updates. With checking on, each start asks GitHub for the newest release; if there is one, the game tells you and asks before downloading it. If GitHub is slow or you are offline, the game just starts.

An update is checked against the SHA-256 GitHub lists for it before anything is touched, then replaces the port's files and starts the game again. Your saves, settings, game files, textures and shader lists are kept, and if a file can't be replaced the old version is put back. The new version may then prepare the game's code once, as on the first start. Pre-releases are never offered.

**SYSTEM** in the quick menu turns the check on or off (**CHECK FOR UPDATES AT STARTUP**), checks at once (**CHECK FOR UPDATES**) and installs what it found. Versions up to 0.9.9, and Linux Native up to 1.0.2, have no updater: get the next one from the releases page by hand.

</details>

<details>
<summary><b>Upscaled UI</b></summary>

The menus, HUD, loading screens, briefings and the menu font can be upscaled 4x for sharp text and art at high resolutions. **GRAPHICS > BUILD UPSCALED UI** asks, closes the game, builds them on your own PC from your own copy of the game, and starts the game again; **GRAPHICS > UPSCALED UI** turns them on or off at any time (NOT BUILT until they are built). Nothing of the game's is shared or downloaded. From the Links 2004 port.
- The art goes through [HDcube4Digital](https://github.com/Venomalia/HDcube) by Venomalia, a model made for compressed game textures, run by [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN). Both are downloaded the first time you build, after asking (about 110 MB, into `tools\realesrgan`).
- The words in the menus, the hub, the HUD, the results and the save and load screens are drawn again from the game's own typeface, Eden Mills (in the `fonts` folder), in the same places, sizes and colors, so they are sharp however large the picture is. An upscaled UI built by an older version gets them the next time the game starts, in well under a minute; nothing is upscaled again.
- **GRAPHICS > UI FONT** picks how the font of the game's messages is drawn, at any time once built: **TYPEFACE** (default) draws its letters again from IPAMincho (in the `fonts` folder), the free Mincho made to the metrics of MS Mincho, whose letters the game's are, at the original's size, weight and places; **ORIGINAL** keeps the game's own letters, their edges enlarged smoothly and drawn sharp again.
- The results go to `textures\generated\ui` beside the exe; the stage title cards are put together by the game as it runs and stay as they were.
- Building needs a GPU with Vulkan support.

</details>

<details>
<summary><b>Anti-aliasing</b></summary>

The console drew without any. **GRAPHICS > ANTI-ALIASING** smooths edges over the finished frame, at its rendered size before it is scaled to the window, as in the Links 2004 port: **FXAA** (fast, a little soft) or **SMAA** (sharper, a little slower). **GRAPHICS > MSAA** (2x, 4x, 8x, on every renderer) draws the screen's 3D and HUD with several samples a pixel: true geometry anti-aliasing for the edges of the level, the characters and the enemies. MSAA and FXAA or SMAA can be used together. With MSAA, edges cut out of a texture (leaves, grates) stay as they are; FXAA or SMAA smooths those. MSAA takes effect from the next frame and costs more the higher it goes, at high render scales most of all.

</details>

<details>
<summary><b>HDR output</b></summary>

On a display with Windows HDR on, **DISPLAY > HDR OUTPUT** (on by default) shows the game as HDR10, at the brightness Windows gives SDR content, so it looks as it does in SDR without Windows' own conversion washing it out. Off, or with Windows HDR off, the game is shown in SDR. From TGP482's Xbox XBE Recomp.

</details>

<details>
<summary><b>Renderer</b></summary>

**GRAPHICS > RENDERER** switches between Direct3D 12 (the default) and Vulkan while the game runs. The Vulkan renderer is TGP482's, new upstream, with this port's frame interpolation, widescreen fit of the HUD and menus, wide render scale, FXAA and SMAA, UI filter, shader cache and debug captures (between frames too) brought to it. It is here for testing: it has not been played as much as Direct3D 12. On the Steam Deck it may run better than Direct3D 12 through Proton. A PC without Direct3D 12 falls back to Direct3D 11.

</details>

<details>
<summary><b>Shader cache, pipelines and async shaders</b></summary>

Shaders are compiled once and kept in `shader_cache` beside the exe, so a scene only stutters the first time it is ever seen, not every time the game starts. The port also keeps `shaders.list` beside the exe, a list of how each shader the game has needed is made (recipes, none of the game's code). On start, the shaders your cache lacks are compiled in the background while the game boots. A release built with `release.bat` includes the list, so a new install compiles them before they are first needed. From the Links 2004 port.

Every shader in the list is made or loaded at start, including those of stages you haven't reached this session, so gameplay doesn't stop to compile. For that the game keeps its own copy of each vertex program it has loaded in `shader_cache\programs.dat` (never in `shaders.list` or a release).

The cache cleans itself up: once every listed shader has been made or loaded, cache files unused for two weeks are deleted. Those are only shaders from an older version of the port (an update gives every shader a new file) or from the renderer you haven't used in two weeks; the game's current shaders are loaded at every start, so they are never old. If `shaders.list` names vertex programs this PC hasn't loaded yet (from another PC's list), clean-up waits until it has. The log says what was removed.

While shaders your cache lacks are compiling, from start until your first stage begins (and on the title screen any time after), **COMPILING SHADERS 42%** shows top left in the FPS counter's style (under the counter when it is on). It goes when they are done.

**Playing on more than one PC** (a desktop and a Steam Deck, say): copy each PC's `shaders.list` into a `shader_lists` folder beside the exe on the others, renamed so they don't clash (`deck.list`, `desktop.list`; any name ending in `.list`). At start, the recipes your own `shaders.list` lacks are added to it and compiled in the background. The copies can stay there; read again they add nothing. Do it both ways and every PC ends up with the same list. Copy `shaders.list` only, not `shader_cache`: each PC compiles for its own GPU and driver. A list from another version of the port is left out (the log says so).

**Pipelines.** A shader isn't the whole story: before a draw, the GPU's driver combines its shaders with how it blends, tests depth and reads its vertices into a *pipeline*, and compiling one can take as long as a shader. The driver keeps its own cache, so on Windows this usually only shows the first time. On Linux (Proton) and on the Steam Deck it shows more, because Proton translates and compiles each pipeline again. So the port also keeps `pipelines.list` beside the exe, a list of every pipeline the game has needed (render states and shader names, none of the game's code), and once the shaders are ready at start it makes every listed pipeline in the background, so a stage's first frame doesn't wait for them. If that takes a while (the driver compiling them rather than taking them from its own cache, as on a first start), the **COMPILING SHADERS** notice counts them too. The list names each pipeline's shaders by their recipe in `shaders.list`, so it keeps working after a port update that changes how shaders are generated: the shaders are rebuilt from their recipes, then the pipelines from those. Keep the two files together. Another PC's `pipelines.list` goes into the `pipeline_lists` folder beside the exe (made at the first start), renamed so they don't clash (`deck.list`, `desktop.list`), and is merged into yours the same way as its `shaders.list`; copy both. (One left in `shader_lists` from before still counts; the port tells the two kinds of list apart by their contents, whichever folder they are in.) A release includes the list. A list works for any MSAA setting: one made with MSAA off still covers a PC that plays with 8x, and the other way round. Direct3D 12 and Vulkan share the list: one filled in with either covers the other (Vulkan also keeps its driver's own cache). Direct3D 11 does not use it. To make each pipeline only when first needed, as before, set `precreate_pipelines = false` in the settings file.

**Async shaders.** What the lists don't have yet, a shader or pipeline the game needs for the first time ever on this PC, is made while the game runs on, instead of the game stopping for it (TGP482's, new upstream). The last whole picture stays up for a moment (0.2 seconds at most); if it takes longer than that, what needs the shader is missing until it is ready. Menus and passes over the whole screen always wait for theirs. It is made once, then listed as any other. **GRAPHICS > ASYNC SHADERS** turns it off: the game then waits for each one, a short stop and nothing missing.

</details>

<details>
<summary><b>Sound</b></summary>

The sound is TGP482's DirectSound from the XBE Recomp SDK, which plays the game's sounds as the Xbox's audio chip did: its volume steps, envelopes, doppler, filters, 8-point resampling, reverb changes without a gap, and the game's own HRTF and effects. On top of it the port keeps what the Xbox's earliest DirectSound (the one GunValkyrie was built with) did differently, read from the game's own code.

3D sounds (shots, enemies, explosions) fade with distance as on the console: by GunValkyrie's own DirectSound curve and the rolloff factor the game gives each sound (0.1), so nothing fades before ten times a sound's near distance. `distance_curve = 'simple'` in the settings file plays the other way instead (the curve of the Xbox's later DirectSound, which fades from the near distance on).

3D sounds are placed by the console's own HRTF: the filters the game's DirectSound library gives the Xbox's audio chip, read from the game itself, one pair for every 3 degrees round the listener. A sound to one side is louder and brighter in the near ear and reaches the far ear later, and the filters also set a 3D sound's level, as on the console (a shot straight ahead is about 8 dB under what 0.9.5 played). `audio_3d = 'simple'` leaves the filters out (both ears the same).

The reverb is set up by the game's own DirectSound library code, as on the console. That includes the console's long tail: the library sizes its reverb for delay lines a quarter of their real length, so in the missions a sound rings for about 6.5 seconds where the game asks for 1.65 (0.9.5 rang for 1.6). `reverb = 'simple'` sets it up as 0.9.5 did.

On 5.1 the sub channel carries only bass, below 120 Hz, as on the console, whose 5.1 always went out through its Dolby Digital encoder, which limits the sub to that. **SOUND > 5.1 SUBWOOFER** switches between **CONSOLE (120 HZ)** (default) and **FULL RANGE** (as in 0.9.5). Stereo and mono leave the sub out, as the console does.

The settings-file switches are for checking the port's sound against the console: playing normally, leave them as they are.

</details>

<details>
<summary><b>Stage select</b></summary>

**DEBUG > STAGE SELECT** plays any stage, whatever your save has reached: pick one (the ten areas, Valley 1 to Yggdrasill 2, and the five bosses), then at the hub choose **NEXT STAGE**, any area and your character, and the stage you picked loads instead. It is not saved: it is off each time the game starts, and set back to OFF it leaves the hub's choice alone.

</details>

<details>
<summary><b>God mode</b></summary>

**DEBUG > GOD MODE** keeps your character in the game's Mobius state for as long as it is on: the glow, the stronger shots, and no damage from anything that hits you. Your abilities use no energy either: the halo energy (special attacks) and the boost gauge (jumps, dashes, flying) stay full, so you can fly for as long as you hold the boost. It works in the stages, not at the hub, and can be turned on or off as you play. Falls are dealt with as usual. It is not saved: it is off each time the game starts.

</details>

<details>
<summary><b>Leaving the game</b></summary>

On the title screen's **Please press START to begin.**, **Esc** or **B** asks **Exit Gunvalkyrie?** in the quick menu's look, with YES lit: **A** or **Enter** leaves, **B** or **Esc** goes back to the title (the mouse can click either). There Esc does not act as Start; Enter begins the game.

</details>

<details>
<summary><b>Debug mode and reporting a glitch</b></summary>

For reporting a visual glitch: start the game with `run_debug.bat` (in the repository, or beside the exe in a release) instead of the exe. The top right shows **DEBUG MODE  F3: CAPTURE  F4: MARK, SOUND CAPTURE  F5: AUTO CAPTURE** and a clock, the time since the game started (12:34.5 is 12 minutes 34.5 seconds). It is the log's own clock: each line of `logs\gunvalkyrie.log` starts with the same time in seconds.

- **F3** captures the next frame into `capture\HHMMSS` beside the exe: every draw and its state (`frame.txt`), the shaders made for them, each render target as the frame moves between them and the textures used, as images. **CAPTURED AT 12:34.5** confirms it, and the log gets a line with that time. With frame interpolation on it also saves the frames drawn between: `before.bmp` (the frame before), `between_1.bmp` on, then `final.bmp`, and `frame.txt` ends with what each draw was drawn part way from.
- **F5** turns automatic captures on or off, for a glitch too quick to press F3 for: while on (**AUTO CAPTURE ON** at the top right), each press of fire, boost or dash, on the controller or the keyboard and mouse, captures three frames a fifth of a second apart (folders `HHMMSS`, then `HHMMSS_2` on within the same second).
- **F4** marks a moment without capturing, for a bug that is not a single frame (a sound, a stutter, a wrong path): **MARK 1 AT 12:34.5**, and a numbered line in the log with that time. F4 also starts the SDK's sound capture (in or out of debug mode), and the next F4 stops it: a folder beside the exe with every DirectSound call and what made it, how each sound played, its samples, each mix bin and the mix as `.wav` files, and a `sound.capture` that can be dropped on the exe to mix the same sound again with a newer build. Keep it short, as it saves a lot, and send the folder with a sound bug.
- Starting the game with `--capture-audio` records the sound from the first one until the game closes, into `capture\HHMMSS_speakers.wav` (the six speakers), `HHMMSS_stereo.wav` (folded to two as a stereo device hears it) and `HHMMSS_bins.wav` (the 3D sounds and the reverb's input, before the console's effects). For comparing the port's sound with a recording of the console's or an emulator's.

Zip the capture folder with `logs\gunvalkyrie.log` to report a glitch, with the times you noted.

Debug mode also keeps the log's information and warning lines, and turns on the Direct3D 12 debug layer, which explains a failed pipeline in the log (it needs the Windows optional feature **Graphics Tools**; without it the game runs as usual). The game runs a little slower in debug mode.

</details>

### Default Keys
| Key | Does | Controller |
|---|---|---|
| W A S D | Move | Left stick |
| Mouse | Look and turn | Right stick |
| Left click | Fire (hold to lock on) | Right trigger |
| Space | Boost jump | Left trigger |
| Left Shift | Boost moves (dash) | Left stick click |
| Q | Quick turn | Right stick click |
| 1, 2, 3 | Weapons | X, Y, B |
| Wheel | Next and previous weapon (X, Y and B in turn) | |
| Right click | Plasma hook | B |
| Tab | Map | White |
| T | Elapsed time | Black |
| Esc | Pause | Start |
| Arrows, Enter, Backspace | Menus: move, select, cancel | D-pad, A, B |
| F1 | Quick menu | Back + Start |

## Settings
Settings are kept in `settings.toml` beside the exe and can be edited while the game is closed. Beside the runtime's own (`display_mode`, `width`, `height`, `render_percent`, `fps_cap`, `vsync`, `anisotropic_filtering`, ...):

<details>
<summary><b>All settings</b></summary>

| Setting | Values |
|---|---|
| `aspect_ratio` | `"auto"` (widescreen on a 16:9 or wider display), `"4:3"`, `"16:9"` (widescreen on any display) |
| `ultrawide` | `true` fills a display wider than 16:9 (default), `false` keeps 16:9 between black bars |
| `hud_wide` | `true` puts the HUD's sides at the screen's sides (default), `false` keeps it 4:3 in the middle |
| `cutscene_zoom` | `"fit"` (default) zooms the letterboxed cutscenes to the console's width between thin bands, `"fill"` to fill the display, `"off"` as drawn |
| `fps_counter` | `true` or `false` |
| `hide_cursor` | the mouse cursor over the game: `0` hidden once the mouse is still for 2 seconds (default), `1` always hidden, `2` always shown; it shows while the quick menu is open |
| `skip_logos` | `true` skips the SEGA, Smilebit and CRI logos at start, `false` plays them (default) |
| `slide_stops` | `true` stops a loading screen's two halves where they meet (default), `false` lets them slide past each other for a frame first, as the game's own sum has it |
| `generated_textures` | `true` uses the upscaled UI once built (default), `false` the game's own |
| `ui_typeface` | `true` the upscaled menu font's letters from its typeface (default), `false` its own |
| `ui_filter` | `"original"` the HUD, menus and text as the game filters them, sharp texels (default), `"bilinear"` smoothed |
| `renderer` | `"d3d12"` (default), `"vulkan"` (for testing, see Renderer), `"d3d11"` (the fallback without Direct3D 12) |
| `hdr_output` | `true` HDR10 on a display with Windows HDR on (default), `false` SDR |
| `anti_aliasing` | `"off"` (default), `"fxaa"` or `"smaa"`, over the finished frame |
| `msaa` | samples per pixel the screen is drawn with: `0` (off, default), `2`, `4` or `8` (fewer if the graphics card has fewer) |
| `native_texel_passes` | `true` keeps the small images the game works out from its own data, texel for texel, at the console's resolution (default: Naglfar's Pit's ripples, which drawn at the render scale tile the water with squares), `false` draws them at the render scale with everything else |
| `local_time` | `true` the game's clock is this PC's local time, so saves show the time on your clock (default), `false` UTC, as before |
| `precreate_pipelines` | `true` makes the pipelines in `pipelines.list` in the background at start (default), `false` each one when a draw first needs it |
| `async_shaders` | `true` a shader or pipeline needed for the first time is made while the game runs on, what needs it missing until then (default), `false` the game waits for it |
| `reverb` | the reverb's settings: `"console"` from the game's own DirectSound library (default), `"simple"` worked out by the SDK |
| `audio_3d` | how 3D sounds are placed: `"console_hrtf"` by the console's own HRTF filters (default), `"simple"` both ears unfiltered |
| `sub_lowpass` | on 5.1, `true` the sub channel low-passed at 120 Hz as the console's Dolby Digital output carried it (default), `false` full range, as in 0.9.5; also SOUND > 5.1 SUBWOOFER |
| `voice_levels` | each sound's level as the console's voice processor holds it: `"console"` in its 1/64 dB steps (default), `"simple"` exact |
| `distance_curve` | how 3D sounds fade with distance: `"console"` by GunValkyrie's own DirectSound curve and the game's rolloff factors (default), `"simple"` by the later DirectSound's curve |
| `pause_on_focus_loss` | `true` the game and its sound stop while the window is in the background or minimized (default), `false` it keeps running |
| `monitor` | the monitor fullscreen and borderless show on, `""` the primary (default); set from DISPLAY > MONITOR |
| `frame_interpolation` | `true` draws frames between the game's 60 a second up to `fps_cap` (default), `false` the game's own only |
| `draw_unseen_pass` | with frame interpolation on Direct3D 12, `false` the graphics card leaves out the extra time each frame is drawn without being shown (default), `true` it is drawn, as before |
| `adx_lock` | `true` the sound library's threads take turns, as they did on the console's one processor (default), `false` they run at once, as before this setting, which could close the game as a stage loads |
| `late_stop_faded_only` | `true` the game's "stop every sound" long after a fade stops only what was faded out (default), `false` everything, which could silence the insertion machine's electricity midway |
| `smooth_ripples` | `true` the ripples on Naglfar's Pit's water are smoothed, so no squares show as they die away (default), `false` as the game writes them; also DEBUG > WATER RIPPLES |
| `modern_controls` | `true` keeps the view and sight where the right stick leaves them, `false` as the console (default) |
| `keyboard_strafe` | with the keyboard, `true` A and D strafe (default), `false` A and D turn the character |
| `left_stick_strafe` | with modern controls, `true` the left stick strafes and the right stick turns, `false` the left stick turns as the console (default) |
| `look_sensitivity` | how fast modern controls move the view, percent, 25 to 300 (default 100) |
| `invert_right_stick_y` | `true` swaps the right stick's up and down on every controller, `false` as the console (default) |
| `keyboard_mouse` | `true` the keyboard and mouse play as controller 1 (default), `false` the controllers alone |
| `mouse_sensitivity` | how far the mouse turns the view, 1 to 40, 0.005 degrees a count each (default 10) |
| `invert_mouse_y` | `true` the mouse up looks down, `false` up (default) |
| `[keys]` | each action's keys, a list of up to two names (`fire = ["Mouse Left"]`, `boost = ["Space"]`, `next_weapon = ["Wheel Down"]`) |
| `[buttons]` | each of the game's buttons and the controller's button it comes from (`a = "A"`, `right_trigger = "RT"`) |

</details>

## Building
### 1. Add the Required Game Files
Place your extracted game files in the `assets` folder: `default.xbe` with the `data` and `Media` folders beside it.

### 2. Install Dependencies
Install [Visual Studio 2022](https://visualstudio.microsoft.com/downloads/) with **Desktop development with C++**, **C++ Clang tools for Windows** and **C++ CMake tools for Windows** (`build.bat` offers to add the last two).

### 3. Build the Project
Run `build.bat`. The first build recompiles the whole game and takes a while. The exe is written to `out\build\release\Gunvalkyrie.exe`, and its log to `out\build\release\logs`.

After a change to the renderers (`sdk\runtime\gpu`), run `tests\run.bat`: it draws a made-up scene on your graphics card with Direct3D 12 and Vulkan, with and without frame interpolation, and says which pictures are not as they should be. It takes a minute or two and does not need the game running.

<details>
<summary><b>Repository layout</b></summary>

- `config/game.toml`: the recompiler's config, with the XDK function and data addresses in the game's executable.
- `src/common/game_info.cpp`: the game's description for the runtime.
- `src/common/quick_menu.cpp`, `quick_settings.cpp`: the quick menu and its pages, adapted from the Links 2004 port's.
- `src/common/ui_skin.cpp`, `ui_art.cpp`, `ui_font.cpp`: the look, the pictures and the font of everything the port draws itself; `tool_panel.cpp`, `tool_window.cpp`: its windows outside the game.
- `art`: those pictures, our own, and in `art/blender` the scripts that render them (see [art/README.md](art/README.md)).
- `linux`: the settings and look of the [Linux launcher](https://github.com/cgpartlow/xbe-recomp-linux-launcher) for this game, in the same art (`art/blender/launcher.py`); `linux/steam/make.py` makes the Steam library's pictures from the player's copy of the game.
- `src/common/pc_controls.cpp`: the keyboard and mouse as controller 1, their bindings and the controller's buttons rebound, adapted from the Links 2004 port's; `src/game/controls.cpp`: modern controls and the mouse look.
- `src/game/menu_mouse.cpp`: the mouse in the game's menus.
- `src/game/options_menu.cpp`: OPTIONS > PC GRAPHICS; `src/game/pause.cpp`: the game held still while the quick menu is open.
- `src/common/ui_upscale.cpp`, `ui_textures.cpp`, `ui_words.cpp`, `ui_words_data.h`, `menu_typeface.cpp`, `zip_read.cpp`: the UI upscaler, from the Links 2004 port's, the reader of the game's 2D textures, and the words in them and the message font drawn from their typefaces.
- `fonts`: the game's two typefaces: Eden Mills (CC0) for the quick menu, the port's windows and the words of the upscaled UI, and IPAMincho (IPA Font License v1.0) for the upscaled menu font.
- `src/game/hooks.cpp`: hooks that replace or patch the game's functions.
- `src/game/widescreen.cpp`: the widescreen projection and culling hooks; `hud.cpp`: the HUD's sides at the screen's sides.
- `src/game/levels.cpp`, `god_mode.cpp`: stage select and god mode; `water.cpp`, `adx_lock.cpp`, `sound_fades.cpp`: fixes for the water's ripples and the sound.
- `src/common/update.cpp`, `fetch.cpp`: the updater.
- `tests`: the renderers' test. `docs/media`: this page's pictures.
- `sdk`: TGP482's Xbox XBE Recomp (upstream of 24 December 2026), plus `sdk/xdk/4134`, the XDK 4134 layout and signatures made for this game, and the runtime changes listed in [PORTING.md](PORTING.md).

</details>

## Credits
- [TGP482](https://github.com/TGP482) for [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp), the recompiler and runtime this port is built on.
- [XbSymbolDatabase](https://github.com/Cxbx-Reloaded/XbSymbolDatabase) (Cxbx-Reloaded) and [Cxbx-Reloaded](https://github.com/Cxbx-Reloaded/Cxbx-Reloaded), used as references to find the XDK 4134 functions and render state numbering. None of their code is part of this project.
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) for the overridable function layout and instruction hooks.
- [SMAA](https://github.com/iryoku/smaa) (Jorge Jimenez et al.), its shader and lookup textures in `sdk/runtime/gpu/smaa` (MIT, see `sdk/THIRD_PARTY.txt`); FXAA is a version of Timothy Lottes' FXAA 3.11, from the Links 2004 port.
- [Eden Mills](https://typodermicfonts.com/public-domain/) (Ray Larabie, Typodermic Fonts), the typeface of the game's own menus: the quick menu's lettering and the upscaled UI's words, unmodified, in `fonts`; released into the public domain (CC0 1.0).
- [IPA Font](https://moji.or.jp/ipafont/) (Information-technology Promotion Agency, Japan): IPAMincho, unmodified, in `fonts` under the IPA Font License Agreement v1.0.
- [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) (Xintao Wang) and [HDcube](https://github.com/Venomalia/HDcube) (Venomalia), downloaded by the UI upscaler on the player's PC; neither is part of this project.
- [Zydis](https://github.com/zyantific/zydis), [toml++](https://github.com/marzer/tomlplusplus), [Dear ImGui](https://github.com/ocornut/imgui) and [SDL](https://github.com/libsdl-org/SDL).

**Special thanks** to [GiladN1](https://github.com/GiladN1) for testing the game and providing shader data.

## License
This project is under the MIT license (see `LICENSE`). The `sdk` folder is TGP482's Xbox XBE Recomp, also under the MIT license (see `sdk/LICENSE`). Gunvalkyrie is a trademark of SEGA. This project is not affiliated with or endorsed by SEGA.

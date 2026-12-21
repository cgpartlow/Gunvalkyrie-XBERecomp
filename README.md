# Gunvalkyrie - XBE Recomp

An unofficial native PC port of the original Xbox version of Gunvalkyrie (Smilebit, 2002), made with static recompilation and built as a 64-bit Windows executable. The game's x86 code is translated to C++ ahead of time. The Xbox kernel, Direct3D and DirectSound calls are implemented on Windows. Everything is drawn with Direct3D 12 (or, for testing, Vulkan) and played through XAudio2.

This port is made with the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool by TGP482.

> [!NOTE]
> This project does not include any game assets or game code. You must provide the files from your own legally acquired copy of the game to build or play. The recompiled code is built on your PC from your own copy.

## Installation
The latest version can be downloaded from the [Releases](../../releases) page.

1. Extract the zip anywhere you like.
2. Put your game files in the `assets` folder: a disc image (`.iso`), or the extracted files, `default.xbe` with the `data` and `Media` folders beside it.
   Or keep the game where it is: if `assets` has no game, a box says so, with **Browse...** to choose the disc image or the `default.xbe` of the extracted files (the place is kept in `settings.toml` as `game_path`), **Try Again** after putting the game in `assets`, and **Exit**. `assets` is always looked in first.
3. Run `Gunvalkyrie.exe`. The first start compiles the game's code for your PC behind a progress window. This only happens once.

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
### Quick Menu
Press **F1**, or **Back + Start** on a controller, at any time, or choose **PC GRAPHICS** in the game's own OPTIONS screen (a row in the gap between EFFECTS VOLUME and BACK TO THE DEFAULT SETTING, made from the screen's own art). It is drawn in the game's own look: brass, valves and glass tubes as on its options screen, the selected setting lit blue with yellow letters, the game's art deco capitals (Okolaks) and its text font (IPAMincho) from the `fonts` folder. Its pages:

| Page | Settings |
|---|---|
| **DISPLAY** | Aspect ratio, ultrawide, HUD, cutscene zoom, display mode, resolution, frame rate cap, frame interpolation, V-Sync, HDR output, FPS counter, mouse cursor, skip logos |
| **GRAPHICS** | Renderer, render scale, texture filtering, UI filter (the HUD, menus and text sharp or smoothed), anti-aliasing (FXAA, SMAA), MSAA, upscaled UI, UI font, build upscaled UI, replacement textures, texture dumping |
| **SOUND** | Audio output |
| **CONTROLS** | Modern controls, the left stick strafing or turning, look sensitivity, invert the right stick's up and down (the camera and aim), keyboard and mouse on or off, mouse sensitivity, invert the mouse's up and down |
| **KEYS** | The keyboard's and mouse's bindings: two keys (or mouse buttons, or the wheel) for each of the controller's buttons and stick directions, and for the quick menu |
| **BUTTONS** | The controller's buttons swapped round: which of its buttons each of the game's buttons comes from |
| **DEBUG** | Stage select |

A controller, the keyboard (arrows, Enter, Q and E for the pages, Esc to close) or the mouse works it, and every change is applied and saved at once. The game stands still while it is open (paused, still drawn behind the menu) and gets no input, nor after it closes until every button and key is let go.

### Stage Select
**DEBUG > STAGE SELECT** plays any stage, whatever your save has reached: pick one (the ten areas, Valley 1 to Yggdrasill 2, and the five bosses), then at the hub choose **NEXT STAGE**, any area and your character, and the stage you picked loads instead. It is not saved: it is off each time the game starts, and set back to OFF it leaves the hub's choice alone.

### High Frame Rates
Gunvalkyrie's logic takes one step per frame, so drawing more frames used to speed the whole game up. The game now always runs at its own 60 steps a second, whatever the frame rate cap. With **FRAME INTERPOLATION** on (default) and **FRAME RATE CAP** above 60 (MONITOR'S REFRESH RATE, 75, 90, 100, 120, 144, ...), frames are drawn between the game's: the camera, the level, enemies and the characters move smoothly at the higher rate, at the game's normal speed.
- Each game frame is drawn again with every object part way between where it was and where it is now, so what you see is up to one game frame (16 ms) behind.
- Any rate above 60 works, not only multiples of 60: each frame drawn shows the game the right fraction of the way between two of its frames (at 90, two frames for every three drawn: 2/3, then 1/3 and the frame itself, then 2/3 ...), so a 90 Hz screen such as the Steam Deck OLED's gets 90 even frames with the game at its normal speed. With V-Sync on the rate is the cap within the monitor's refresh rate; under it (or with V-Sync off) the frames are spread evenly by the game's own clock. On the Steam Deck, set FRAME RATE CAP to MONITOR'S REFRESH RATE or 90, and leave the Deck's own frame limit off or at 90. If the game reads the screen as 60 Hz there (no frames between with V-Sync on), set the cap to 90 and V-Sync off.
- The HUD and things made afresh every frame (sparks, some effects) still move 60 times a second.
- A cap of 60 or below draws the game's own frames only.

### Modern Controls
**CONTROLS > MODERN CONTROLS** changes the sticks during play only (menus, cutscenes and the in-game menu work as on the console):
- The **right stick moves the view and the gun sight, and they stay where you leave them** when the stick is let go, up and down and to the sides, instead of springing back to the middle.
- The stick is read as one direction, so turning it round in a circle moves the view round in a circle, with the same speed at every angle and no catch as it crosses the middle, with **INVERT RIGHT STICK Y** on or off.
- Held all the way to the left or right and pushed on, the **character turns**, as the left stick does, easing in near the edge. Not while the left stick is clicked: a boost goes the way the left stick points.
- **LOOK SENSITIVITY** (25% to 300%) sets how fast it moves.
- **LEFT STICK: STRAFE** (the default): the left stick moves the character the way it points from the view (where the camera and sight look, up to 40 degrees off the way the character faces), any way at the same speed, back as fast as ahead, while it keeps facing ahead, so the stick turned round makes a smooth circle. Turning is the right stick's, at the edge of the view as above. Pointed more back than across, the character plays its back step, moved at the run's speed. Changes of direction are smoothed: pushed from one side to the other, or flicked through the middle, the character slows and speeds up again, and let go, it slows to a stop the way it was going. The game has no strafe of its own, so sideways the character plays its forward run, and its back step is a slower move than the run, so the steps do not quite keep up with the ground.
- **LEFT STICK: TURN**: the left stick is the console's, ahead and back moving and across turning.
- Either way, with the left stick clicked the boost moves (dash, side step, back step) go the way it points, as on the console, and **clicking it turns the character to face where the sight is**, so a dash goes straight ahead of the view, a side step straight across it and a back step straight back; the view stays where it was. Clicking the right stick for a quick turn reads the right stick as on the console.
- **Walking ahead, the character turns to face where the view looks**, over about half a second, while the view stays where it is, so it is never left running a little to one side of the sight.

### Keyboard and Mouse
The keyboard and mouse play like a PC shooter's, beside any controller (whichever was used last plays):
- **The mouse looks**: across it turns the character and the view with it at once, up and down it aims the view. The game's camera swings round after where you look over about a third of a second; with the mouse it is put there at once. The cursor is hidden and held in the window while you play, and let go in menus, in the quick menu and when the window is not in front.
- **CONTROLS > MOUSE SENSITIVITY** (1 to 40, 10 at first: 0.05 degrees a count of the mouse's movement) and **INVERT MOUSE Y**.
- The keys play with modern controls' ways whatever CONTROLS says: **WASD** moves the way it points from the view (strafing).
- **KEYBOARD AND MOUSE: OFF** leaves the game to the controllers.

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

Every one of them can be changed on the quick menu's **KEYS** page: choose an action and its key or alternate, then press the key, mouse button or wheel notch for it (a key another action had is taken from it; Delete, or X on a controller, clears one). They are kept in `settings.toml`'s `[keys]` table.

### Leaving the Game
On the title screen's **Please press START to begin.**, **Esc** or **B** asks **Exit Gunvalkyrie?** in the quick menu's look, with YES lit: **A** or **Enter** leaves, **B** or **Esc** goes back to the title (the mouse can click either). There Esc does not act as Start; Enter begins the game.

### Controller Buttons
The quick menu's **BUTTONS** page swaps the controller's buttons round: choose one of the game's buttons, then press the controller's button it is to come from (the game button that had that one gets the old one, so every button still does something). The quick menu itself always reads the controller as it is. They are kept in `settings.toml`'s `[buttons]` table.

### Widescreen
Gunvalkyrie only ever drew a 4:3 picture. On a 16:9 or wider display the port draws it in the display's shape: the 3D shows more at the sides at the same height (Hor+), not stretched and not cropped. The game's culling is widened while a frame is drawn, so nothing pops in or out at the new edges, but its logic still sees the original 4:3 view: enemies, aiming and the attract mode's recorded demos play exactly as at 4:3. The HUD, menus and text were made for a 4:3 screen and keep their shape. Menus and text stay in the middle of the screen; the HUD's gauges and weapons move out to the screen's sides (see **HUD** below). Full screen pictures (the loading screens) stay 4:3 between black bars. Fades and screen effects (the boost jets' heat distortion) still cover the whole screen.

- **ASPECT RATIO: AUTO** is widescreen on a 16:9 or wider display and 4:3 on a 4:3 one. **4:3** keeps the original picture between black bars, **WIDESCREEN** is widescreen on any display.
- **ULTRAWIDE: FILL** (default) fills a display wider than 16:9 (21:9, 32:9) with more at the sides again. **16:9** keeps a 16:9 picture between black bars.
- **HUD: WIDE** (default) puts the HUD's sides at the screen's sides, as far in as on a 4:3 TV: the shield gauge, the shield and fuel bars on the left, the weapons on the right. The sights and warnings stay in the middle. **4:3** keeps the whole HUD in the 4:3 middle.
- **CUTSCENE ZOOM**: the cutscenes (the story's stills and its in-engine scenes) are letterboxed by the game, a picture about 2:1 between black bands at the top and bottom of the 4:3 screen. **FILL SCREEN** (default) zooms them to fill the display with no bars at all; the sides of the picture are cut a little (about 7% each on 16:9) so it fills the height. **FIT WIDTH** zooms them to exactly the width they had on the console, nothing cut, with thin bands at the top and bottom. **OFF** leaves them as drawn: the wider 3D between the game's tall bands. Subtitles and text keep their place. The zoom starts one frame into a cutscene, as the game draws its bands after the scene.
- A change takes effect at the next camera change (a new scene, or the camera cutting to a new view).
- Targets are rendered at full resolution across as well as down, so the wider picture is as sharp as the 4:3 one.

### Upscaled UI
The menus, HUD, loading screens, briefings and the menu font can be upscaled 4x for sharp text and art at high resolutions. **GRAPHICS > BUILD UPSCALED UI** asks, closes the game, builds them on your own PC from your own copy of the game, and starts the game again; **GRAPHICS > UPSCALED UI** turns them on or off at any time (NOT BUILT until they are built). Nothing of the game's is shared or downloaded. From the Links 2004 port.
- The art goes through [HDcube4Digital](https://github.com/Venomalia/HDcube) by Venomalia, a model made for compressed game textures, run by [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN). Both are downloaded the first time you build, after asking (about 110 MB, into `tools\realesrgan`).
- **GRAPHICS > UI FONT** picks how the menu font is drawn, at any time once built: **TYPEFACE** (default) draws its letters again from IPAMincho (in the `fonts` folder), the free Mincho made to the metrics of MS Mincho, whose letters the game's are, at the original's size, weight and places; **ORIGINAL** keeps the game's own letters, their edges enlarged smoothly and drawn sharp again.
- The results go to `textures\generated\ui` beside the exe; the stage title cards are put together by the game as it runs and stay as they were.
- Building needs a GPU with Vulkan support.

### Anti-Aliasing
The console drew without any. **GRAPHICS > ANTI-ALIASING** smooths edges over the finished frame, at its rendered size before it is scaled to the window, as in the Links 2004 port: **FXAA** (fast, a little soft) or **SMAA** (sharper, a little slower). **GRAPHICS > MSAA** (2x, 4x, 8x) draws the screen's 3D and HUD with several samples a pixel: true geometry anti-aliasing for the edges of the level, the characters and the enemies. MSAA and FXAA or SMAA can be used together. With MSAA, edges cut out of a texture (leaves, grates) stay as they are; FXAA or SMAA smooths those. MSAA takes effect from the next frame and costs more the higher it goes, at high render scales most of all.

### HDR Output
On a display with Windows HDR on, **DISPLAY > HDR OUTPUT** (on by default) shows the game as HDR10, at the brightness Windows gives SDR content, so it looks as it does in SDR without Windows' own conversion washing it out. Off, or with Windows HDR off, the game is shown in SDR. From TGP482's Xbox XBE Recomp.

### Renderer
**GRAPHICS > RENDERER** switches between Direct3D 12 (the default) and Vulkan while the game runs. The Vulkan renderer is TGP482's, new upstream, with this port's frame interpolation, widescreen fit of the HUD and menus, wide render scale, FXAA and SMAA, UI filter, shader cache and debug captures (between frames too) brought to it. It is here for testing: MSAA is not in it yet, and it has not been played as much as Direct3D 12. On the Steam Deck it may run better than Direct3D 12 through Proton. A PC without Direct3D 12 falls back to Direct3D 11, which has none of this port's renderer features.

### Shader Cache
Shaders are compiled once and kept in `shader_cache` beside the exe, so a scene only stutters the first time it is ever seen, not every time the game starts. The port also keeps `shaders.list` beside the exe, a list of how each shader the game has needed is made (recipes, none of the game's code). On start, the shaders your cache lacks are compiled in the background while the game boots. A release built with `release.bat` includes the list, so a new install compiles them before they are first needed. From the Links 2004 port.

Every shader in the list is made or loaded at start, including those of stages you haven't reached this session, so gameplay doesn't stop to compile. For that the game keeps its own copy of each vertex program it has loaded in `shader_cache\programs.dat` (never in `shaders.list` or a release).

The cache cleans itself up: once every listed shader has been made or loaded, cache files unused for two weeks are deleted. Those are only shaders from an older version of the port (an update gives every shader a new file) or from the renderer you haven't used in two weeks; the game's current shaders are loaded at every start, so they are never old. If `shaders.list` names vertex programs this PC hasn't loaded yet (from another PC's list), clean-up waits until it has. The log says what was removed.

While shaders your cache lacks are compiling, from start until your first stage begins (and on the title screen any time after), **COMPILING SHADERS 42%** shows top left in the FPS counter's style (under the counter when it is on). It goes when they are done.

**Playing on more than one PC** (a desktop and a Steam Deck, say): copy each PC's `shaders.list` into a `shader_lists` folder beside the exe on the others, renamed so they don't clash (`deck.list`, `desktop.list`; any name ending in `.list`). At start, the recipes your own `shaders.list` lacks are added to it and compiled in the background. The copies can stay there; read again they add nothing. Do it both ways and every PC ends up with the same list. Copy `shaders.list` only, not `shader_cache`: each PC compiles for its own GPU and driver. A list from another version of the port is left out (the log says so).

**Pipelines.** A shader isn't the whole story: before a draw, the GPU's driver combines its shaders with how it blends, tests depth and reads its vertices into a *pipeline*, and compiling one can take as long as a shader. The driver keeps its own cache, so on Windows this usually only shows the first time. On Linux (Proton) and on the Steam Deck it shows more, because Proton translates and compiles each pipeline again. So the port also keeps `pipelines.list` beside the exe, a list of every pipeline the game has needed (render states and shader names, none of the game's code), and once the shaders are ready at start it makes every listed pipeline in the background, so a stage's first frame doesn't wait for them. If that takes a while (the driver compiling them rather than taking them from its own cache, as on a first start), the **COMPILING SHADERS** notice counts them too. The list names each pipeline's shaders by their recipe in `shaders.list`, so it keeps working after a port update that changes how shaders are generated: the shaders are rebuilt from their recipes, then the pipelines from those. Keep the two files together. Another PC's `pipelines.list` dropped into `shader_lists` (renamed, e.g. `deck_pipelines.list`) is merged the same way as its `shaders.list`; copy both. A release includes the list. A list works for any MSAA setting: one made with MSAA off still covers a PC that plays with 8x, and the other way round. Direct3D 12 renderer only (the Vulkan renderer keeps its own pipeline cache). To make each pipeline only when first needed, as before, set `precreate_pipelines = false` in the settings file.

### Sound
3D sounds (shots, enemies, explosions) fade with distance as on the console: by the console's own DirectSound curve and the rolloff factor the game gives each sound (0.1), so nothing fades before ten times a sound's near distance. 0.9.5 ignored the rolloff factor, which left most 3D sounds and their reverb several dB too quiet. **DEBUG > 3D DISTANCE** switches between **CONSOLE** (default) and **SIMPLE** (as in 0.9.5) to compare.

3D sounds are placed by the console's own HRTF: the filters the game's DirectSound library gives the Xbox's audio chip, read from the game itself, one pair for every 3 degrees round the listener. A sound to one side is louder and brighter in the near ear and reaches the far ear later, and the filters also set a 3D sound's level, as on the console (a shot straight ahead is about 8 dB under what 0.9.5 played). **DEBUG > 3D AUDIO** switches between **CONSOLE HRTF** (default) and **SIMPLE** (the delay between the ears alone, as in 0.9.5).

The reverb is set up by the game's own DirectSound library code, as on the console. That includes the console's long tail: the library sizes its reverb for delay lines a quarter of their real length, so in the missions a sound rings for about 6.5 seconds where the game asks for 1.65 (0.9.5 rang for 1.6). **DEBUG > REVERB** switches between **CONSOLE** (default) and **SIMPLE** (as in 0.9.5); the change is heard from the next room the game sets, such as a stage's start.

On 5.1 the sub channel carries only bass, below 120 Hz, as on the console, whose 5.1 always went out through its Dolby Digital encoder, which limits the sub to that. **DEBUG > 5.1 SUB** switches between **CONSOLE (120 HZ)** (default) and **FULL RANGE** (as in 0.9.5). Stereo and mono leave the sub out, as the console does.

These switches are for checking the port's sound against the console: they sit in the DEBUG page because playing normally, you want CONSOLE on all of them.

### Debug Mode
For reporting a visual glitch: start the game with `run_debug.bat` (in the repository, or beside the exe in a release) instead of the exe. The top right shows **DEBUG MODE  F3: CAPTURE  F4: MARK  F5: AUTO CAPTURE** and a clock, the time since the game started (12:34.5 is 12 minutes 34.5 seconds). It is the log's own clock: each line of `logs\gunvalkyrie.log` starts with the same time in seconds.

- **F3** captures the next frame into `capture\HHMMSS` beside the exe: every draw and its state (`frame.txt`), the shaders made for them, each render target as the frame moves between them and the textures used, as images. **CAPTURED AT 12:34.5** confirms it, and the log gets a line with that time. With frame interpolation on it also saves the frames drawn between: `before.bmp` (the frame before), `between_1.bmp` on, then `final.bmp`, and `frame.txt` ends with what each draw was drawn part way from.
- **F5** turns automatic captures on or off, for a glitch too quick to press F3 for: while on (**AUTO CAPTURE ON** at the top right), each press of fire, boost or dash, on the controller or the keyboard and mouse, captures three frames a fifth of a second apart (folders `HHMMSS`, then `HHMMSS_2` on within the same second).
- **F4** marks a moment without capturing, for a bug that is not a single frame (a sound, a stutter, a wrong path): **MARK 1 AT 12:34.5**, and a numbered line in the log with that time.
- **DEBUG > AUDIO CAPTURE** in the quick menu records the sound until it is turned off again, into `capture\HHMMSS_speakers.wav` (the six speakers), `HHMMSS_stereo.wav` (folded to two as a stereo device hears it) and `HHMMSS_bins.wav` (the 3D sounds and the reverb's input, before the console's effects). Starting the game with `--capture-audio` records from the first sound until the game closes. For comparing the port's sound with a recording of the console's or an emulator's.

Zip the capture folder with `logs\gunvalkyrie.log` to report a glitch, with the times you noted.

Debug mode also keeps the log's information and warning lines, and turns on the Direct3D 12 debug layer, which explains a failed pipeline in the log (it needs the Windows optional feature **Graphics Tools**; without it the game runs as usual). The game runs a little slower in debug mode.

## Settings
Settings are kept in `settings.toml` beside the exe and can be edited while the game is closed. Beside the runtime's own (`display_mode`, `width`, `height`, `render_percent`, `fps_cap`, `vsync`, `anisotropic_filtering`, ...):

| Setting | Values |
|---|---|
| `aspect_ratio` | `"auto"` (widescreen on a 16:9 or wider display), `"4:3"`, `"16:9"` (widescreen on any display) |
| `ultrawide` | `true` fills a display wider than 16:9 (default), `false` keeps 16:9 between black bars |
| `hud_wide` | `true` puts the HUD's sides at the screen's sides (default), `false` keeps it 4:3 in the middle |
| `cutscene_zoom` | `"fill"` (default) zooms the letterboxed cutscenes to fill the display, `"fit"` to the console's width between thin bands, `"off"` as drawn |
| `fps_counter` | `true` or `false` |
| `hide_cursor` | the mouse cursor over the game: `0` hidden once the mouse is still for 2 seconds (default), `1` always hidden, `2` always shown; it shows while the quick menu is open |
| `skip_logos` | `true` skips the SEGA, Smilebit and CRI logos at start, `false` plays them (default) |
| `generated_textures` | `true` uses the upscaled UI once built (default), `false` the game's own |
| `ui_typeface` | `true` the upscaled menu font's letters from its typeface (default), `false` its own |
| `ui_filter` | `"original"` the HUD, menus and text as the game filters them, sharp texels (default), `"bilinear"` smoothed |
| `renderer` | `"d3d12"` (default), `"vulkan"` (for testing, no MSAA yet, see Renderer), `"d3d11"` (the fallback without Direct3D 12) |
| `hdr_output` | `true` HDR10 on a display with Windows HDR on (default), `false` SDR |
| `anti_aliasing` | `"off"` (default), `"fxaa"` or `"smaa"`, over the finished frame |
| `msaa` | samples per pixel the screen is drawn with: `1` (off, default), `2`, `4` or `8` |
| `native_texel_passes` | `true` keeps the small images the game works out from its own data, texel for texel, at the console's resolution (default: Naglfar's Pit's ripples, which drawn at the render scale tile the water with squares), `false` draws them at the render scale with everything else |
| `precreate_pipelines` | `true` makes the pipelines in `pipelines.list` in the background at start (default), `false` each one when a draw first needs it |
| `reverb` | the reverb's settings: `"console"` from the game's own DirectSound library (default), `"simple"` worked out by the port, as in 0.9.5 |
| `audio_3d` | how 3D sounds are placed: `"console_hrtf"` by the console's own HRTF filters (default), `"simple"` by the delay between the ears alone, as in 0.9.5 |
| `sub_lowpass` | on 5.1, `true` the sub channel low-passed at 120 Hz as the console's Dolby Digital output carried it (default), `false` full range, as in 0.9.5 |
| `voice_levels` | each sound's level as the console's voice processor holds it: `"console"` in its 1/64 dB steps, a change glided over 32 samples (default), `"simple"` exact, ramped across each mixing block, as in 0.9.5 |
| `distance_curve` | how 3D sounds fade with distance: `"console"` by the console's own curve and the game's rolloff factors (default), `"simple"` as in 0.9.5 |
| `frame_interpolation` | `true` draws frames between the game's 60 a second up to `fps_cap` (default), `false` the game's own only |
| `modern_controls` | `true` keeps the view and sight where the right stick leaves them, `false` as the console (default) |
| `left_stick_strafe` | with modern controls, `true` the left stick strafes and the right stick turns (default), `false` the left stick turns as the console |
| `look_sensitivity` | how fast modern controls move the view, percent, 25 to 300 (default 100) |
| `invert_right_stick_y` | `true` swaps the right stick's up and down on every controller, `false` as the console (default) |
| `keyboard_mouse` | `true` the keyboard and mouse play as controller 1 (default), `false` the controllers alone |
| `mouse_sensitivity` | how far the mouse turns the view, 1 to 40, 0.005 degrees a count each (default 10) |
| `invert_mouse_y` | `true` the mouse up looks down, `false` up (default) |
| `[keys]` | each action's keys, a list of up to two names (`fire = ["Mouse Left"]`, `boost = ["Space"]`, `next_weapon = ["Wheel Down"]`) |
| `[buttons]` | each of the game's buttons and the controller's button it comes from (`a = "A"`, `right_trigger = "RT"`) |

## Building
### 1. Add the Required Game Files
Place your extracted game files in the `assets` folder: `default.xbe` with the `data` and `Media` folders beside it.

### 2. Install Dependencies
Install [Visual Studio 2022](https://visualstudio.microsoft.com/downloads/) with **Desktop development with C++**, **C++ Clang tools for Windows** and **C++ CMake tools for Windows** (`build.bat` offers to add the last two).

### 3. Build the Project
Run `build.bat`. The first build recompiles the whole game and takes a while. The exe is written to `out\build\release\Gunvalkyrie.exe`, and its log to `out\build\release\logs`.

## Repository Layout
- `config/game.toml`: the recompiler's config, with the XDK function and data addresses in the game's executable.
- `src/common/game_info.cpp`: the game's description for the runtime.
- `src/common/quick_menu.cpp`, `quick_settings.cpp`, `ui_font.cpp`: the quick menu and its pages, adapted from the Links 2004 port's.
- `src/common/pc_controls.cpp`: the keyboard and mouse as controller 1, their bindings and the controller's buttons rebound, adapted from the Links 2004 port's; `src/game/controls.cpp`: modern controls and the mouse look.
- `src/game/options_menu.cpp`: OPTIONS > PC GRAPHICS; `src/game/pause.cpp`: the game held still while the quick menu is open.
- `src/common/ui_upscale.cpp`, `ui_textures.cpp`, `menu_typeface.cpp`, `zip_read.cpp`: the UI upscaler, from the Links 2004 port's, the reader of the game's 2D textures and the menu font drawn from its typeface.
- `fonts`: the quick menu's fonts and the menu font's typeface: Okolaks (OFL 1.1) and IPAMincho (IPA Font License v1.0).
- `src/game/hooks.cpp`: hooks that replace or patch the game's functions.
- `src/game/widescreen.cpp`: the widescreen projection and culling hooks.
- `sdk`: TGP482's Xbox XBE Recomp (upstream of 20 December 2026), plus `sdk/xdk/4134`, the XDK 4134 layout and signatures made for this game, and the runtime changes listed in [PORTING.md](PORTING.md).

## Credits
- [TGP482](https://github.com/TGP482) for [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp), the recompiler and runtime this port is built on.
- [XbSymbolDatabase](https://github.com/Cxbx-Reloaded/XbSymbolDatabase) (Cxbx-Reloaded) and [Cxbx-Reloaded](https://github.com/Cxbx-Reloaded/Cxbx-Reloaded), used as references to find the XDK 4134 functions and render state numbering. None of their code is part of this project.
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) for the overridable function layout and instruction hooks.
- [SMAA](https://github.com/iryoku/smaa) (Jorge Jimenez et al.), its shader and lookup textures in `sdk/runtime/gpu/smaa` (MIT, see `sdk/THIRD_PARTY.txt`); FXAA is a version of Timothy Lottes' FXAA 3.11, from the Links 2004 port.
- [Okolaks](http://www.glukfonts.pl/font.php?font=Okolaks) (Grzegorz Luk): the quick menu's labels, unmodified, in `fonts` under the SIL Open Font License 1.1.
- [IPA Font](https://moji.or.jp/ipafont/) (Information-technology Promotion Agency, Japan): IPAMincho, unmodified, in `fonts` under the IPA Font License Agreement v1.0.
- [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) (Xintao Wang) and [HDcube](https://github.com/Venomalia/HDcube) (Venomalia), downloaded by the UI upscaler on the player's PC; neither is part of this project.
- [Zydis](https://github.com/zyantific/zydis), [toml++](https://github.com/marzer/tomlplusplus), [Dear ImGui](https://github.com/ocornut/imgui) and [SDL](https://github.com/libsdl-org/SDL).

## License
This project is under the MIT license (see `LICENSE`). The `sdk` folder is TGP482's Xbox XBE Recomp, also under the MIT license (see `sdk/LICENSE`). Gunvalkyrie is a trademark of SEGA. This project is not affiliated with or endorsed by SEGA.

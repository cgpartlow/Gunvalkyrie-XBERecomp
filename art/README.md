# Art

The pictures the port's own menu and windows are put together from: the quick menu, its questions, and the setup, upscale
and update windows. They are this project's own work, under its MIT license: modelled and rendered in 3D by the scripts in
the repository's `art/blender`, in the manner of the game's menus. None of the game's art is in them.

- `menu.png`: the quick menu.
- `ask.png`: a question, such as **Exit Gunvalkyrie?**
- `work.png`: a window with a progress bar.
- `parts.png`: what lights up, moves or comes more than once: the light in the tubes, buttons, lamps, switches, key caps, the
  gauge's needle.
- `steam_name.png`: the game's name on the pictures **SYSTEM > STEAM** makes for the Steam library (the same as
  `linux/steam/words.png`).

They are drawn for a screen 2160 pixels high and fitted to the player's as the game starts. The letters are not in them,
but for the maker's plates: those are drawn over them in Eden Mills (the `fonts` folder).

**Changing them by hand.** Open one in any image editor and save it as a PNG with transparency (8 bits a color, not
interlaced), at the same size and with everything in the same place: the port knows where the tubes, screens and gauges are.
Without this folder the menu still works, drawn plain.

The Linux launcher's pictures are in the `linux` folder, made from the same parts by `blender/launcher.py`.

**The scripts.** The metals are in `blender/parts.py`, the machines in `blender/scenes.py`, the painted glass, boards and
dials in `blender/paint.py`, and the last touches in `blender/finish.py`.

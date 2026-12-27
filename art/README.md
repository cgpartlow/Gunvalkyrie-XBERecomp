# Art

The pictures the port's own menu and windows are put together from: the quick menu, its questions, and the setup, upscale
and update windows. They are this project's own work, under its MIT license: modelled and rendered in 3D by the scripts in
the repository's `art/blender`, in the manner of the game's menus. None of the game's art is in them.

- `menu.png`: the quick menu.
- `ask.png`: a question, such as **Exit Gunvalkyrie?**
- `work.png`: a window with a progress bar.
- `parts.png`: what lights up, moves or comes more than once: the light in the tubes, buttons, lamps, switches, key caps, the
  gauge's needle.

They are drawn for a screen 2160 pixels high and fitted to the player's as the game starts. The letters are not in them,
but for the maker's plates: those are drawn over them in Eden Mills (the `fonts` folder).

**Changing them by hand.** Open one in any image editor and save it as a PNG with transparency (8 bits a color, not
interlaced), at the same size and with everything in the same place: the port knows where the tubes, screens and gauges are.
Without this folder the menu still works, drawn plain.

**Making them again.** `python blender/make.py` renders them all, in about half an hour on two processor cores
(`pip install bpy opencv-python-headless numpy`, with Python 3.13; Blender comes as the `bpy` module).
`python blender/make.py 8 8` is a quick, rough look. The metals are in `blender/parts.py`, the machines in
`blender/scenes.py`, the painted glass, boards and dials in `blender/paint.py`, and the last touches in `blender/finish.py`.

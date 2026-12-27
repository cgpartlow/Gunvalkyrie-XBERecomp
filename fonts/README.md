# Fonts

The game's own two typefaces, both free to share.

- **Eden Mills Bd.otf**: Eden Mills Bold (version 4.108) by Ray Larabie (Typodermic Fonts), the typeface of the game's
  menus, HUD and credits, which name him. The quick menu (F1), the FPS counter and the port's windows outside the game
  are lettered in it (`src/common/ui_font.cpp`), and the upscaled UI (GRAPHICS > BUILD UPSCALED UI) draws the words in
  the game's own pictures again from it (`src/common/ui_words.cpp`). Released in 2022 under the Creative Commons Zero (CC0 1.0) public domain
  dedication: no rights reserved. Unmodified. From https://typodermicfonts.com/public-domain/
- **ipam.ttf**: IPAMincho (IPA Font, version 003.03) by the Information-technology Promotion Agency, Japan: the free
  Mincho made to MS Mincho's metrics, whose half width letters the font of the game's messages is. The upscaled UI
  (GRAPHICS > BUILD UPSCALED UI) can draw that font again from it (`src/common/menu_typeface.cpp`); GRAPHICS > UI FONT
  picks it (TYPEFACE) or the font's own letters with rebuilt edges (ORIGINAL). Redistributed unmodified under the IPA Font
  License Agreement v1.0 (`IPA_Font_License_Agreement_v1.0.txt`); its own readme is `Readme_IPAfont00303.txt`. From
  https://moji.or.jp/ipafont/ (the Debian package `fonts-ipafont-mincho` carries the same file).

# Fonts

The quick menu (F1) is drawn in the game's look with these (`src/common/ui_font.cpp`): Okolaks for its labels, like
the thin art deco capitals of the game's own menus, and IPAMincho for its sentences, the game's text font.

The upscaled UI (GRAPHICS > BUILD UPSCALED UI) can draw the game's menu font again from this typeface
(`src/common/menu_typeface.cpp`); GRAPHICS > UI FONT picks it (TYPEFACE) or the font's own letters with rebuilt edges
(ORIGINAL).

- **ipam.ttf**: IPAMincho (IPA Font, version 003.03) by the Information-technology Promotion Agency, Japan: the free
  Mincho made to MS Mincho's metrics, whose half width letters the game's menu font is. Redistributed unmodified
  under the IPA Font License Agreement v1.0 (`IPA_Font_License_Agreement_v1.0.txt`); its own readme is
  `Readme_IPAfont00303.txt`. From https://moji.or.jp/ipafont/ (the Debian package `fonts-ipafont-mincho` carries the
  same file).
- **okolaksRegular.ttf**, **okolaksBold.ttf**: Okolaks by Grzegorz Luk (glukfonts.pl), under the SIL Open Font
  License 1.1 (`OFL_Okolaks.txt`), unmodified. From the Debian package `fonts-okolaks`.

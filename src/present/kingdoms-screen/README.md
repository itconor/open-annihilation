# TA: Kingdoms screens

Draws a TA: Kingdoms screen from its layout
([layout reader](../../formats/kingdoms-gui/README.md)) and the pictures the
layout names: each widget shown with the picture of the state it rests in
and that state's caption in the widget's font. What the game fills in as it
runs (lists, chat, the names a placeholder caption stands for) is not drawn:
a caption is shown as the layout writes it. Nothing in the game shows a
Kingdoms screen yet.

Target `oa-present-kingdoms-screen`, header `oa/present/kingdoms_screen.hpp`,
namespace `oa::present::kingdoms_screen`.

## Entry points

- `resting_state` picks the state a widget shows when nothing is happening
  to it.
- `render` draws a layout onto a surface of a given size. The caller
  supplies each picture, in the colours it is drawn with, through
  `Pictures`, and each font through `Fonts`.
- `text_width` measures a line of text in a font.

## State

None. `render` reads its arguments and returns a surface.

## What was found from the game's screens

No public description of the format gives these; each was settled by
drawing the game's own screens and looking.

- A widget's rectangle is in screen coordinates, whatever it lies inside.
- Widgets are drawn in the order the layout gives them, a parent before its
  children.
- A picture of kind 9 has its top left corner on the widget's. The origin
  the animation frame carries is not used.
- A picture of kind 18 has its bottom right corner on the widget's. The
  game animates these through frames of several sizes; the main menu's
  three doors are the case measured.
- A button rests in its third state and a checkbox in its fourth. A screen's
  background is the picture of its second state.
- A widget whose first rectangle flag is zero is taken to be hidden, with
  its children. This is a guess: 20 widgets in the game's files have it.
- A picture's colours are the palette of the PCX file of the same name
  beside it (`anims/mainscreen.gaf` and `anims/mainscreen.pcx`). The main
  palette and the interface palette give noise.

## Fonts

A font is three files of one name in `fonts/` (a few lie in `anims/`):

- `NAME.gaf`: one sequence of 256 frames, a picture for each byte value. A
  frame's width is how far the pen moves; its origin is the point that lies
  on the pen, so its vertical origin is the rows it stands above the
  baseline.
- `NAME.pcx`: the font's colours, as for any picture. The two Times New
  Roman fonts have none; they are drawn in the widget's colour, read as
  alpha, red, green, blue. That reading gives white and dark grey text
  where the game's screens want them, and is not otherwise confirmed.
- `NAME.tdf`: a `[Kerning Table]` with `Tracking`, `NumeralTracking` and
  blocks of pairs, `Te = -2;`, each added between those two characters.

Still guessed, from how the screens look:

- A caption is one line, with its capitals centred in the widget's height.
- Alignment 1 is left and 2 is right; every other value, 0 among them, is
  centred. A few captions carry 9, 16, 17 and -17.
- Whether two pairs of one block that differ only in case (`Aa`, `aA`) are
  both kept has not been checked: the TDF reader sorts keys without regard
  to case.

## Invariants

- A pixel is copied when its alpha is not zero; nothing is blended.
- Pictures are clipped to the surface, which is at most 8,192 on a side.
- A widget whose resting state names a picture that is not supplied draws
  nothing and is counted in `Surface::missing_pictures`.

## Tests

`kingdoms-screen` draws a layout made in the test from pictures of single
colours and checks the resting state of each widget type, where a picture
of each kind lands, drawing order, undrawn pixels, clipping at every edge,
hidden widgets, missing pictures and the sizes refused. For captions it
checks a line's width with tracking, numeral tracking and kerning, where
the line lands for each alignment, a glyph's origin, a font's own colours
and a tinted one, a caption over a picture, and a missing font.

## Tool

`oa-render-kingdoms-screen LAYOUT OUTPUT.png ARCHIVE...` draws a layout out
of the game's archives at 640 by 480. `LAYOUT` is a `.gui` file on disk or
its path inside an archive, such as `guis/mainmenu.gui`. Of an archive file
several archives hold, the newest record's is read, as the game does. It
exits 1 when a picture or a font could not be loaded, and says which.

Of the game's 112 layouts, 98 draw with every picture: 1,043 of the 1,062
pictures the resting states name. All 508 captions find their font. Not drawn: the pictures of `gui.gaf`,
which has no palette file of its name (12 layouts); `TitleScreen.tsf`, a
kind of picture not read here (1); and `guis/byhouse0.gui`, which the
layout reader refuses.

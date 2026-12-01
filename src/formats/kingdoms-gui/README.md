# TA: Kingdoms layout files

Reads the screen layout files of TA: Kingdoms, `guis/*.gui`. They share a
name and a purpose with Total Annihilation's layout files and nothing else:
one is a tree of widgets written as decimal numbers and counted strings.
Nothing in the game reads one yet.

Target `oa-formats-kingdoms-gui`, header `oa/formats/kingdoms_gui.hpp`,
namespace `oa::formats::kingdoms_gui`.

## Entry points

- `parse` returns the file's widget, with the widgets inside it, or a
  `DecodeError` with its file offset.
- `type_field_count` gives how many numbers a widget type writes ahead of
  the part every widget shares.
- `widget_count` counts a widget and all inside it.

## The format

A file is values with white space between them. A number is decimal, with a
minus sign or without. A string is its length in bytes, one space, and that
many bytes; a length of zero stands alone. The game writes a space after
every value, a line end after each part and a blank line between widgets;
the reader takes any white space.

A widget is, in order:

| Part | Values |
| --- | --- |
| type | one number |
| the type's own | a fixed count of numbers for each type; see below |
| shared part | `1` |
| rectangle | `2`, x, y, width, height, four flags |
| colour | `3`, four numbers of 0 to 255 |
| cursor | `1`, a file name, an entry name |
| font | `1`, a file name |
| name | a string |
| behaviour | one number, 0 to 3 |
| states | a count *n* |
| pictures | *n*, then *n* of: `1`, a file name, an entry name, a frame, a kind |
| captions | *n*, then *n* of: `2`, an alignment, a string |
| sounds | *n*, then *n* of: `1`, a file name |
| help | `2`, an alignment, a string |
| children | a count, then that many widgets |

The file is the outermost widget. Its help string holds the screen's keys,
as `#Enter#Play#Esc#Previous`. A button's three states are disabled, pressed
and released; a checkbox has five.

| Type | Numbers of its own | Taken to be |
| ---: | ---: | --- |
| 1 | 0 | a dialogue: the outermost widget of 87 files |
| 2 | 0 | a screen or a panel |
| 4 | 1 | a button |
| 5 | 2 | a checkbox |
| 7 | 6 | a text entry |
| 9 | 1 | a frame that groups widgets |
| 12 | 6 | a scrollbar |
| 14 | 3 | a scrollbar's button |
| 15 | 10 | a list |
| 16 | 5 | a gauge |
| 17 | 1 | a radio button |
| 18 | 3 | a button that cycles through its states |
| 19 | 1 | a picture or a label |
| 21 | 24 | a text view |

The first number of a type's own is 1, 2 or 3 and reads as that type's
version. A list's are `2`, then `3` and four numbers laid out as a colour,
then four more; a text view's close with two such colours.

## What is not known

- What the widget types are called in the game. The names above come from
  the files' own widget names and from
  [KBot's notes](https://github.com/coreprime/kbot/blob/main/docs/formats/takgui.md),
  which describe a button and list ten of the types.
- What a type's own numbers mean, beyond the version and the colours.
- What the four rectangle flags, the behaviour number and a picture's kind
  (9, 18, or 0 beside no picture) mean.
- Which end of the colour is alpha. Opaque white is `255 255 255 255`.
- Alignments other than 0, 1 and 2: a few captions carry 9, 16, 17 and -17.

The reader keeps all of these as the numbers the file gives.

## State

None. `parse` reads its argument and returns a result.

## Invariants

- Each part must open with its number, and a widget's state count must come
  the same four times; a file that breaks either is refused as `malformed`.
- A string must be followed by white space or the end of the file, so a
  length that is too short is caught at the string.
- A widget type outside the table is refused as `unsupported_version`: the
  count of its own numbers cannot be guessed.
- A file is at most 16 MiB, with at most 65,536 widgets nested at most 64
  deep, 256 states to a widget and 4,096 bytes to a string.

## The game's files

The game ships 139 layout files across its archives, counting each
archive's copy. 138 parse, to 3,579 widgets and 10,090 states, and every
value matches an independent decode. One is refused: `guis/byhouse0.gui` of
`meta.hpi` gives the length 23 for a 24-byte file name.

## Tests

`kingdoms-gui-format` reads back every value of a screen written in the
test, with a label, a button and a frame holding a list and a cycling
button; strings with spaces; and refuses every cut-short prefix, unknown
types, parts that open wrongly, bad numbers and strings, unequal state
lists, missing children and nesting past the limit.

`oa-kingdoms-gui-inspect FILE...` prints each file's widget and state
counts and a hash of every value; `oa-kingdoms-gui-inspect --tree FILE`
prints one file as an indented tree.

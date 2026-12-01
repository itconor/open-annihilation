# TA: Kingdoms terrain

Puts the terrain of a TA: Kingdoms map together as packed RGB. A Kingdoms
map holds no terrain pixels: each 32-pixel square names a picture and the
32-pixel square of that picture it shows (see the
[TNT reader](../../formats/tnt/README.md#ta-kingdoms-maps)). The pictures are
JPEG files, read by the [JPEG reader](../../formats/jpeg/README.md). Nothing
in the game draws a Kingdoms map yet.

Target `oa-present-kingdoms-terrain`, header `oa/present/kingdoms_terrain.hpp`,
namespace `oa::present::kingdoms_terrain`.

## Entry points

- `pixel_width` and `pixel_height` give the size of a map's terrain.
- `picture_names` lists the pictures a map names.
- `render` draws a rectangle of the terrain. The caller supplies decoded
  pictures by name through `Pictures`; each name inside the rectangle is
  asked for once.

## State

None. `render` reads its arguments and returns a surface.

## Invariants

- A pixel is a copy of the picture's pixel. Nothing is filtered, lit or
  shaded by height.
- A square whose picture is not supplied, or does not reach the square the
  map names, is left black and counted in `Surface::missing_squares`.
- A viewport must lie inside the terrain and hold at most 256 megapixels;
  it is checked before the surface is allocated.
- A map with an odd width or height in cells has a last cell outside the
  terrain squares; the terrain stops at the last whole square.

## Tests

`kingdoms-terrain` draws a map of six squares from pictures made in the
test and checks every pixel of the whole map and of a crop that cuts through
squares, the squares left black, and the viewports that are refused.

## Tool

`oa-render-kingdoms-terrain` draws a map out of the game's archives:

```
oa-render-kingdoms-terrain [--crop X Y WIDTH HEIGHT] [--shrink N]
    MAP OUTPUT.png ARCHIVE...
```

`MAP` is a `.tnt` file on disk or its path inside an archive, such as
`kmap/NAME.tnt`. The archives are `.hpi` and `.kmp` files; the terrain
pictures are in the game's `terrain.hpi` and `IPData.hpi`. `--shrink N`
averages each N by N block into one pixel. It exits 1 when a picture is
absent or unreadable or a square is left black.

`oa-render-kingdoms-terrain --overview MAP OUTPUT.png ARCHIVE...` writes the
picture the map file holds of itself instead, in the colours of the kingdom
its description file names; the archives must hold that file and the
kingdom's palette (`data.hpi`, `IPData.hpi`).

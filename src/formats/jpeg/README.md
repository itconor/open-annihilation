# JPEG pictures

Reads baseline JPEG files to packed RGB. TA: Kingdoms keeps its terrain in
them: a map names a `terrain/*.jpg` picture for each 32-pixel square (see
the [TNT reader](../tnt/README.md#ta-kingdoms-maps)). Nothing in the game
reads a JPEG yet.

Target `oa-formats-jpeg`, header `oa/formats/jpeg.hpp`, namespace
`oa::formats::jpeg`.

## Entry points

- `has_signature` recognises a JPEG file.
- `decode` returns the picture's width, height and `width*height*3` bytes of
  red, green and blue, or a `DecodeError` with its file offset.

## What it reads

- Sequential DCT with Huffman coding (frame markers `C0` and `C1`), eight
  bits a sample.
- One component (greyscale), or three taken as Y, Cb and Cr, each sampled
  once or twice along each axis.
- One scan that holds every component, with or without restart markers.
- Quantisation tables of 8 or 16 bits. Application and comment segments
  are stepped over.

Progressive, lossless, arithmetic-coded and 12-bit pictures are refused as
`unsupported_version`. A picture split over several scans, a sampling
factor above two, and two or more than three components are refused as
`malformed`. No colour profile, orientation or Adobe colour transform is
applied.

## State

None. `decode` reads its argument and returns a result.

## Invariants

- All arithmetic is integer, so a file decodes to the same bytes on every
  platform. The inverse transform is two passes of a 13-bit fixed-point
  cosine table; colour conversion is 16-bit fixed point.
- A component stored at half size is doubled with a triangle filter: three
  parts the nearest stored sample, one part the next nearest, the edge
  repeating.
- The pixels are close to another decoder's, not identical. Against
  libjpeg over a sample of the game's terrain the largest difference was 3
  levels of 255 and the mean under 0.1.
- A file is at most 256 MiB, a side at most 16,384 pixels and a picture at
  most 64 megapixels; a larger one is refused before its planes are
  allocated. A file that ends early, a Huffman code no table holds, a
  coefficient past the block's end and a restart marker out of turn stop the
  decode with an error.

## Tests

`jpeg-format` decodes five small pictures, made for the test from computed
gradients, to pinned sizes, pixels and hashes: chroma at full size, at half
width, and at half width and height, one with restart markers and one
greyscale. It refuses every cut-short prefix of each, the frame types it
does not read, bad sizes, sampling and tables, a second scan and a restart
marker out of turn, and steps over a comment and fill bytes.

`oa-jpeg-inspect FILE...` prints each file's size and a hash of its pixels;
`oa-jpeg-inspect --png FILE OUT.png` writes one as PNG, for comparison with
another decoder.

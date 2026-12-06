# Brand tint mockups (#102)

**Mockup, not the game.** Nothing here was seen in the game: the screens are GDI painters and cannot run where this was made.

`sheet-all-accents.png` shows the brand's isotype and logotype (`mod/brand/*.png`) after the tint, one row per accent, the first row being the brand red
untouched. The pictures are drawn on the interface's background colour (`#121110`) at half size. The tint is **the DLL's own code**:
`tint_tool.cpp` includes `src/ui/brandtint.cpp` and runs it natively with g++ over the raw pixels of the PNGs (ImageMagick converts to and from raw);
there is no second implementation in Python.

Regenerate it from the repository root (needs g++ and ImageMagick): `sh docs/mockups/theme-tint/make-mockups.sh`.

## What the tint does

`src/ui/brandtint.{h,cpp}`, constants at the top of the `.cpp`:

- Measured on the PNGs (chroma = max - min of the channels, 0-255): the red of the isotype and the red lettering are at hue -10..+10 degrees with HSL
  saturation 0.6-1.0; the marble of the bust and the white letters are at hue +15..+55 with at most 58 of chroma, and most of them under 30.
- A pixel moves by `weight = chroma ramp (24 -> 64) x hue ramp (8 -> 22 degrees from the brand red)`, both smoothstep. Marble and lettering stay
  byte for byte where the weight is 0 (the unit test pins neutrals and warm greys). Counting the visible pixels of the real art: isotype 55.2 % move fully,
  2.6 % partly (the edges where the red meets the bust, and dark shades), 42.2 % do not move; logotype 18.4 %, 0.0 %, 81.6 %. As a picture, the bust is
  black (0) and the laurel and the disc are white (1).
- A moving pixel keeps its lightness and its offset from the brand red's hue (so the texture stays), takes the accent's hue, and its saturation is
  multiplied by the accent's over the brand red's (HSL, `0.7` for the brand red).
- A grey accent has no hue: the red goes grey (saturation 0), lightness kept. The alpha is never touched.
- The brand red itself is skipped (no pass over the pixels), so the default look is byte-identical.

## What looks good and what does not (my reading, the maintainer decides)

- **Good:** bronze (`#c9a05a`, the Caesar case), gold, orange. Warm accents keep the crown's weight.
- **Fine:** green, cyan. Readable, a little flat.
- **Bad:** blue (`#3a6fd8`) and above all purple (`#8a4fd0`). Lightness is kept from the red, which is dark (HSL L 0.14-0.50), and a blue or a violet of
  the same HSL lightness is much darker to the eye than a red, so the word RESURRECTED and the side rules almost sink into the background. A
  cold accent probably needs a lift in lightness: a constant, not added, because it is a taste call (question in the PR).
- **Dull:** white/grey (`#dcdcdc`): the crown turns grey, which is coherent but lifeless next to the white lettering; the word RESURRECTED is the
  weakest part. Alternative: leave the logo red when the accent has no hue.

## Files

- `make-mockups.sh`: builds the sheet.
- `tint_tool.cpp`: tiny command-line wrapper over `src/ui/brandtint.cpp` (`tint` and `mask`), not part of the DLL.
- `sheet-all-accents.png`: the result.

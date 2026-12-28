# Original disc lettering

This is a reference for the 0.1.0 artwork. In 0.2.0 the port builds an atlas
at the output resolution from the fonts embedded by `scripts/embed_fonts.py`.
STIX Two Text and Liberation Sans follow the menu lettering, Risque covers
dialogs, and Bree Serif and Lato handle the table and controls. The menu
renderer places individual letters using the bounds recorded for each word.
The disc inspection tool below is optional.

`scripts/extract_hud.py --bin FILE --out FILE` reads the raw data track of
SLUS-00659 and writes a C++ header. The header contains game artwork: it belongs
in the build folder and is never committed or published.

## Source

The game has no character table for "Player 1", "practice" or "free". They are
whole phrases inside 4-bit textures, repeated in every stage pack. Letters are cut
from the first copy of two of them, each checked by SHA-256 before use:

| Texture | Sector | Offset | VRAM | Size |
|---|---|---|---|---|
| Table phrases | 1660 | 1932 | 640,256 | 256x256 |
| Player and rule names | 1676 | 1996 | 704,256 | 256x128 |

- From the disc: `A-I K-P R S T W Y`, `a-p r-y`, `0-9`, `- + / . ' " ( )`.
- `Y` comes from a red phrase and `I`, `K` and `E` from red or white titles of the
  same style; only their intensity is kept.
- Drawn for this port in the same style: `J Q U V X Z z , : ; ! ? [ ] %` and the
  accents. The table phrases do not contain these characters.
- Derived: `q` is a mirrored `p`; `¿ ¡` are `? !` turned around; accented letters
  combine their base letter with a drawn accent.

## Metrics

Capitals are 7 rows, lowercase bodies 5, descenders 3. Letters are one column
apart, so `advance` is the ink width plus one. The game kerns a few pairs by one
column; the header does not. The game draws at 512x240 shown at 4:3, so a texel
is 0.625 times as wide as it is tall (`kPixelAspect`). `ink` leaves out the dark
one-pixel edge that surrounds the original phrases.

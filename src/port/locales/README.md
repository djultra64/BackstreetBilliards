# Backstreet Billiards translations

The game uses English, Latin American Spanish, Brazilian Portuguese, French,
Italian and German, in that order. Each UTF-8 file has one row per message,
without a header. Separate fields with tabs. Write a line break as `\n`.
Keep the original number of rows in lists and columns.

- `interface.tsv` uses an English label followed by five translations.
  For text printed on artwork, `paint:` keys identify an image and sometimes
  the position of a sprite. English keeps the artwork from the disc.
- `passages.tsv` uses a 16-digit lowercase ID followed by five translations.
  The ID is 64-bit FNV-1a over the original message, skipping bytes up to and
  including ASCII space. The English dialogue comes from the player's disc.
- `tutorial.tsv` uses a lesson ID followed by all six languages. Keep the
  action names in braces so the game can show the current bindings.

CMake runs `scripts/embed_languages.py` to check and embed the catalog. A
missing translation leaves the original label, passage or image in place.
The language setting lives in `language.ini` alongside the player's control
preferences. Changing it applies to the next frame.

# Third-party code and fonts

| What | Where | Used for | Licence |
|------|-------|----------|---------|
| [stb_image](https://github.com/nothings/stb) 2.34 | `src/third_party/stb_image.h`, unmodified | reading an art pack's PNGs | public domain or MIT, text at the end of the file |
| [stb_truetype](https://github.com/nothings/stb) 1.26 | `src/third_party/stb_truetype.h`, unmodified | the parchment interface's letters | public domain or MIT, text at the end of the file |
| [font8x8](https://github.com/dhepper/font8x8) by Daniel Hepper | `src/font8x8.h` | the 8-bit interface's letters | public domain |
| [ymfm](https://github.com/aaronsgiles/ymfm) by Aaron Giles | fetched by CMake | the AdLib's YM3812 | BSD 3-Clause |
| [SDL2](https://www.libsdl.org) | installed, or fetched by CMake (2.30.10) | window, graphics, sound, controllers | zlib |
| [Grenze](https://github.com/Omnibus-Type/Grenze) by the Grenze Project Authors | not in git: `ui/font.ttf` of the art pack | the parchment interface's typeface | SIL Open Font License 1.1 |

Whoever passes on a built program must include ymfm's licence (`LICENSE` in its source) with it.
Whoever passes on the art pack must include Grenze's, which is beside it as `ui/font-licence.txt`.

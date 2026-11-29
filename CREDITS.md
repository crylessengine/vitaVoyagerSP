# Credits

vitaVoyager-SP stands on the work of many people. Thank you.

## Engine and game code

| Project | Author | What it provides | License |
|---|---|---|---|
| vitaVoyager-SP (this port) | crylessengine | Vita single-player integration, module loader, audio, video, performance tools, documentation. Written with substantial help from an AI coding assistant (Claude, by Anthropic). | GPLv2 or later (engine) |
| [Quake III Arena](https://github.com/id-Software/Quake-III-Arena) | id Software | The original engine source | GPLv2 |
| [ioquake3](https://ioquake3.org/) | ioquake3 contributors | The maintained engine the later forks build on | GPLv2 |
| [lilium-voyager](https://github.com/zturtleman/lilium-voyager) | Zack Middleton (zturtleman) and contributors | Elite Force Holomatch engine based on ioquake3 | GPLv2 |
| [vitaVoyager](https://github.com/Rinnegatamante/vitaVoyager) | Rinnegatamante | The Vita port this repo is forked from: platform layer `code/psp2/`, vitaGL GL1 renderer, QVM JIT, LiveArea artwork | GPLv2 |
| [VoyagerSP-Android](https://github.com/imjustadudegamer/VoyagerSP-Android) | imjustadudegamer | SP engine integration, the SP bridge (`sp/`), and the `efgame/android/` compat layer | GPLv2 (`efgame/` is STEF-licensed) |
| [Elite-Reinforce](https://github.com/kugelrund/Elite-Reinforce) | kugelrund | The maintained build of Raven's SP game source | STEF Game Source License |
| Star Trek: Voyager - Elite Force SP game source | Raven Software | `efgame/src`: game, cgame, ICARUS and UI | STEF Game Source License (see `LICENSES/`) |

## Libraries

| Library | Author | License |
|---|---|---|
| [vitaGL](https://github.com/Rinnegatamante/vitaGL) | Rinnegatamante | LGPL-3.0 |
| [FFmpeg](https://ffmpeg.org/) | FFmpeg developers | LGPL-2.1-or-later. Our build (`tools/build_ffmpeg_bink.sh`) is minimal and Bink-only, without `--enable-gpl`. |
| libmad 0.15.1b (`code/libmad-0.15.1b`) | Underbit Technologies | GPLv2, built from source |
| libogg, libvorbis | Xiph.Org Foundation | BSD-3-Clause |
| speexdsp | Xiph.Org Foundation | BSD-3-Clause |
| zlib | Jean-loup Gailly, Mark Adler | zlib license |
| libpng | libpng authors | libpng license |
| libjpeg | Independent JPEG Group | IJG license |
| zstd | Meta | BSD-3-Clause (also GPLv2 dual) |
| mathneon | see its repository | see its repository |
| [VitaSDK](https://vitasdk.org) toolchain | VitaSDK contributors | newlib; libstdc++ under the GCC Runtime Library Exception |

`libshacccg.suprx` is not distributed; users extract it from their own console.

## Trademarks and disclaimer

Star Trek and related marks belong to Paramount/CBS Studios. Elite Force is published by Activision and developed by Raven Software. This is an unofficial, non-commercial fan port, not affiliated with or endorsed by them. No game assets are included.

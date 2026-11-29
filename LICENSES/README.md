# Licenses

This project combines parts under different licenses. Which license covers what:

| Part | Where | License | Text |
|---|---|---|---|
| Engine (`eboot.bin`): Quake III Arena / ioquake3 / lilium-voyager engine code, vitaVoyager Vita layer, SP engine integration and bridge | `code/`, `sp/`, `Makefile`, `tools/` | GPLv2 or later (file headers say "or any later version") | [GPL-2.0.txt](GPL-2.0.txt) |
| SP game, cgame, ICARUS and UI modules, built as `modules/efgame.mod` and `modules/efui.mod` | `efgame/src/` | Raven Software "STEF Game Source License" (Limited Use Software License Agreement, January 11, 2000) | [STEF-Game-Source-License.txt](STEF-Game-Source-License.txt) |
| Compat layer for the modules | `efgame/android/` | Came with VoyagerSP-Android, which designates `efgame/` as STEF-licensed; treat as covered by the STEF license | same |
| Libraries linked into the engine | see [CREDITS.md](../CREDITS.md) | each library's own license (LGPL, BSD, zlib, ...) | upstream |
| Game data (pak files, videos) | not included | belongs to the rights holders; supplied by the user from the retail game | - |

## Two separate works

The STEF-licensed game code is **not linked into the GPL engine**. It is built as separate files (`efgame.mod`, `efui.mod`) that the engine loads at run time through the `GetGameAPI` / `GetUIAPI` function tables, the same arrangement as the retail `efgamex86.dll`, Elite-Reinforce and VoyagerSP-Android. The GPL therefore covers the engine only, and the STEF license covers the modules only. The VPK carries these license texts in `licenses/`.

## STEF license in short

This is a summary, not a substitute for the text. Read [STEF-Game-Source-License.txt](STEF-Game-Source-License.txt) (the original `.doc` in `efgame/` is authoritative). The points that matter here:

- Distribution is allowed free of charge, for non-commercial purposes, by electronic means only, and only if the license accompanies each copy.
- Modifications ("New Creations") are allowed only for operation with the full retail game, and may not be sold or otherwise commercially exploited.
- Renting, selling, leasing, commercial use and removal of legal notices or anti-piracy measures are prohibited.
- All rights not granted stay with Raven.

This port is free, non-commercial, distributed electronically, and needs the user's own retail game data. It includes no game assets.

## Trademarks

Star Trek and related marks belong to Paramount/CBS Studios. Elite Force is published by Activision and was developed by Raven Software. This is an unofficial fan port, not affiliated with or endorsed by them.

## Libraries not distributed

`libshacccg.suprx` (Sony shader compiler) is not distributed. Users extract it from their own console.

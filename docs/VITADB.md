# VitaDB listing (ready to paste)

**Title:** vitaVoyager-SP

**Author:** crylessengine

**Version:** 1.0

**Tags:** 3d, fps, commercial, singleplayer, port

## Description

A PS Vita port of the Star Trek: Voyager - Elite Force single-player campaign, based on vitaVoyager by Rinnegatamante (which runs the Holomatch multiplayer), lilium-voyager, VoyagerSP-Android and Raven Software's released Elite Force SP game source.

No game data is included. You need your own copy of the retail game (GOG or CD with the official patch). The Raven game code is distributed as separate module files under Raven's "STEF Game Source License" (free, non-commercial, electronic distribution only); the engine is GPLv2. Unofficial fan port, not affiliated with or endorsed by Paramount/CBS, Activision or Raven Software.

The port was written with substantial help from an AI coding assistant (Claude).

## Requirements

- `libshacccg.suprx` in `ur0:data/` (extract it yourself; not included)
- Retail game data: `pak0.pk3`, `pak1.pk3`, `pak2.pk3`, `pak3.pk3` from the BaseEF folder of the GOG or CD version, copied to `ux0:data/voyagersp/baseEF/`

## Changelog

**v1.0** - first release
- Full single-player campaign, with saving and loading
- Voice-over and music
- Cutscenes: the original Bink videos, decoded on a separate CPU core
- 30 fps lock
- Performance overlay and performance log

## Known issues

1. Loading times: a level load takes about 30-45 seconds.
2. Black star background: sky boxes are not drawn, so space seen through windows and viewscreens (e.g. the Voyager bridge, Virtual Voyager decks) and some skylights is solid black.
3. The frame rate can fall below 30 fps in heavier areas (CPU-bound).
4. Mirrors render black; save-game thumbnails are blank.

## Other fields

- **AI Usage:** Yes
- **Data files:** none (commercial game; the user supplies the game data)
- **Source code:** https://github.com/crylessengine/vitaVoyagerSP
- **Release page:** https://github.com/crylessengine/vitaVoyagerSP/releases

## Before submitting

- [x] Screenshots (960x544, from a Vita): `docs/screenshots/01-borg-combat.jpg` ... `06-borg-console.jpg` (the raw PNGs are bigger; VitaDB accepts either)
- [x] Public repo: https://github.com/crylessengine/vitaVoyagerSP (fork of Rinnegatamante/vitaVoyager)
- [x] GitHub release v1.0 with `vitaVoyagerSP.vpk`: https://github.com/crylessengine/vitaVoyagerSP/releases/tag/v1.0
- [ ] Check the VPK contains `modules/efgame.mod`, `modules/efui.mod` and `licenses/`
- [x] Rinnegatamante (vitaVoyager author, VitaDB maintainer) is reached through the submission issue below
- [x] Submitted: https://github.com/Rinnegatamante/VitaDB-contributions/issues/378 (AI status: vibecoded), added to VitaDB
- [x] Update to 1.1: https://github.com/Rinnegatamante/VitaDB-contributions/issues/380 (for later versions: new issue titled "[UPDATE] vitaVoyagerSP vX.Y" with the changelog)

# vitaVoyager-SP — working status

Updated 2026-11-29. Repo: https://github.com/crylessengine/vitaVoyagerSP. `master` = releases (v1.0 tagged and released 2026-11-29), `sp` = development; fast-forward master to sp for a release.

## How to build and test
- Build (WSL): `<build script> "<repo as a WSL path>"`
  (copies the tree to `~/vvsp`, builds FFmpeg once if missing, then `vitaVoyagerSP.vpk`; log in `<build log>`). `make BINK=0` builds without cutscene support.
- Cutscene MP4s: `python tools/convert_videos.py <BaseEF/pak0.pk3> builds/video <path to ffmpeg>` (gyan.dev full build), copy to `ux0:data/voyagersp/baseEF/video/`.
- Emulator: Vita3K in `<vita3k dir>`, data in its user data folder (game data,
  libshacccg and MP4s installed). Update the eboot by unzipping it from the VPK into `ux0\app\VOYAGERSP`.
  Run: `Vita3K.exe --frontend sdl -r VOYAGERSP`. **Never start/stop/restart the emulator while the user may be using
  it; ask first.** Vita3K loads the eboot at ELF addresses and has no CDRAM limit (hardware differs).
- Logs: `ux0:data/voyagersp/efsp.log` (bridge, movie, perf, exit), `baseEF/qconsole.log` with `set logfile 2`.
- Hardware dumps: `<Vita data dir>/psp2core-*.psp2dmp` → `python -I tools/parse_psp2dmp.py <dump> vitaVoyagerSP.elf 0x81000000 0x813c0000`,
  then addr2line against the exact build that crashed (the Vita relocates the eboot).

## Done (all on the Vita unless noted)
- Boot, menus, missions, map transitions, saving/loading.
- MP3 voice/music (libmad ABI), smoother resampling, audio driver rewritten (stutter fix).
- Cutscenes: converted MP4 via sceAvPlayer (hardware), Bink software fallback, `vita_video 0/1/2`.
- Perf overlay (Select+Triangle), 30 fps lock default (Select+Square), perf log to
  `ux0:data/voyagersp/perf.log` (Select+Circle, `vita_perflog`, works with the overlay hidden), `vita_msaa`.
- White windows/viewscreens and loading screens: video frames were written into the wrong texture
  (fixed) and undrawn areas showed stale frames (now cleared to black each frame).
- Loading: loose-file index (skips card lookups), per-load timing line in efsp.log.

## Open
1. **Sky boxes not drawn** (tour decks bridge viewscreen/windows, skylights): RB_StageIteratorSky runs with valid
   env images, SKYSIDE geometry is produced, r_clear shows pink there. Ruled out: depth range (1,1), glTranslatef
   to view origin (tried per-vertex origin), GL state reset, r_ext_multitexture, texture compression.
   Next ideas: r_showsky test, check vglDrawObjects with mapped pointers inside the sky path, compare voy1 (worked).
2. **Mirrors** (misc_portal_surface) render black.
   Minor: conference room -> bridge visible through a wall, not the other way (screenshot from 2026-11-29; maybe the
   original map). The stars on the bridge viewscreen in a voy1 cutscene are a static texture, not the sky box.
3. **Performance on Vita**: first hardware log 2026-11-29 in `docs/perf/` (summary: `python tools/perf_summary.py <perf.log>`).
   - CPU 444 MHz, GPU 222 MHz. GPU wait is 0-1% everywhere: never GPU-bound. The main thread is the limit.
   - With the render thread working (tour decks): 30 fps held, main ~50%, render ~20-25%.
   - After the first save load the render thread was gone (`rend -1`): r_smp silently off, main 93-95%,
     borg1 ~22 fps and voy4 ~18-21 fps median. Cause: the thread was recreated on each renderer restart and
     creation failed. **Fixed** (thread kept for the session, failure logged as `[efsp E/smp]`); needs a re-test.
   - Level loads 52-82 s (emulator 8-11 s): sounds 17-47 s (largest; voy4 has ~850-900 sounds), image decode
     11-18 s, upload 5-10 s, file reads 9-13 s for 24-41 MB (the `sounds` timer covers file read + decode).
     Vita re-test 2026-11-29 (module build): render thread fix confirmed (median 30 fps on every map, main 38-53%),
     but loads were not faster (voy1 69.5 s): a 64 KB stdio buffer on pk3 handles made file reads slower and was
     reverted; libmad FPM_ARM (kept) made no visible difference. Added a `load detail:` line (pk3 read/seek calls,
     fopen, inflate, wav/mp3/decode, jpg/tga, models, world, cm) to find the real cost; waiting for a Vita log. Next ideas: upload without DXT
     compression (vitaGL compresses in software; costs VRAM), cache decoded sounds/textures on ux0.

## Release 1.0 (public)
- Public repo: https://github.com/crylessengine/vitaVoyagerSP (GitHub fork of Rinnegatamante/vitaVoyager; the work
  is on top of upstream on `master` and `sp`). Remotes: `origin` = this fork,
  `upstream` = Rinnegatamante/vitaVoyager. Commit to `sp` and push normally.
- Raven's STEF-licensed SP code is no longer in the GPL eboot: `modules/efgame.mod` / `efui.mod` are loaded at run
  time by `sp/sp_vita_loader.c` (verified in Vita3K: both modules load, menus and tour/deck01 play).
- Docs: README (install, cutscene guide, known issues), CREDITS.md, LICENSES/, docs/VITADB.md (listing + checklist),
  `tools/convert_videos.bat`.

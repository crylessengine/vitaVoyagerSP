# vitaVoyager-SP

A PS Vita port of the **Star Trek: Voyager - Elite Force single-player campaign**. Port by crylessengine.

It is a fork of [Rinnegatamante/vitaVoyager](https://github.com/Rinnegatamante/vitaVoyager), which runs Elite Force *Holomatch* (multiplayer) on the Vita. This port adds the single-player campaign.

**No game data is included.** You need your own copy of the retail game (GOG or CD, patched). This is an unofficial, non-commercial fan project (see [Disclaimer](#disclaimer)).

Screenshots from a PS Vita:

| | |
|---|---|
| ![Borg cube combat](docs/screenshots/01-borg-combat.jpg) | ![Voyager bridge](docs/screenshots/02-bridge.jpg) |
| ![Janeway on the bridge](docs/screenshots/03-bridge-janeway.jpg) | ![Cutscene with the viewscreen](docs/screenshots/04-cutscene-viewscreen.jpg) |
| ![Holodeck](docs/screenshots/05-holodeck.jpg) | ![Borg console](docs/screenshots/06-borg-console.jpg) |

## Status

The full campaign runs on a real PS Vita: menus, missions, map changes, saving and loading, voice-over and music, and cutscenes. The game is playable, but not polished.

### Known issues

1. **Long loading times.** A level load takes about 50-80 seconds on a Vita. Sound loading and texture decoding are the largest parts.
2. **Black star background.** Sky boxes are not drawn, so space seen through windows and viewscreens (for example the Voyager bridge viewscreen and the Virtual Voyager decks) and some skylights show solid black.
3. **Frame rate can fall below 30 fps** in heavier areas. The game is CPU-bound on the main thread; the GPU is not the limit.

Smaller issues:

- Mirrors (`misc_portal_surface`, e.g. crew quarters glass) render black.
- From the conference room you can see into the bridge through a wall, but not the other way round. This may be in the original map.
- Save-game thumbnails are blank (reading back the framebuffer crashed vitaGL). Saves themselves work, and the loading screen can be plain black where the thumbnail would be.
- Audio does not use OpenAL; it goes through the base DMA mixer (`psp2_snd.c`).

Bug reports are welcome. Please attach `ux0:data/voyagersp/efsp.log`, and `perf.log` for performance problems.

## Requirements and installation

You need:

- A Vita with custom firmware (HENkaku/Ensō or similar) and VitaShell.
- `libshacccg.suprx` in `ur0:data/`. It is **not** distributed here; extract it yourself, following any vitaGL game's guide.
- The retail game data: `pak0.pk3`, `pak1.pk3`, `pak2.pk3` and `pak3.pk3` from the `BaseEF` folder of your GOG or CD install (with the official patch).

Steps:

1. Make sure `ur0:data/libshacccg.suprx` exists.
2. Install `vitaVoyagerSP.vpk` with VitaShell. To download it straight to the Vita (Wi-Fi), open VitaShell's QR
   scanner (**D-pad left + Circle**, VitaShell 1.97 or newer), scan the code below and confirm the install:

   ![QR code: download the latest vitaVoyagerSP.vpk](docs/qr-latest.png)

   (It links to https://github.com/crylessengine/vitaVoyagerSP/releases/latest/download/vitaVoyagerSP.vpk.)
3. Copy the four pak files into `ux0:data/voyagersp/baseEF/`. If you already have the vitaVoyager (Holomatch)
   port installed with its paks in `ux0:data/voyager/baseEF/`, you can skip this: the game uses those paks when
   its own folder has none. Saves and settings still go to `ux0:data/voyagersp/`.
4. Optional: convert the cutscenes (see below).
5. Launch **Elite Force SP** from LiveArea.

You do not need the retail `efgamex86.dll`; the game modules are inside the VPK.

Logs, for bug reports:

- `ux0:data/voyagersp/log.txt`: the engine console.
- `ux0:data/voyagersp/efsp.log`: the SP bridge (load timing, video, errors).
- `ux0:data/voyagersp/perf.log`: performance log, when enabled.

Settings are saved to `ux0:data/voyagersp/baseEF/efspconfig.cfg`.

<a id="cutscene-conversion"></a>
## Cutscene conversion (optional)

The original Bink videos are decoded in software on the Vita's CPU and play slowly. If you convert them once on a PC to H.264 MP4, the Vita plays them in hardware at full speed. Without converted files the game falls back to the Bink videos.

You need:

- Python 3.
- An ffmpeg build with the Bink decoder and libx264.

The videos are encoded anamorphically at 960x544; the engine draws them into a 4:3 area, so they appear at the correct aspect.

### Windows

1. Install [Python 3](https://www.python.org/) (tick "Add python to PATH").
2. Download an ffmpeg "full" build, for example from [gyan.dev](https://www.gyan.dev/ffmpeg/builds/), and unpack it.
3. Check the build (in a Command Prompt):
   ```
   ffmpeg -decoders | findstr bink
   ffmpeg -encoders | findstr libx264
   ```
   Both commands must print a line.
4. Run `tools\convert_videos.bat "<game>\BaseEF\pak0.pk3" "<path to ffmpeg.exe>"`, or start it without arguments and it asks for the paths. It writes the MP4 files to a `video` folder next to the script. A third argument sets another output folder.

Equivalent command without the wrapper:

```
python tools\convert_videos.py "<game>\BaseEF\pak0.pk3" out "<path to ffmpeg.exe>"
```

### Linux and macOS

The ffmpeg from most Linux distributions has both the Bink decoder and libx264; on macOS use Homebrew's `ffmpeg`. Check:

```sh
ffmpeg -decoders | grep bink
ffmpeg -encoders | grep libx264
python3 tools/convert_videos.py "<game>/BaseEF/pak0.pk3" out <path to ffmpeg>
```

The last argument may be omitted if `ffmpeg` is in your PATH.

### Copy to the Vita

Copy `out/*.mp4` (or the contents of the `video` folder) to `ux0:data/voyagersp/baseEF/video/`. The `vita_video` setting (see below) selects which videos are used; the default (2) uses an MP4 when present and Bink otherwise.

**The converted videos are the game's copyrighted content. Use them for yourself only; never share or upload them.**

## Controls and settings

### Controls (defaults)

| Vita | Action |
|---|---|
| Left stick | Move |
| Right stick | Look |
| R | Fire |
| L | Alt fire |
| Cross | Jump |
| Circle | Crouch |
| Square | Use |
| Triangle | Next weapon |
| D-pad up | Mission objectives (hold; Tab on PC) |
| D-pad down | Previous weapon |
| D-pad left | Walk (hold) |
| D-pad right | Centre view |
| Start | Menu (Escape) |
| Select | Enter |
| Select + Triangle | Toggle the performance overlay |
| Select + Square | Toggle the 30 FPS lock |
| Select + Circle | Toggle performance logging to `perf.log` |

To restore these defaults after rebinding, set `in_vitaDefaults 0` and restart.

### Settings (console)

| Setting | Effect |
|---|---|
| `vita_perf 0/1` | Performance overlay off/on (same as Select + Triangle) |
| `vita_fpslock 0/30` | 30 FPS lock, paced to the display's vertical refresh (same as Select + Square) |
| `vita_perflog 0/1` | Performance log off/on (same as Select + Circle), see below |
| `vita_msaa 4/2/0` | Multisample anti-aliasing level. Lower values cost less GPU time. Takes effect after restarting the game. |
| `vita_video 0/1/2` | Cutscenes: `0` none, `1` original Bink from the pak (software, uses the low-res `_lo` videos), `2` converted MP4 decoded in hardware when present, otherwise Bink (default) |

## Performance overlay

Press **Select + Triangle**, or set `vita_perf 1` in the console, to show an overlay in the top-left corner. It refreshes twice a second (`code/psp2/psp2_perf.c`).

| Line | What it shows |
|---|---|
| FPS | Frames per second, plus the average and worst frame time |
| CPU main / rend / audio | Load on the engine thread, the SMP renderer thread (`r_smp`) and the audio thread, each as a % of one core, from the thread's run-time counter. Also the ARM clock. |
| GPU wait | Share of each frame spent blocked in `vglSwapBuffers`, plus the GPU clock. The Vita has no user-mode API for true GPU load, so a high value means you're GPU- or vsync-bound. |
| RAM heap | Heap memory in use, out of the 256 MB newlib heap |
| VRAM | vitaGL CDRAM used, out of the total |

Vita3K reports 0% CPU and an invalid VRAM free size, so check those two lines on real hardware.

The overlay's last two lines show the lock and log state.

**Performance log.** Press **Select + Circle**, or set `vita_perflog 1`, to append the overlay numbers twice a second to `ux0:data/voyagersp/perf.log`. Logging keeps running with the overlay hidden. It always starts off when the game is launched. Each session starts with a `# log start` header naming the columns:

```
t fps avgms maxms main% rend% audio% gpuwait% armMHz gpuMHz heapMB vramMB lock
```

`t` is seconds since the game started. `vramMB` is `-1` where the free size is invalid (emulators). Level-load timing lines (`load <map>: total ...` and a `load detail:` breakdown) are written to the same file and to `efsp.log`.

## Building

Build with [VitaSDK](https://vitasdk.org) on Linux or in WSL (tested with GCC 15.2 from `vdpm`, plus the vitaGL, mathneon, libmad and vorbis packages). The source path must not contain spaces. On Windows, build inside WSL from a copy in the Linux filesystem.

```sh
tools/build_ffmpeg_bink.sh   # once: minimal Bink-only FFmpeg -> build/ffmpeg
make -j$(nproc)              # -> vitaVoyagerSP.vpk  (make BINK=0 builds without cutscene support)
```

`tools/parse_psp2dmp.py` decodes Vita crash dumps (`ux0:data/psp2core-*.psp2dmp`). It translates addresses back to ELF addresses, because the Vita relocates the eboot, so they can be passed to `arm-vita-eabi-addr2line`.

## How the SP modules are hosted

The single-player game and UI code (`efgame/src`) is under a different license from the engine (see Licensing). So it is **not linked into the GPL engine**. It is built as two separate files inside the VPK:

- `modules/efgame.mod`: game, cgame and ICARUS (entry points `GetGameAPI`, `vmMain`, `dllEntry`)
- `modules/efui.mod`: the UI (entry point `GetUIAPI`)

A small loader in the engine (`sp/sp_vita_loader.c`) loads these files at run time and talks to them only through the `GetGameAPI` / `GetUIAPI` function tables. This is the same arrangement as the retail game (`efgamex86.dll`), Elite-Reinforce, and VoyagerSP-Android (`libefgame.so`). A module file placed in `ux0:data/voyagersp/modules/` overrides the one in the VPK. The VPK also carries the license texts in `licenses/`.

The Vita has no general-purpose `dlopen` for C++ modules, so the port builds and loads them like this (see the `Makefile` module rules, `sp/sp_vita_loader.c`, `sp/sp_vita_module.c`):

1. Each module is partially linked into one relocatable object (`ld -r -d`).
2. Every symbol except the entry points is localized with `objcopy` and debug info is stripped. The result is the `.mod` file.
3. At run time the loader puts the code into an executable memory block (`sceKernelAllocMemBlockForVM`, as the QVM JIT does) and the data into the heap, and applies the ARM relocations. The modules only import C/C++ runtime functions (libc, libm, libstdc++), which are resolved from a name table generated at build time (`tools/gen_spmod_syms.awk`). Static constructors run once after loading.

The retail Windows game (`stvoy.exe`) unloads and reloads the game module on **every map change** (`FreeLibrary` + `LoadLibrary`), so each map starts with freshly zeroed globals, and the game code depends on that. The original VoyagerSP-Android port carried this over (unload/reload of the game module on every map change and of the UI module on every UI reload), and this port keeps it. `dlopen`/`dlsym`/`dlclose` therefore map onto a small registry (`sp/sp_vita_dl.h`):

- The first open loads the module and snapshots its writable data, after its static constructors have run.
- Every later open restores that snapshot. Restoring the post-constructor image, rather than zeroing, keeps empty STL containers valid.

The static constructors were audited. None of them leave heap memory that the game could later free and that a restore would then resurrect. Heap memory owned by a module at reload time is leaked, as with an unload that skips destructors; it amounts to a few KB per map.

## Licensing

Short version (details in [LICENSES/README.md](LICENSES/README.md), credits in [CREDITS.md](CREDITS.md)):

- The engine (`eboot.bin`: `code/`, `sp/`) is GPLv2 or later ([LICENSES/GPL-2.0.txt](LICENSES/GPL-2.0.txt)).
- The SP game and UI modules (`efgame/`, built as `efgame.mod` and `efui.mod`) are Raven Software's released Elite Force source, under the "STEF Game Source License" ([LICENSES/STEF-Game-Source-License.txt](LICENSES/STEF-Game-Source-License.txt)): free, non-commercial, electronic distribution only, the license must accompany each copy, and modifications are only for use with the full retail game. This port is free, non-commercial and needs the retail game.
- Third-party libraries keep their own licenses (see CREDITS.md).

The original lilium-voyager README is kept as [README-lilium.md](README-lilium.md).

## Disclaimer

Star Trek and related marks are the property of Paramount/CBS Studios. Elite Force is published by Activision and was developed by Raven Software. This is an unofficial, non-commercial fan port. It is not affiliated with or endorsed by any of them. No game assets are included or distributed.

## AI use

This port (by crylessengine) was written with substantial help from an AI coding assistant (Claude, by Anthropic). It was built and tested on a real Vita, but expect rough edges.

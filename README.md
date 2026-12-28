# Mario Kart DS — Miyoo A30

A native Miyoo A30 port of Mario Kart DS (Europe, game code `AMCP`), built from the
Mario Kart DS decompilation. It is not an emulator: the game's own code (in `game/`)
is compiled for the A30's ARMv7 CPU, and the DS hardware it relies on (graphics,
sound, timers, save chip, wireless and so on) is rebuilt in `platform/`.

This repository is the Miyoo A30 fork. The original PS Vita port and its
build instructions are preserved in [`README-vita.md`](README-vita.md).

> [!IMPORTANT]
> **AI Disclosure — this is a heavily AI-assisted fork.**
>
> The A30 platform integration, build and packaging scripts, GLES2 renderer work,
> device-specific tuning and this documentation were produced largely with AI
> coding agents under human direction, review, and hardware testing.
>
> AI-generated code can be incorrect, insecure, incomplete, or incompatible with
> your device or setup. Treat this port as experimental. The human maintainer is
> responsible for what is published here, but no warranty of any kind is provided.
> Review the code before relying on it.
>
> This fork is **not** endorsed by, affiliated with, or supported by Nintendo,
> PupueStudios, or the upstream MKDS port maintainers. If you do not want
> AI-generated code, use the upstream projects instead.

## What this is

- A port of Mario Kart DS (Europe) to the **Miyoo A30** (Allwinner A33 ARMv7,
  Mali-400 GPU with OpenGL ES 2.0, 480×640 portrait panel, glibc 2.23 / Linux 3.4,
  spruceOS).
- Renders the DS's 640×480 output into a GPU framebuffer, rotated for the A30
  panel, with a 2× scale 3D target and CPU-rendered 2D layers.
- **No ROM, game assets, or copyrighted files are included.** You must supply
  your own supported dump.
- First release: vanilla single-player; no mods, online play, or local wireless.

## Install

### What you need

- A Miyoo A30 running spruceOS (or a compatible A30 custom firmware).
- Your own dump of **Mario Kart DS (Europe)**, game code `AMCP`, named `rom.nds`.
- The release archive (`mkds-a30.tar` or the extracted distribution) from this
  repository's Releases page.

### Steps

1. Extract the package into `/mnt/SDCARD/Roms/A30PORTS/`.
2. Put your own `rom.nds` inside the `Mario Kart DS/` folder.
3. Launch **Mario Kart DS** from **Games → Ports**.

Expected layout:

```
A30PORTS/
  Mario Kart DS.sh
  Mario Kart DS/
    mkds
    menu.png
    rom.nds       # supplied by you
```

Saves are written to `mkds.sav` next to the executable. The launcher keeps the
current log in `log.txt` and previous runs in `log.1.txt` / `log.2.txt`.

### ROM requirements

| | |
| --- | --- |
| Game | Mario Kart DS (Europe) |
| Game code | `AMCP` |
| Filename | `rom.nds` |
| Format | Nintendo DS ROM (`.nds`) |

## Controls

| A30 | DS |
|---|---|
| D-pad / left stick | D-pad |
| A (right) | A |
| B (bottom) | B |
| X (top) | X |
| Y (left) | Y |
| L1 (outer left shoulder) | L |
| L2 (inner left trigger) | nothing |
| R1 (outer right shoulder) | R (hop / drift) |
| R2 (inner right trigger) | swap the two screens |
| Start | Start |
| Select | Select |
| Select + R1 | swap the two screens |
| Select + L1 | one screen |
| Select + Start (hold ~1 s) | quit to the menu (saves first) |

There is no touchscreen: the DS menus are all reachable with the D-pad and A/B.
The A30 pad is mapped as L1=button 4, R1=button 5, L2=axis 2 (unused),
R2=axis 5. If a unit reports the face buttons in the other order, set
`A30_SWAP_AB=1` and/or `A30_SWAP_XY=1` in the launcher.

Races use the one-screen HUD layout: the race fills the 4:3 screen, with the
item box, time/lap, position and round map overlaid.

## Notes

- 3D is drawn on the GPU at 2× the DS resolution (512×384) by default and
  composited to 640×480. `A30_SCALE=1` or `A30_SCALE=3` overrides it.
- Audio runs at 48 kHz with 4096-sample buffers. The `A30_AUDIO_RATE` and
  `A30_AUDIO_FRAMES` environment variables override this; `A30_AUDIO_RATE=32768`
  mixes at the DS's native rate.
- An occasional ALSA underrun may appear in `log.txt`; it does not affect
  gameplay.
- More details: [`a30/README-a30.md`](a30/README-a30.md).

## Build from source

### Miyoo A30 build

The A30 build uses an ARMv7 hard-float cross toolchain with SDL2 headers and an
A30 sysroot. The shared Docker image `a30-toolchain:latest` is used by the
scripts; it contains third-party/device files and is not included in this
repository.

```sh
sh a30/build.sh          # builds mkds-a30 via Makefile.a30 inside the image
sh a30/package.sh        # strips it and creates a30/dist/mkds-a30.tar
```

Useful overrides: `A30_IMAGE` for the Docker image name. When calling
`Makefile.a30` directly, `A30_SDL_INC` and `A30_SYSROOT` point at the SDL2
headers and target sysroot, and `BUILD`, `TARGET`, `MIYOO`, `HOST_GL` select the
build directory and variant.

### Host build (development)

```sh
sh a30/build_host.sh     # builds mkds-host and mkds-host-es2 via Makefile.host
```

The host build needs the `jgr-host-i386:build` image (`A30_HOST_IMAGE` overrides
it; 32-bit Linux, SDL2, Mesa/GLES) and is intended for fast renderer iteration
using `tools/host`.

## Known limitations

- The Mali-400 is OpenGL ES 2.0 only. `glBlitFramebuffer` is a no-op in
  `a30-glshims.c`, so N64/DS framebuffer-copy effects (such as pause blur and
  some transitions) are not reproduced yet, and MSAA is effectively disabled.
- A30 v1 is single-player only; mods, online and wireless are not wired up.
- This is a work-in-progress port; expect rough edges and verify behaviour on
  your own device before reporting issues.

## Credits

- Tyler Zars and RonyxDumb for the Mario Kart DS decompilation
- PupueStudios for the PS Vita port (see [`README-vita.md`](README-vita.md))
- The A30 toolchain and test setup shared with the other A30 ports
- The Wiimmfi and Nintendo DS homebrew communities

See [`LICENSE`](LICENSE) for the upstream MIT license.

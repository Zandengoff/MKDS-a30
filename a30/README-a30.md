# Mario Kart DS — Miyoo A30 (native port)

This is a native ARMv7 port of Mario Kart DS (Europe, `AMCP`). It is not an emulator:
the game's code from your own cartridge dump is compiled for the A30. The port has
only been tested with spruceOS; other A30 firmware setups are untested.

## Install

1. Copy the `Mario Kart DS` folder and `Mario Kart DS.sh` into `/mnt/SDCARD/Roms/A30PORTS/`.
2. Put your own dump of **Mario Kart DS (Europe, game code AMCP)** in the folder as `rom.nds`.
3. Start it from **Games → Ports**.

Saves are written to `mkds.sav` next to the executable; the launcher keeps `log.txt`
and the previous run in `log.1.txt`.

## Controls

| A30 | DS | Action |
|---|---|---|
| D-pad | D-pad | Steer / navigate menus |
| A (right) | A | Accelerate / confirm |
| B (bottom) | B | Brake / reverse / back |
| X (top) | X | Use item |
| Y (left) | Y | Switch map display |
| L1 (outer left shoulder) | L | Use item / hold to dangle item behind kart |
| R1 (outer right shoulder) | R | Hop / drift |
| Start | Start | Pause |
| Select | Select | Select / inflate balloon (Balloon Battle) |
| Select + R1 | — | Swap the two screens |
| Select + Start (hold ~1 s) | — | Quit to the menu (saves first) |

There is no touchscreen: the DS menus are all reachable with the D-pad and A/B.
The left stick (when the pad exposes one) also moves the D-pad. R1 is the DS R
button. The pad mapping is L1=button 4, R1=button 5.

If a unit reports the face buttons in the other order (A/B and/or X/Y swapped),
set `A30_SWAP_AB=1` and/or `A30_SWAP_XY=1` in the environment (for example in
the launcher) to flip that pair back. The defaults expect the stock pad's Xbox-position numbering
(js0=B, js1=A, js2=Y, js3=X).

## Notes

- Races use the one-screen HUD layout: the race fills the 4:3 screen, with the item box,
  time/lap, position and round map overlaid. Select+R switches to the swapped-screen view.
- 3D is drawn on the GPU at 2x the DS resolution (512x384) by default and composited to
  640x480; `A30_SCALE=1` or `A30_SCALE=3` overrides it. The 2D layers are rendered on the
  CPU at the DS resolution.
- Audio runs at 48 kHz with 4096-sample buffers (~85 ms per callback). The
  `A30_AUDIO_RATE` and `A30_AUDIO_FRAMES` environment variables override this;
  `A30_AUDIO_RATE=32768` mixes at the DS's native rate (SDL then resamples for the device).
- Frame pacing targets 60 fps in gameplay and menus.
- The current build has no network support.
- First release: vanilla single-player, no mods, no online, no local wireless.
- An occasional ALSA underrun (about one per minute) may appear in `log.txt`; it does not
  affect gameplay.

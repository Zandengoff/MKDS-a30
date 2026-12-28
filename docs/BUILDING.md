# Building Mario Kart DS — Miyoo A30

This document covers building the Miyoo A30 port from source. Game data is not
included; see the root [`README.md`](../README.md) for the supported ROM and
installation layout. The original PS Vita build instructions are in
[`README-vita.md`](../README-vita.md).

## Requirements

The A30 build uses an ARMv7 hard-float cross toolchain with SDL2 headers and an
A30 sysroot. The build scripts use the shared Docker image
`a30-toolchain:latest`; it contains third-party/device files and is not included
in this repository.

The image provides:

- GCC 13.3 targeting `arm-linux-gnueabihf`
- SDL2 headers (default `/workspace/SDL2-2.26.1/include`)
- The Miyoo A30 root filesystem/sysroot (default `/workspace/miyooa30`)
- `zip` for packaging releases

## A30 build

From the repository root:

```sh
sh a30/build.sh          # builds mkds-a30 via Makefile.a30 inside the image
sh a30/package.sh        # strips it and creates a30/dist/mkds-a30.zip
```

`a30/build.sh` uses `build-a30-miyoo/` as the build directory and writes the
unstripped executable to `mkds-a30` in the repository root. `A30_IMAGE`
overrides the Docker image name.

`a30/package.sh` strips the executable into the A30PORTS staging layout and
creates:

- `a30/dist/mkds-a30.zip`
- `a30/dist/mkds-a30.zip.sha256`

The archive contains `Mario Kart DS.sh` and the `Mario Kart DS/` folder
(`mkds`, `menu.png`, `README.md`, and an empty `saves/` directory). It never
contains the ROM.

### Building with make directly

The build scripts wrap `Makefile.a30` inside the toolchain container. To invoke
it directly:

```sh
make -f Makefile.a30 -j"$(nproc)" MIYOO=1
```

Useful variables:

| Variable | Default | Purpose |
| --- | --- | --- |
| `BUILD` | `build-a30` | Build directory (the scripts use `build-a30-miyoo`) |
| `TARGET` | `mkds-a30` | Output executable |
| `MIYOO` | `0` | Set to `1` for the real device (SDL2 window/input/audio and GLES2) |
| `HOST_GL` | `1` | Use the GL 3D renderer instead of software 3D |
| `GLES2` | `1` | Build the GLES2 renderer path |
| `A30_SDL_INC` | `/workspace/SDL2-2.26.1/include` | SDL2 header directory |
| `A30_SYSROOT` | `/workspace/miyooa30` | Target sysroot with SDL2/GLES libraries |
| `EXTRA_DEFS` | empty | Extra compiler definitions |

The standard A30 release build is:

```sh
make -f Makefile.a30 -j"$(nproc)" MIYOO=1 BUILD=build-a30-miyoo TARGET=mkds-a30
```

## Host build (development)

For fast renderer iteration on a 32-bit x86 Linux host:

```sh
sh a30/build_host.sh     # builds mkds-host and mkds-host-es2 via Makefile.host
```

This requires the `jgr-host-i386:build` Docker image (32-bit Linux, SDL2,
Mesa/GLES); `A30_HOST_IMAGE` overrides the image name. It produces `mkds-host`
(desktop GL/GLES3) and `mkds-host-es2` (GLES2) executables in the repository
root. The headless test runner lives in `tools/host/` and takes a ROM path plus
optional frame/dump/input arguments.

## Award cutscene test build

`sh a30/build_award_test.sh` builds a diagnostic variant (`mkds-a30-award-test`)
that boots straight into the cup-award cutscene and loops it. It is not part of
the release package.

## Device deployment scripts

`a30/deploy.sh` and `a30/harness.sh` are optional test-device helpers. They do
not contain credentials; set `A30_DEVICE=user@host` and, if using the askpass
helper, `A30_PASSWORD`. Alternatively set `A30_SSHX` to an external SSH command
wrapper. Deployment uploads `a30/dist/mkds-a30.zip` to the device's
`/mnt/SDCARD/Roms/A30PORTS/` folder and extracts it there.

## Known limitation

The Mali-400 exposes OpenGL ES 2.0 only. `glBlitFramebuffer` is a no-op in
`a30-glshims.c`, so DS framebuffer-copy effects (such as pause blur and some
transitions) are not reproduced yet, and MSAA is effectively disabled.

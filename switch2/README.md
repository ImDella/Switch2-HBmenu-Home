# nx-hbmenu for Switch 2

This is upstream nx-hbmenu for Switch 2, built with the Switch 2 devkit.
Rendering is switched from CPU to GPU, using Vulkan.

Programs not built with the Switch 2 devkit show a warning before they start.

## Improvements over upstream

- **Vectorized icons.** The built-in icons are SVG (`vectors/`), rasterized
  at the target resolution instead of scaled from fixed-size bitmaps, so they
  stay sharp at every size.
- **Native resolution, up to 4K at 60 fps.** The menu renders at the
  console's output resolution and refresh rate: 1080p handheld, and the TV's
  resolution docked, up to **3840 × 2160 at 60 fps**.
- **Boot videos from any video file.** Drop a video (`.mp4`, `.mov`, `.mkv`,
  `.webm`, ...) in `config/nx-hbmenu/bootvideo/` and the menu streams it
  directly on the console in real time with FFmpeg — no PC conversion step and
  no extracted frame files on SD. Settings → **Boot Video** picks when it plays
  (`First Opening` / `Always` / `Never`), selects a clip or `Random`, controls
  dedicated clip audio/volume, and provides an on-demand Preview Clip button.
- **Opening transitions.** Settings → Appearance → *Opening Transition* picks
  how the home screen assembles itself on launch (`Instant` default, `Staged`
  cascade, `Fade`, `Slide Up`, or `Zoom`). Leaving Settings replays the opening
  whenever that option is changed.

## Build

From the repository root, with the Switch 2 devkit installed in devkitPro (see
the devkit's `README.md`):

```sh
make -f switch2/Makefile
```

or with Docker (or Podman), in the devkit's image (`ounce-devkit`, see the devkit's
`README.md`):

```sh
docker build --output out .
```

The Makefile packs `romfs/assets.zip` (Python 3), compiles the shaders and
links `build/nro/nro/hbmenu.nro`; `docker build` writes it to
`out/hbmenu.nro`. `--build-arg DEVKIT_IMAGE=...` selects another devkit image.
`make -f switch2/Makefile DEFINES=-DHBMENU_PERF_OVERLAY` draws frame timings
on the screen. The NRO's icon is `switch2/icon.jpg`;
`make -f switch2/Makefile icon` makes it again from
`switch2/vectors/app_icon.svg`, with ImageMagick.

## Install

Copy `hbmenu.nro` to the root of the SD card. The Switch 2 loader starts
`sdmc:/hbmenu.nro` in the game process and returns to it after each
program.

## License

`Switch2-HBmenu-Home` additions (`switch2_ui`, `switch2_groups`, `switch2_sfx`, `switch2_wallpaper`, `switch2_bootvideo`) are licensed under **GPL-2.0-only** (`../LICENSE`).
Upstream `nx-hbmenu` / `ounce-hbmenu` code remains under its original ISC license (`../LICENSE-nx-hbmenu.md`).
`third_party/nanosvg` is under its zlib license, and `third_party/dr_mp3.h` is Public Domain / MIT-0.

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
  `.webm`, ...) in `config/nx-hbmenu/bootvideo/` and the menu builds the frames
  itself on the console with FFmpeg: no conversion step on a PC. Each video
  becomes a clip in a folder of its own under there, named after the file, and
  Settings → General → *Boot Video Clip* chooses between them, with a Random
  option that picks one for each launch. *Boot Video* picks when it plays
  (Always / First Opening / Never) and *Rebuild Boot Frames* converts again on
  demand. Frames are capped at 1080p and 30 fps and letterboxed to 16:9, and a
  clip is rebuilt when its video is replaced. Loose frames sitting directly in
  the folder are offered as "Default". The video's audio track is decoded
  alongside the frames into `audio.wav` and plays with the clip, taking over
  the music channel for its length; *Boot Video Audio* turns it off and
  *Boot Video Volume*, under Audio, sets how loud it is. What happened is
  written to `config/nx-hbmenu/bootvideo/extract.log`.
- **Opening transitions.** Settings → Appearance → *Opening Transition* picks
  how the home screen assembles itself on launch: the Switch 2 cascade, a plain
  fade, a staggered slide up, a staggered zoom, or no animation at all. Leaving
  Settings replays the opening, so a change can be seen without relaunching.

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

`Switch2-HBmenu-Home` additions (`switch2_ui`, `switch2_groups`, `switch2_sfx`, `switch2_wallpaper`) are licensed under **GPL-2.0-only** (`../LICENSE`).
Upstream `nx-hbmenu` / `ounce-hbmenu` code remains under its original ISC license (`../LICENSE-nx-hbmenu.md`).
`third_party/nanosvg` is under its zlib license, and `third_party/dr_mp3.h` is Public Domain / MIT-0.

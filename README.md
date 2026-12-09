<p align="center">
  <img src="switch2/icon.jpg" width="128" height="128" alt="Homebrew Menu Icon">
</p>

<h1 align="center">Homebrew Menu — Switch 2 HOME UI</h1>

<p align="center">
  A Nintendo Switch 2 HOME-style frontend for <strong>ounce-hbmenu</strong> (Switch 2 / kaiHEN), rendered natively on the GPU via Vulkan (OunceVK) at 1080p handheld and up to 4K docked at 60 fps.
</p>

---

## Screenshots

| Basic Dark (Carousel) | Basic Light (Pill Focus) |
| :---: | :---: |
| ![Basic Dark Carousel](screenshots/home_dark.jpg) | ![Basic Light Pill](screenshots/home_light.jpg) |
| **All Software (Grid)** | **Settings — General** |
| ![All Software Grid](screenshots/all_software.jpg) | ![Settings General](screenshots/settings_general.jpg) |
| **Settings — Appearance (Live Preview)** | **Settings — Audio (BGM & Sound Packs)** |
| ![Settings Appearance](screenshots/settings_appearance.jpg) | ![Settings Audio](screenshots/settings_audio.jpg) |

---

## Features

* **Authentic Switch 2 HOME Layout**
  * **1-Row Carousel** with large rounded app tiles, soft elevation shadows, elastic selection pop, and a **360° continuous iridescent focus border** (`256×256` SDF ring).
  * **All Software Grid** (5-column scrollable grid) accessible from the end of the carousel or the bottom pill bar.
  * **Interactive Bottom Pill Bar** with clean vector/SDF icons for **Netloader**, **Favorites** (quick filter), **All Software**, **Themes**, **Settings**, and **Exit**.
  * **Clean Switch 2 HUD**: circular header badge, clock (`HH:MM`), accurate **Wi-Fi / Airplane Mode** detection, horizontal live battery indicator, and Joy-Con P1 footer icon.
* **Virtual Groups (Switch 2 Groups / Virtual Folders)**
  * Organize `.nro` homebrew into custom **Virtual Groups** without moving, renaming, or modifying any files on your microSD card.
  * Press **`L`** from anywhere to open the **Groups** view (4-column Switch 2 Group Cards with a **2×2 app icon mosaic**, app counter, and `+ New Group` card) and create/rename groups using the Switch 2 system keyboard (`swkbd`).
  * Press **`R`** on any app to quickly toggle its group membership or create a new group via the **Add to Group** overlay.
  * Optional **Show Groups on Home** (displays virtual group tiles directly on the Home Carousel & All Software grid) and **Hide Grouped Apps** settings.
* **Boot Videos — any video file, with sound**
  * Drop a video (`.mp4`, `.mov`, `.mkv`, `.webm`, …) into `sdmc:/config/nx-hbmenu/bootvideo/` and the menu builds the clip itself on the console with FFmpeg — **no conversion step on a PC**.
  * Each video becomes a **clip** in a folder of its own, and **Boot Video Clip** chooses between them, including a **Random** option that picks a different one each launch.
  * The video's **audio track is decoded alongside the frames** and plays with the clip, taking the music channel for its length before your BGM comes back. **Boot Video Audio** turns it off; **Boot Video Volume** sets the level.
  * Frames are capped at **1080p / 30 fps** and letterboxed to 16:9, so a clip stays sharp without bloating the SD card, and it is rebuilt automatically when its video is replaced.
* **Opening Transitions**
  * Choose how the home screen assembles itself on launch: **Staged** (the Switch 2 cascade), **Fade**, **Slide Up**, **Zoom**, or **Instant**. Leaving Settings replays the opening, so a change can be seen without relaunching.
* **Full-Screen Switch 2 Sidebar Settings** (`General` / `Appearance` / `Audio`)
  * **General:** Default View (`Carousel` / `All Software` / `Favorites (Carousel)` / `Favorites (Grid)` — applied immediately and persisted across launches), Sort Order (`Favorites First` / `Alphabetical`), **Show Groups on Home** (`Off` / `On`), **Hide Grouped Apps** (`Off` / `On`), Show Author & Version, **Battery Percentage** (`On` / `Off`), **Clock Format** (`24-Hour` / `12-Hour`), Transitions (`Slide & Fade` / `Fade` / `Instant`), **Header Logo & Title** (`Show` / `Hidden`), **Hide Folders** (`Show` / `Hidden`), **Boot Video** (`Always` / `First Opening` / `Never`), **Boot Video Clip** (every clip on the card, plus `Random`), **Boot Video Audio** (`On` / `Off`), **Rebuild Boot Frames**, and **Reset to Defaults** (with confirmation).
  * **Appearance:** Theme (`Auto` / `Basic Light` / `Basic Dark`), **Custom Wallpapers** (`JPG` / `PNG`) with adjustable **Dimming** (`0%–80%`), Focus Border Speed (`Slow` / `Normal` / `Fast` / `Static`), **Focus & Accent Color Presets** (`Iridescent`, `Neon Cyan`, `Switch 2 Red`, `Electric Violet`, `Gold`, `Emerald`, `Custom RGB`) + **R/G/B Sliders**, **Opening Transition** (`Staged` / `Fade` / `Slide Up` / `Zoom` / `Instant`), and a **Live Preview Card**.
  * **Audio:** UI Sounds (`On` / `Off`), **Custom `.zip` Sound Packs** (with instant preview & automatic fallback to built-in Switch 2 SFX), **SFX Volume**, **Streaming BGM** (`WAV` / `MP3` / `OGG` + `Random` + `Sound Pack BGM`), **BGM Volume**, **Boot Video Volume**, and smooth launch fade-out paired with a Switch 2 app launch animation.
  * **Auto-Folders & Auto-Rescan:** Required SD folders are created automatically on first launch and rescanned whenever you open Settings.
* **Full Gamepad & Touchscreen Support**
  * Horizontal touch drag on the carousel, vertical drag on All Software & Groups grids, tap to select/launch, tap pill icons directly, and touch navigation in Settings & Group Picker.
* **Non-Destructive Configuration**
  * Settings and groups are stored in dedicated files (`sdmc:/config/nx-hbmenu/switch2_settings.cfg` and `sdmc:/config/nx-hbmenu/switch2_groups.cfg`) and never touch upstream `nx-hbmenu`'s `settings.cfg` or your SD card folder layout.

---

## Controls

| Input | Action |
| :--- | :--- |
| **D-Pad / Left Stick** | Navigate apps, grid, pill bar, or settings |
| **Down** *(on carousel / last grid row)* | Move focus to the bottom pill bar |
| **Up / B** *(on pill bar)* | Return focus to apps |
| **A** | Launch app / Open folder or group / Apply theme / Select pill item |
| **B** | Back (exit Settings, Groups, Grid, Favorites filter, Theme Menu, or subfolder) |
| **X** | Star / Unstar favorite app *(or Rename group in Groups / Home)* |
| **Y** | Start Netloader (`nxlink`) *(or double-press to Delete group in Groups)* |
| **L** | Open Virtual Groups view |
| **R** | Add / remove focused app from Virtual Groups |
| **- (Minus)** | Open Theme Menu |
| **ZL / ZR** | Fast page jump |
| **+ (Plus)** | Exit Homebrew Menu |

---

## Custom Wallpapers, BGM & Sound Packs

On first launch, Homebrew Menu automatically creates these folders on your microSD card:

| Feature | Folder on microSD | Supported Formats |
| :--- | :--- | :--- |
| **Wallpapers** | `sdmc:/config/nx-hbmenu/wallpapers/` | `.jpg`, `.jpeg`, `.png` (auto-scaled up to 1080p) |
| **Background Music** | `sdmc:/config/nx-hbmenu/bgm/` | `.wav`, `.mp3`, `.ogg` (looped streaming) |
| **Sound Packs** | `sdmc:/config/nx-hbmenu/sfx/` | `.zip` archives (no need to extract) |

### Creating a `.zip` Sound Pack
Place your `.wav` files in the root of a `.zip` archive (or inside a `sounds/` subfolder). Any missing sound automatically falls back to the built-in Switch 2 tactile SFX:

| UI Event | Supported Filenames (case-insensitive) |
| :--- | :--- |
| **Cursor Move** | `move.wav`, `cursor_move.wav`, `cursor.wav`, `tick.wav` |
| **Pill / Settings Move** | `pill.wav`, `dock_enter.wav`, `options.wav`, `cursor_move.wav` |
| **Confirm / Select** | `confirm.wav`, `enter_menu.wav`, `ok.wav`, `select.wav` |
| **Back / Cancel** | `back.wav`, `cancel.wav`, `back_menu.wav` |
| **Star / Favorite** | `star.wav`, `notification.wav`, `favorite.wav` |
| **App Launch** | `launch.wav`, `startup.wav` |
| **Optional Pack BGM** | `bgm.wav`, `bgm.mp3`, `bgm.ogg` |

---

## Boot Videos

Drop a video into `sdmc:/config/nx-hbmenu/bootvideo/` and the menu converts it on the console the first time it launches — there is nothing to run on a PC. Each video becomes a **clip** in a folder of its own, named after the file:

```text
sdmc:/config/nx-hbmenu/bootvideo/
  Zelda40thBootAudio/       one clip: its frames, its manifest and its audio
    frame_0000.jpg ...
    manifest.txt
    audio.wav
  Skyward/
    ...
  Zelda40thBootAudio.mov    the video you dropped in
  extract.log               what happened when it last converted
```

* **Adding a clip** — copy a video in and launch the menu. A progress screen shows the frames being built; after that it is instant, because the frames are cached.
* **Choosing a clip** — Settings → General → **Boot Video Clip** cycles every clip on the card, plus **Random**.
* **When it plays** — Settings → General → **Boot Video**: `Always`, `First Opening` (once per console session), or `Never`.
* **Re-converting** — replace the video with one of the same name and it rebuilds on the next launch, or use **Rebuild Boot Frames** to do it on demand.
* **Sound** — the video's audio track is decoded to `audio.wav` beside the frames and plays with the clip. A clip with no audio says so in Settings and leaves your BGM untouched.
* **Format** — frames are capped at 1080p and 30 fps and letterboxed to 16:9, so a clip of any shape fills the screen correctly. Up to 600 frames (20 seconds) per clip.

Containers are whatever the bundled FFmpeg reads: `.mp4`, `.mov`, `.m4v`, `.mkv`, `.webm`, `.avi`, `.ts`, `.mpg`, `.wmv`, `.flv` and raw `.h264`.

---

## Installation (Switch 2 / kaiHEN)

1. Download `hbmenu.nro` from the [Releases](https://github.com/ImDella/Switch2-HBmenu-Home/releases/latest) page.
2. *(Optional)* Download **`Switch2-HBmenu-StarterPack.zip`** from the same release and extract it to the root of your microSD card to get ready-to-use wallpapers, BGM, and `.zip` sound packs.
3. Back up your existing `sdmc:/hbmenu.nro` (e.g. rename it to `hbmenu_backup.nro`).
4. Copy the new `hbmenu.nro` to the root of your microSD card (`sdmc:/hbmenu.nro`).
5. Launch any game while holding **`R`** under **kaiHEN** to boot into Homebrew Menu.

> **Theme packs.** A theme is just a zip of `config/nx-hbmenu/` contents — a wallpaper, a boot clip and the matching settings. Extract it over the root of your microSD card to apply the whole thing at once.

---

## Building from Source

Requires **devkitPro** (`devkitA64`) with the **[ounce-devkit](https://github.com/ouncebrew/ounce-devkit)** (`libounce`, `ouncevk`, `libkaihen`), **Python 3**, and **`glslangValidator`** (`glslang`).

### Required `dkp-pacman` packages
* `switch-dev`
* `switch-ffmpeg` *(the boot video conversion; a large static link that adds roughly 14 MB to the NRO)*
* `switch-freetype`
* `switch-libconfig`
* `switch-libjpeg-turbo`
* `switch-libpng`
* `switch-libvorbis`
* `switch-minizip`
* `switch-physfs`

### Compile
From the repository root:

```sh
make -f switch2/Makefile
```

The compiled binary is written to `build/nro/nro/hbmenu.nro`.

Alternatively, build inside Docker using the included `Dockerfile`:

```sh
docker build --output out .
```

---

## Disclaimer

This software is provided **"as is"**, without warranty of any kind. **Use it at your own risk** — I am not responsible for any damage, data loss, bans, or issues that may occur from using this homebrew application. Always keep a backup of your original `hbmenu.nro` and important SD card files.

This project is an unofficial community modification and is not affiliated with, endorsed by, or associated with Nintendo. Parts of the UI code, design, and documentation were developed with the assistance of AI tools.

## Credits

* **Switch 2 HOME UI, Settings & Tactile SFX:** [ImDella](https://github.com/ImDella)
* **Switch 2 Port, Toolchain & HEN:** [ounce-hbmenu](https://github.com/ouncebrew/ounce-hbmenu), [ounce-devkit](https://github.com/ouncebrew/ounce-devkit) & [kaiHEN](https://github.com/ouncebrew/kaihen) by [ouncebrew](https://github.com/ouncebrew)
* **Original `nx-hbmenu`:** [switchbrew](https://github.com/switchbrew/nx-hbmenu) (based on 3DS [new-hbmenu](https://github.com/fincs/new-hbmenu) by fincs)
* **Libraries:** `nanosvg` (zlib), `dr_mp3` (Public Domain / MIT-0), `libjpeg-turbo`, `libpng`, `libvorbis`, `minizip`, `libconfig`, `freetype2`, `physfs`, `FFmpeg` (LGPL-2.1+ / GPL-2.0+)

## License

Copyright (c) 2026 ImDella

This project (`Switch2-HBmenu-Home` and its Switch 2 HOME UI, Settings, Virtual Groups, Wallpaper, and SFX additions) is licensed under the **GNU General Public License v2.0 only (`GPL-2.0-only`)** — see [LICENSE](LICENSE) for details.

Upstream `nx-hbmenu` / `ounce-hbmenu` base code remains under its original **ISC License** — see [LICENSE-nx-hbmenu.md](LICENSE-nx-hbmenu.md). Third-party libraries (`nanosvg`, `dr_mp3`, and linked portlibs) retain their respective licenses.

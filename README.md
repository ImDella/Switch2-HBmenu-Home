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
  * **Interactive Bottom Pill Bar** with clean vector/SDF icons for **Netloader**, **Favorites** (quick filter), **All Software**, **Plugins**, **Themes**, **Settings**, and **Exit**.
  * **Clean Switch 2 HUD**: circular header badge, clock (`HH:MM`), accurate **Wi-Fi / Airplane Mode** detection, horizontal live battery indicator, and Joy-Con P1 footer icon.
* **kaiHEN 1.0.0 Live Plugin Manager & Hot Reload**
  * Open the dedicated **Plugins** screen directly from the bottom pill bar to manage plugins in `sdmc:/kaihen/plugins/` (`toolbox.json` display names, `8-Core` multicore badges, and live `Running` / `Stopped` / `Updated` status).
  * **Start / Restart (`A`)**, **Stop (`X`)**, **Force Stop (`-`)**, and **Refresh (`Y`)** plugins live without rebooting your Switch 2.
  * **Hot Reload kaiHEN (`L` in Plugins, or Settings → General → Reload kaiHEN)**: restarts kaiHEN and all plugins with a Switch 2 progress modal (no console reboot required). Safely degrades to a clear `"kaiHEN 1.0+ Required"` notice on older kaiHEN versions.
* **Virtual Groups (Switch 2 Groups / Virtual Folders)**
  * Organize `.nro` homebrew into custom **Virtual Groups** without moving, renaming, or modifying any files on your microSD card.
  * Press **`L`** from anywhere to open the **Groups** view (4-column Switch 2 Group Cards with a **2×2 app icon mosaic**, app counter, and `+ New Group` card) and create/rename groups using the Switch 2 system keyboard (`swkbd`).
  * Press **`R`** on any app to quickly toggle its group membership or create a new group via the **Add to Group** overlay.
  * Optional **Show Groups on Home** (displays virtual group tiles directly on the Home Carousel & All Software grid) and **Hide Grouped Apps** settings.
* **Boot Videos — direct playback from any video file**
  * Drop any video (`.mp4`, `.mov`, `.mkv`, `.webm`, …) into `sdmc:/config/nx-hbmenu/bootvideo/` and Homebrew Menu streams it directly in real time via FFmpeg — **no PC conversion step and no extracted frame cache on your microSD card**.
  * Choose a specific clip or **`Random`** (picks a video on launch), with dedicated **Clip Audio** (`On` / `Off`), **Clip Volume** (`0%–100%`), and **Preview Clip** controls. While clip audio plays, your BGM pauses cleanly and resumes when the clip finishes or is skipped (`A` / `B` / `+`).
  * Scaled and letterboxed to 16:9 (up to 1080p), capped at 30 seconds.
* **Opening Transitions**
  * Choose how the home screen appears on launch: **Instant** (default), **Staged** (the Switch 2 cascade), **Fade**, **Slide Up**, or **Zoom**. Leaving Settings replays the opening if you changed this option so you can preview it right away.
* **Full-Screen Switch 2 Sidebar Settings** (`General` / `Appearance` / `Audio` / `Boot Video`)
  * **General:** Default View (`Carousel` / `All Software` / `Favorites (Carousel)` / `Favorites (Grid)` — applied immediately and persisted across launches), Sort Order (`Favorites First` / `Alphabetical`), **Show Groups on Home** (`Off` / `On`), **Hide Grouped Apps** (`Off` / `On`), **Hide Folders** (`Show` / `Hidden`), Show Author & Version, **Battery Percentage** (`On` / `Off`), **Clock Format** (`24-Hour` / `12-Hour`), Transitions (`Slide & Fade` / `Fade` / `Instant`), **Reload kaiHEN**, and **Reset to Defaults** (with confirmation).
  * **Appearance:** Theme (`Auto` / `Basic Light` / `Basic Dark`), **Custom Wallpapers** (`JPG` / `PNG`) with adjustable **Dimming** (`0%–80%`), **Header Logo & Title** (`Show` / `Hidden`), **Opening Transition** (`Instant` / `Staged` / `Fade` / `Slide Up` / `Zoom`), Focus Border Speed (`Slow` / `Normal` / `Fast` / `Static`), **Focus & Accent Color Presets** (`Iridescent`, `Neon Cyan`, `Switch 2 Red`, `Electric Violet`, `Gold`, `Emerald`, `Custom RGB`) + **R/G/B Sliders**, and a **Live Preview Card**.
  * **Audio:** UI Sounds (`On` / `Off`), **Custom `.zip` Sound Packs** (with instant preview & automatic fallback to built-in Switch 2 SFX), **SFX Volume**, **Streaming BGM** (`WAV` / `MP3` / `OGG` + `Random` + `Sound Pack BGM`), **BGM Volume**, and smooth launch fade-out paired with a Switch 2 app launch animation.
  * **Boot Video:** **Boot Video** (`First Opening` / `Always` / `Never`), **Boot Video Clip** (list of videos in `bootvideo/`, plus `Random`), **Clip Audio** (`On` / `Off`), **Clip Volume** (`0%–100%`), and **Preview Clip**.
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
| **A** | Launch app / Open folder or group / Start or Restart plugin / Apply theme / Select pill item |
| **B** | Back (exit Settings, Plugins, Groups, Grid, Favorites filter, Theme Menu, or subfolder) |
| **X** | Star / Unstar favorite app *(Rename group in Groups / Stop plugin in Plugins)* |
| **Y** | Start Netloader (`nxlink`) *(Delete group in Groups / Refresh in Plugins)* |
| **L** | Open Virtual Groups view *(or Hot Reload kaiHEN in Plugins)* |
| **R** | Add / remove focused app from Virtual Groups |
| **- (Minus)** | Open Theme Menu *(or Force Stop plugin in Plugins)* |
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

Drop one or more video files directly into `sdmc:/config/nx-hbmenu/bootvideo/` and Homebrew Menu streams them on launch using FFmpeg — **1 clip = 1 video file**, with no conversion step and no extra frame files created on your SD card:

```text
sdmc:/config/nx-hbmenu/bootvideo/
  intro.mp4
  neon_loop.webm
```

* **Adding clips:** Drop video files into `bootvideo/` and reopen Settings (or relaunch Homebrew Menu). Supported formats: `.mp4`, `.mov`, `.m4v`, `.mkv`, `.webm`, `.avi`, `.ts`, `.mpg`, `.mpeg`, `.flv`, `.wmv`.
* **Settings → Boot Video:**
  * **Boot Video:** `First Opening` *(once per console boot)*, `Always`, or `Never`.
  * **Boot Video Clip:** Pick a specific file or **`Random`**.
  * **Clip Audio / Clip Volume:** Dedicated one-shot audio playback (`48 kHz` stereo) with independent volume; BGM pauses cleanly until the clip finishes or is skipped.
  * **Preview Clip:** Press **`A`** to test the selected clip immediately without leaving Settings.
* **Playback & skipping:** Video frames are scaled and letterboxed to 16:9 (up to 1080p), capped at 30 seconds. Press **`A`**, **`B`**, or **`+`** at any time to skip straight to the menu.

---

## Installation (Switch 2 / kaiHEN)

1. Download `hbmenu.nro` from the [Releases](https://github.com/ImDella/Switch2-HBmenu-Home/releases/latest) page.
2. *(Optional)* Download **`Switch2-HBmenu-StarterPack.zip`** from the same release and extract it to the root of your microSD card to get ready-to-use wallpapers, BGM, and `.zip` sound packs.
3. Back up your existing `sdmc:/hbmenu.nro` (e.g. rename it to `hbmenu_backup.nro`).
4. Copy the new `hbmenu.nro` to the root of your microSD card (`sdmc:/hbmenu.nro`).
5. Launch any game while holding **`R`** under **kaiHEN** to boot into Homebrew Menu.

---

## Building from Source

Requires **devkitPro** (`devkitA64`) with the **[ounce-devkit](https://github.com/ouncebrew/ounce-devkit)** (`libounce`, `ouncevk`, `libkaihen`), **Python 3**, and **`glslangValidator`** (`glslang`).

### Required `dkp-pacman` packages
* `switch-dev`
* `switch-ffmpeg` *(direct real-time boot video streaming; adds ~14 MB to the NRO)*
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
* **Boot Videos & Opening Transitions:** [Bryce4643](https://github.com/Bryce4643) & [ImDella](https://github.com/ImDella)
* **Switch 2 Port, Toolchain & HEN:** [ounce-hbmenu](https://github.com/ouncebrew/ounce-hbmenu), [ounce-devkit](https://github.com/ouncebrew/ounce-devkit) & [kaiHEN](https://github.com/ouncebrew/kaihen) by [ouncebrew](https://github.com/ouncebrew)
* **Original `nx-hbmenu`:** [switchbrew](https://github.com/switchbrew/nx-hbmenu) (based on 3DS [new-hbmenu](https://github.com/fincs/new-hbmenu) by fincs)
* **Libraries:** `libkaihen` (ISC), `nanosvg` (zlib), `dr_mp3` (Public Domain / MIT-0), `libjpeg-turbo`, `libpng`, `libvorbis`, `minizip`, `libconfig`, `freetype2`, `physfs`, `FFmpeg` (LGPL-2.1+ / GPL-2.0+)

## License

Copyright (c) 2026 ImDella

This project (`Switch2-HBmenu-Home` and its Switch 2 HOME UI, Settings, Virtual Groups, Wallpaper, and SFX additions) is licensed under the **GNU General Public License v2.0 only (`GPL-2.0-only`)** — see [LICENSE](LICENSE) for details.

Upstream `nx-hbmenu` / `ounce-hbmenu` base code remains under its original **ISC License** — see [LICENSE-nx-hbmenu.md](LICENSE-nx-hbmenu.md). Third-party libraries (`nanosvg`, `dr_mp3`, and linked portlibs) retain their respective licenses.

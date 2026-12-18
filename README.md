# mywm

A minimal, dwm-inspired X11 tiling window manager written in C++17. Built for developers who want a lightweight, keyboard-driven workflow with modern conveniences (gaps, launcher, status blocks, scratchpad) without the bloat of a full desktop environment.

## Features

- **Master/Stack Tiling** — Classic dwm-style layout with an independent master ratio per tag (`Mod+h/l`)
- **Up to 9 Tags (Workspaces)** — Switch with `Mod+1..9`, move windows with `Mod+Shift+1..9`
- **Scratchpad** — Toggle a floating terminal on any tag with `Mod+grave`
- **Floating Windows** — Auto-detects dialogs, transient windows, fixed-size apps; toggle with `Mod+Space`
- **Gaps** — Configurable inner/outer gaps (`Mod+-/=`, toggle `Mod+0`)
- **Window Rules** — Assign apps to tags, force floating, auto-switch tags (see `config.h`)
- **Status Bar** — Xft-rendered, clickable tags, right-aligned dwmblocks-compatible status blocks
- **Built-in Launcher** — `Mod+p` opens fuzzy-finding app launcher (searches `$PATH`), no external deps
- **External Menu IPC** — Unix socket at `/tmp/mywm_menu.sock` for custom menus/scripts
- **Mouse Support** — `Mod+LeftClick` drag floating, `Mod+RightClick` resize
- **Emoji/Nerd Font Fallback** — Fontconfig-backed glyph fallback for icons
- **Graceful Client Handling** — WM_DELETE_WINDOW support, fallback to force kill
- **~2000 LOC** — Single binary, no runtime dependencies beyond X11/Xft/fontconfig

## Screenshots

*(Add your own screenshots here — `scrot` or `maim` works great)*

## Requirements

- **X11** (Xlib, Xft)
- **fontconfig** + **freetype2**
- **C++17 compiler** (g++ or clang++)
- **GNU Make**

### Install dependencies

```bash
# Arch / Manjaro
sudo pacman -S libx11 libxft fontconfig freetype2 make

# Fedora
sudo dnf install libX11-devel libXft-devel fontconfig-devel freetype-devel make

# Ubuntu / Debian
sudo apt install libx11-dev libxft-dev fontconfig libfreetype-dev make
```

## Installation

```bash
git clone https://github.com/YOUR_USERNAME/mywm.git
cd mywm
sudo make clean install  # builds and installs to /usr/local/bin/mywm and /usr/local/bin/mywm-menu
```

### Add to your display manager

Create `/usr/share/xsessions/mywm.desktop`:

```ini
[Desktop Entry]
Name=mywm
Comment=Minimal tiling window manager
Exec=mywm
Type=Application
```

Then log out and select "mywm" from your display manager (SDDM, GDM, LightDM, Ly, etc.).

### Or start manually from TTY

```bash
startx  # with ~/.xinitrc containing: exec mywm
```

## Configuration

All settings live in **`config.h`** — edit, then rebuild:

```bash
sudo make clean install
```

### Keybindings (default `Mod = Super/Windows key`)

| Key | Action |
|-----|--------|
| `Mod+Return` | Launch terminal (`st`) |
| `Mod+n` | Launch `nvim` in terminal |
| `Mod+p` | Open launcher |
| `Mod+b` | Toggle bar |
| `Mod+Space` | Toggle floating |
| `Mod+grave` | Toggle scratchpad terminal |
| `Mod+j/k` | Focus next/prev window |
| `Mod+h/l` | Decrease/increase master ratio |
| `Mod+Shift+Return` | Zoom (swap master) |
| `Mod+Shift+c` | Kill window |
| `Mod+Shift+q` | Quit mywm |
| `Mod+-/=` | Decrease/increase gaps |
| `Mod+0` | Toggle gaps on/off |
| `Mod+1..9` | Switch to tag 1..9 |
| `Mod+Shift+1..9` | Move focused window to tag |
| `Mod+r` | Refresh status blocks |

### Appearance (`config.h`)

```cpp
// Fonts (fallback chain)
static const char* fonts[] = {
    "monospace:size=10",
    "NotoColorEmoji:pixelsize=10:antialias=true:autohint=true",
    "Hack Nerd Font Mono:size=10:antialias=true:autohint=true"
};

// Colors (hex)
static const char* col_bg      = "#1e1e2e";  // Bar background
static const char* col_fg      = "#cdd6f4";  // Bar text
static const char* col_accent  = "#89b4fa";  // Active tag, focused border
static const char* col_inact   = "#45475a";  // Unfocused border

// Geometry
static const int bar_height    = 26;
static const int bar_pad_x     = 0;
static const int bar_pad_y     = 0;
static const int border_width  = 1;
static const int gappx_inner   = 8;
static const int gappx_outer   = 8;
static const bool smart_gaps   = false;
static const float master_fact = 0.55f;

// Tags (workspaces)
static const char* tags[]      = { "1", "2", "3", "4", "5", "6", "7", "8", "9" };
static const int num_tags      = sizeof(tags) / sizeof(tags[0]) > 9
                                     ? 9
                                     : sizeof(tags) / sizeof(tags[0]);
// Replace the labels with custom names or Nerd Font icons (up to 9 total).
```

The master ratio is stored separately for each tag and starts at `master_fact`.

### Scratchpad

`Mod+grave` toggles a floating terminal that stays available across tags. Configure its launch command and matching `WM_CLASS` in `config.h`:

```cpp
static const char* scratchpad_cmd = "st -c mywm-scratchpad";
static const char* scratchpad_class = "mywm-scratchpad";
```

If you use a different terminal, make its `WM_CLASS` match `scratchpad_class`.

### Window Rules (`config.h`)

```cpp
static const Rule rules[] = {
    // class_name    title    tag  float  switch_to_tag
    { "firefox",     nullptr, 1,   false, true  },  // Tag 2 (Browser)
    { "nvim",        nullptr, 3,   false, true  },  // Tag 4 (Editor)
    { nullptr,       "nvim",  3,   false, true  },  // Any terminal with "nvim" in title
    { "pavucontrol", nullptr, -1,  true,  false },  // Always float
};
```

- `class_name` — matches `WM_CLASS` (class or instance)
- `title` — substring match on window title
- `tag` — target tag index (0-based), `-1` = current tag
- `is_floating` — force floating mode
- `switch_to_tag` — auto-switch to that tag when window opens

### Status Blocks (`config.h`)

dwmblocks-compatible: each block runs asynchronously on an interval or real-time signal, so slow scripts do not block keyboard or window events.

```cpp
static const Block blocks[] = {
    // icon    command                                              interval  signal
    { "",      "~/.config/bin/mail1.sh",                            60,       12 },
    { "",      "~/.config/bin/update1.sh",                         3600,      9 },
    { "",      "date '+%a %b %d  %I:%M:%S %p'",                     1,         0 },
    { "",      "~/.config/bin/system1.sh",                          0,         0 },
};
```

- `interval` — seconds between runs (0 = only on signal); commands update the bar when they finish
- `signal` — real-time signal number (`SIGRTMIN + N`); send with `pkill -RTMIN+N mywm`
- `icon` — optional prefix (e.g., `"VOL "`, `"MEM "`)

**Click handling**: Left/right click on a block runs the command with `BLOCK_BUTTON=1/2/3` set.

Example block scripts (place in `~/.config/bin/` and `chmod +x`):

```bash
# ~/.config/bin/mail1.sh
echo "📧 0"

# ~/.config/bin/update1.sh
checkupdates 2>/dev/null | wc -l | awk '{print "📦 " $1}'

# ~/.config/bin/system1.sh
echo "💻 $(uptime -p | cut -d' ' -f2-)"
```

## Launcher

- `Mod+p` — opens horizontal fuzzy finder in the bar
- Type to filter `$PATH` executables (prefix match first, then substring)
- `Tab`/`Shift+Tab` or `Ctrl+n/p` — navigate
- `Enter` — launch selected (or typed command if no match)
- `Shift+Enter` — launch typed command directly
- `Esc` / `Ctrl+c` — cancel

Set `use_rofi = true` in `config.h` to delegate to `rofi -show drun` instead.

## External Menu IPC

Other programs can open a menu via the display-specific Unix socket using `mywm-menu`:

```bash
# Send menu to mywm
printf "Choose action:\nLock\nSleep\nReboot\nShutdown" | mywm-menu
```

Protocol: first line = prompt, subsequent lines = items. Returns chosen item + newline. The socket path is derived from `DISPLAY` to avoid collisions between X11 sessions.

## Building from Source (Development)

```bash
make clean
make              # builds mywm and mywm-menu binaries
./mywm            # run directly (nesting in Xephyr/Xephyr works for testing)
```

## Uninstall

```bash
sudo make uninstall
```

## Architecture

```
main.cpp       — Core WM loop, X11 event handling, tiling, input grabs
config.h       — All user-configurable settings (recompile to apply)
font.h         — Xft font loading, UTF-8 glyph fallback via Fontconfig
launcher.h     — Built-in dmenu-like launcher (fuzzy, PATH search)
blocks.h       — Status bar blocks (interval + signal updates, click handling)
menu_ipc.h     — Unix socket IPC for external menus
mywm_menu.cpp  — Standalone menu client (optional)
```

## Why Not Wayland?

mywm targets X11 for simplicity, stability, and compatibility with existing tools. On Intel integrated graphics (like i7-7700), X11 is rock-solid and performant. Wayland port would require a full rewrite (wlroots/Smithay).

## License

MIT — do whatever you want.

## Acknowledgments

- [dwm](https://dwm.suckless.org/) — the original minimal tiling WM
- [niri](https://github.com/YaLTeR/niri) — inspiration for scrollable tiling (not implemented here)
- [Hyprland](https://hypr.land/) — modern Wayland compositor reference
- [dwmblocks](https://github.com/torrinfail/dwmblocks) — status blocks protocol
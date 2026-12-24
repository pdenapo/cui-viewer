# cuiviewer — native image viewer

A blazing-fast, lightweight, native image viewer inspired by the classic `zgv`.
The frontend is C99 on top of the [CUI](https://github.com/yappologistic/CUI)
framework; images are decoded with CUI's built-in stb_image integration (PNG
and JPEG). No web views, instant startup, tiny memory footprint.

Licensed under the GNU Affero General Public License v3.0 (see `LICENSE`), for 
compatibility with MuPDF.

This project has been developed with the help of AI (BeamFee model) using OpenCode.

## Features

- File browser: lists the current directory, filters to PNG/JPEG/PDF, navigates
  with the arrow keys (`Page Up`/`Page Down` move by page); `Enter` opens a
  picture or enters a directory, `Backspace`/`Esc`/`Ctrl+Page Up` goes to the
  parent directory.
- Image viewer: opens a selected PNG/JPEG/PDF, displays it with `cui_image_viewer`,
  supports zoom in/out, fit, 100%, pan and keyboard shortcuts.
- Slideshow: view all supported images in the current directory (optionally
  recursively), in directory or random order, advancing after a configurable
  interval.
- Thumbnail cache: zgv-compatible `.xvpics` (or global) thumbnail creation,
  storage and recursive update.
- Light/dark theme and several languages (English, German, Spanish, French,
  Italian, Portuguese), switched in-app and persisted.
- `Ctrl+T` toggles the theme; `F1` or the help button opens an on-screen
  keyboard shortcuts overlay with tabs for Browser, Viewer, Slideshow and Global.
- Settings stored as JSON in the application data directory and restored on
  startup.
- Starts maximized by default; maximized/windowed startup is configurable.

## Layout

```
cuiviewer/
├── include/
│   ├── cli.h                 # command line parsing and path resolution
│   ├── settings.h            # settings struct + load/save/path helpers
│   └── thumbnails.h          # thumbnail cache paths, update and storage helpers
├── src/
│   ├── cli.c                 # command line parser
│   ├── settings.c            # JSON settings file read/write
│   └── thumbnails.c          # zgv-compatible thumbnail cache implementation
├── source-frontend/
│   └── main.c                # CUI application, browser/viewer state, frame loop
├── vendor/
│   └── CUI/                  # CUI framework (submodule)
├── tests/
│   ├── test_cli.c            # command line and path resolution tests
│   └── test_settings.c       # settings path + JSON round trip tests
├── packaging/                # debian, rpm, arch packaging
├── scripts/                  # make_tarball.sh, release.sh
├── CMakeLists.txt            # pure C build
├── build_linux.sh
├── build_x11.sh
├── build_sdl2.sh
├── build_windows.bat
├── AGENTS.md
└── README.md
```

## Getting the code

```sh
git clone --recurse-submodules https://github.com/pdenapo/cuiviewer.git
```

## Prerequisites

### Linux (Arch)
```sh
sudo pacman -S base-devel cmake ninja glfw libglvnd libx11 libmupdf
```
### Linux (Debian / Ubuntu)
```sh
sudo apt-get install -y build-essential cmake ninja-build libglfw3-dev libgl-dev libx11-dev libmupdf-dev 
```
PDF support is enabled automatically when MuPDF is found through pkg-config.

### macOS
```sh
brew install cmake ninja
```
Xcode Command Line Tools are required for the compiler. PDF support is
optional and needs a MuPDF pkg-config file (`mupdf.pc`). Homebrew's `mupdf`
formula does not install one, so PDF support is disabled on macOS unless you
provide `mupdf.pc` yourself.

### Windows
- CMake + Ninja (`choco install cmake ninja`)
- Visual Studio Build Tools (MSVC) or MinGW
- PDF support (optional) requires MuPDF and pkg-config, for example
  `pacman -S mingw-w64-ucrt-x86_64-libmupdf mingw-w64-ucrt-x86_64-pkgconf`
  under MSYS2/MinGW. When they are missing the build succeeds with PDF
  support disabled.

## Build

There are several native frontends (one per platform / display server). Pick the
one that matches your system.

| Platform | Recommended frontend | Build script | CMake flag |
|---|---|---|---|
| Linux (X11 or Wayland) | **GLFW** (native on both) | `./build_linux.sh` | `-DCUI_PLATFORM=glfw` |
| Linux (X11 only) | X11 | `./build_x11.sh` | `-DCUI_PLATFORM=x11` |
| Linux (SDL2) | SDL2 | `./build_sdl2.sh` | `-DCUI_PLATFORM=sdl2` |
| Windows | Win32 (or GLFW/SDL2) | `build_windows.bat` | `-DCUI_PLATFORM=win32` |
| macOS | Cocoa (or GLFW/SDL2) | `./build_macos.sh` | `-DCUI_PLATFORM=cocoa` |

On Linux we recommend **GLFW for everyone**: it speaks to X11 and Wayland
natively, so a single binary works on both without XWayland. Use X11/SDL2 only
if you have a specific reason.

```sh
# Linux (recommended)
./build_linux.sh
./build_linux/cuiviewer

# Windows (cmd)
build_windows.bat
build_windows\cuiviewer.exe

# macOS
./build_macos.sh
./build_macos/cuiviewer
```

Manual equivalent:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=MinSizeRel -DCUI_PLATFORM=glfw
cmake --build build -j 2
```

MuPDF (PDF support) is optional and enabled by default when found via
pkg-config. Add `-DWITH_PDF=OFF` to build without it.

The build scripts use `MinSizeRel` (as in CUI's own release workflow), which
combines `-Os`, per-function/data sections, linker dead-code elimination
(`cui_app_target`) and symbol stripping, so unused CUI components are dropped
(~430 KB on Linux). `Release` builds also default to `-Os`; override with
`-DCMAKE_C_FLAGS_RELEASE` if you prefer different optimization flags.

Standard workflow (X11 example):

```sh
cmake -S . -B build_x11 -DCMAKE_BUILD_TYPE=MinSizeRel -DCUI_PLATFORM=x11
cmake --build build_x11 -j 2
./build_x11/cuiviewer
```

## Command line

```sh
cuiviewer [PATH...] [OPTIONS]

cuiviewer ~/Pictures
cuiviewer Imagenes
cuiviewer .
cuiviewer ../images
cuiviewer ~/Pictures --slideshow --interval 5 --shuffle --recursive
cuiviewer a.png b.jpg --slideshow --interval 2.5
cuiviewer --dir ~/Pictures --slideshow --interval 3 --order directory
```

A directory passed as a positional `PATH` (or via `--dir`/`--directory`) opens
that directory instead of the last one saved in `settings.json`. Relative paths
such as `.`, `Imagenes` or `../images` are accepted and resolved to absolute
paths. The override applies only to the current session: the saved
`last_directory` is preserved unless you navigate to another directory in the
UI. If both a positional directory and `--dir` are given, the last one wins.
Nonexistent paths and invalid options are reported on stderr and exit with a
non-zero status.

See `AGENTS.md` section 4.1 for the full option list.

## Troubleshooting

### `XDG_RUNTIME_DIR is invalid or not set`

Some minimal desktop sessions (for example MATE launched over SSH) do not
export `XDG_RUNTIME_DIR`. cuiviewer falls back to `/tmp/xdg-runtime-<uid>`,
but you can also set it manually:

```sh
export XDG_RUNTIME_DIR=/run/user/$(id -u)
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
```

If you only need X11, build and run the X11 variant (`./build_x11.sh`) or
force the X11 backend with `GLFW_PLATFORM=x11 ./build_x11/cuiviewer`.

## Settings

Settings are stored as JSON in the application data directory:

- Linux: `$XDG_DATA_HOME/cuiviewer/settings.json` or
  `~/.local/share/cuiviewer/settings.json`
- Windows: `%APPDATA%\cuiviewer\settings.json`

## Custom commands

Custom commands can be defined in `settings.json` under the `custom_commands` array.
Each entry has the following fields:

```json
"custom_commands": [
  {
    "name": "Process file",
    "command": "process_file %s",
    "shell": "/bin/sh",
    "terminal": true
  }
]
```

- `name`: label shown in the Actions menu.
- `command`: shell command template. `%s` is replaced with the full path of the
  selected file.
- `shell`: shell used to execute the command (defaults to `/bin/sh`).
- `terminal`: if true, the command is launched in a terminal emulator to show its
  output.

Commands appear in the Actions menu of the browser and the viewer, as well as in
the right-click context menus.

## Cross-compilation and pre-flight verification

When developing on Linux you can verify the Windows build without leaving the
host by using Zig as a cross-compiler. Zig is used only as the C compiler; CMake
and Ninja are still required.

```sh
# Cross-compile the Win32 backend with Zig
./build_windows_zig.sh
# -> build_windows_zig/cuiviewer.exe
```

To run every build that the current host can produce (Linux backends plus the
Windows/Win32 backend when Zig is installed):

```sh
scripts/verify_builds.sh            # all available targets
scripts/verify_builds.sh --linux    # only Linux backends
scripts/verify_builds.sh --windows   # only the Win32 backend
```

The helper `scripts/zig-cc-windows` wraps `zig cc -target x86_64-windows-gnu`
so CMake compiler detection works reliably.

### macOS

macOS cannot be reliably cross-compiled from Linux for this project: the Cocoa
backend depends on Apple frameworks (Cocoa, QuartzCore, OpenGL) and the
Objective-C runtime, which are not available in a Linux cross toolchain. Use
`./build_macos.sh` directly on macOS instead. Zig can target macOS in general,
but that path is not supported here without an Apple SDK/osxcross setup.

## Packaging

Packaging files for Debian, RPM and Arch are under `packaging/`. See
`scripts/make_tarball.sh` and `scripts/release.sh` for release helpers.

## License

cuiviewer is licensed under the GNU Affero General Public License v3.0 (see
`LICENSE`), for compatibility with MuPDF. Third-party components are listed in `THIRD_PARTY.md`.
The `zgv` project is referenced only as a behavioral inspiration for the
browser/viewer flow and the thumbnail cache layout; no zgv code is included
or compiled into cuiviewer.

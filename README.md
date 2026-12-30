# WimAnp

A minimalist desktop music player. C++17, SDL3 (window, input, rendering), SDL3_ttf (text),
FFmpeg (decoding, tags, network streams), libopenmpt (tracker modules) and miniaudio (audio output).

## Layout

- `src/core` - playback engine, decoders, playlist, M3U/PLS, settings. No UI and no OS calls.
- `src/ui` - SDL3 user interface (custom drawn). About panel text, GitHub URL and licence notice: `src/ui/about.h`.
- `src/platform` - tray, global hotkeys, single instance, shell integration.
  `platform_win.cpp` for Windows, `platform_stub.cpp` for other systems (to be filled in).
- `third_party/miniaudio` - vendored miniaudio (public domain / MIT-0).
- `assets` - Noto Sans Regular (SIL OFL, licence in `OFL.txt`) and the app icon.
- `scripts` - builds of the dependencies compiled from source, and release staging.
- `THIRD-PARTY.txt` - every third-party component in the release, its version and licence.

## Build (Windows, MSYS2 UCRT64)

The default build is a single, statically linked `wimanp.exe` (about 10 MB) that needs
no DLLs. Five dependencies are compiled from their official release tarballs, trimmed
to what WimAnp uses, into `third_party/<name>/` (ignored by git):

- `scripts/build-ffmpeg.sh` - FFmpeg 9.1, audio-only: the decoders, demuxers, parsers
  and protocols WimAnp plays, with HTTPS through Windows' own TLS (Schannel). The
  script holds the full `configure` line.
- `scripts/build-sdl3.sh` - SDL3 3.4.20 without audio, joystick, GPU, camera and the
  OpenGL/Vulkan/D3D12 back ends.
- `scripts/build-openmpt.sh`, `scripts/build-harfbuzz.sh`, `scripts/build-freetype.sh` -
  libopenmpt 0.8.10, HarfBuzz 15.2.0 and FreeType 2.15.0, optimised for size.

SDL3_ttf, the codecs libopenmpt uses (mpg123, Vorbis, Ogg), zlib, libpng, Graphite2
and the GCC runtime are linked from the MSYS2 packages' static archives.

Packages (install once):

```
C:\msys64\usr\bin\pacman.exe -S --needed --noconfirm make diffutils ^
  mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja ^
  mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-nasm mingw-w64-ucrt-x86_64-sdl3-ttf ^
  mingw-w64-ucrt-x86_64-zlib mingw-w64-ucrt-x86_64-libpng mingw-w64-ucrt-x86_64-graphite2 ^
  mingw-w64-ucrt-x86_64-mpg123 mingw-w64-ucrt-x86_64-libvorbis mingw-w64-ucrt-x86_64-libogg
```

From Git Bash in this folder:

```
export PATH=/c/msys64/ucrt64/bin:$PATH
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The first configure downloads and builds the five dependencies (a few minutes; needs
access to ffmpeg.org, github.com, lib.openmpt.org and download.savannah.gnu.org). To
build them up front instead, run `bash scripts/build-deps.sh`. To rebuild one after
changing its script, delete `third_party/<name>/install` and configure again.

The build copies the font, its licence and the icon next to `build/wimanp.exe`, so the
`build` folder runs on its own.

`-DWIMANP_STATIC=OFF` links the shared MSYS2 packages instead (also needs
`mingw-w64-ucrt-x86_64-sdl3`, `-ffmpeg` and `-libopenmpt`); the build then copies the
roughly 110 DLLs it needs (about 150 MB) next to the exe.

## Release

```
bash scripts/make-release.sh
```

recreates `dist/WimAnp` from `build/wimanp.exe`: the exe, the font, the icons, this
README, a `portable.txt` marker and a `licenses` folder with the licence texts of all
third-party components (listed in `THIRD-PARTY.txt`). It downloads the libvorbis
release once, because MSYS2's libvorbis package ships no licence file.

```
bash scripts/make-installer.sh
```

then packs that folder as `dist/WimAnp-<version>-portable.zip` and builds
`dist/WimAnp-<version>-setup.exe` with NSIS (`pacman -S mingw-w64-ucrt-x86_64-nsis`; script
in `installer/wimanp.nsi`). The installer is per-user and needs no administrator rights:
files go to `%LOCALAPPDATA%\Programs\WimAnp`, settings to `%APPDATA%\WimAnp`, with a Start
Menu shortcut, an optional desktop shortcut and an entry in Windows' installed apps. The
version number comes from `src/core/version.h`.

## Run

```
build/wimanp.exe                      # restore the last playlist
build/wimanp.exe song.flac folder/    # replace the playlist and play
build/wimanp.exe --enqueue song.mp3   # append to the playlist (does not start playback)
```

A second launch forwards its arguments to the running instance. Settings and the
playlist are stored in `%APPDATA%\WimAnp\WimAnp\`, or, when a `portable.txt` file sits
next to `wimanp.exe` (as in the release folder), in a `config` folder beside the exe.
The environment variable `WIMANP_CONFIG_DIR` overrides both (useful for test runs).

Diagnostic options: `--log <file>`, `--status-every <sec>`, `--quit-after <sec>`,
`--screenshot <file.bmp>` with `--screenshot-at <sec>`, `--width <logical px>`, `--show-options`,
`--show-picker <0-3>`, `--show-about`, `--show-track-info`, `--show-menu`, `--press <vis|list|volume|config|escape|delete>`.

## Controls

- Click the info field to cycle what it shows; drag it sideways to scroll long text.
  Click the time to toggle elapsed/remaining.
- Playlist: double-click plays, drag rows (or a multi-row selection) to reorder,
  Ctrl/Shift-click to select.
- Right-click anywhere: Add Track, Remove Track, Track Info, Save Playlist, Load Playlist,
  Clear Playlist, Options, About.
- Drop files, folders or playlists onto the window to add them. Adding never starts
  playback; only an explicit play does.
- Keyboard, in the window: Delete removes the selected tracks; Escape backs out of Options,
  About and Track Info (like their "close" button). Global keys: the hardware media keys,
  plus four hotkeys that work from any program: Ctrl+Alt+W play, Ctrl+Alt+E pause,
  Ctrl+Alt+R next, Ctrl+Alt+Q previous. They can be switched off in Options, and "config"
  there changes them: click a field and press the new combination (Ctrl, Alt or Win, with
  or without Shift, plus one key).
- The strip under the controls has `vis` and `list` at the right: they open and close the
  spectrum and the playlist independently. Vertical resizing goes to the playlist when it
  is open, otherwise to the spectrum (full height down to one row); a section dragged
  smaller than its minimum closes. With both closed the height is fixed. The window never
  gets narrower than the control row, and the volume slider takes up any extra width.
- Options, About and Track Info appear in the playlist section. If it is closed, it opens
  to fit them and closes again with them.
- Options (gear): colours (hex or the picker that unfolds from a swatch), font, output device,
  ReplayGain, tray, hotkeys and their combinations, Explorer integration (register/unregister, current user only;
  Windows then asks you to confirm WimAnp in Settings > Default apps). save / reset / close.

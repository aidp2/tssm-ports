# TSSM Dehydrated on a Mac

TSSM Dehydrated is a fan port of The SpongeBob SquarePants Movie game. The
download holds no game data: you need your own copy of the game (Xbox,
GameCube or PlayStation 2 version) and must extract its files yourself.

## What you need

- macOS 11 (Big Sur) or newer, on an Intel Mac or an Apple Silicon Mac
  (M1 and later).
- On Apple Silicon, Rosetta 2. This version of the game is built for Intel
  and runs through Rosetta. If Rosetta is not installed, macOS offers to
  install it the first time you open the game: choose Install.

## Play

1. Open the disk image (`.dmg`) and drag **TSSM Dehydrated** to the
   Applications folder. (From the `.zip`: double-click it and move the app
   it makes to Applications.)
2. Open the app. The first time, macOS stops it (see "macOS says it cannot
   check the app" below). That happens once.
3. The first time, the launcher asks for the game's files. Open Settings,
   Game files, press Browse and choose the folder (or type its path and press
   Enter), then choose Play.

The game's files, extracted from a disc you own:

- **Xbox**: the folder that directly holds `boot.HIP`, `font.HIP` and `FMV`.
- **GameCube**: in Dolphin choose Extract Entire Disc and use the resulting
  `files` folder (the US disc was tested).
- **PlayStation 2**: the folder with `SYSTEM.CNF` and `BOOT.HIP`, from a US
  disc.

A disc image (.iso, .rvz) is not read directly: extract it first. The files
are only read, never changed.

## macOS says it cannot check the app

The app is not signed with a paid Apple developer certificate, so macOS warns
that it comes from an unidentified developer and will not open it the first
time. To open it anyway:

1. Try to open the app once. macOS says it was not opened. Choose **Done**
   (not Move to Trash).
2. Open **System Settings**, then **Privacy & Security**. Scroll down to the
   Security section: it names TSSM Dehydrated. Choose **Open Anyway**, then
   enter your Mac's password.
3. Open the app again and choose **Open** when asked.

On macOS 14 (Sonoma) and older you can instead right-click (or Control-click)
the app, choose **Open**, then **Open** again. macOS 15 and newer removed that
shortcut; use System Settings as above.

## Where things are

Settings, saves, mods and logs are in your home folder, in
`~/Library/Application Support/TSSM Dehydrated/` (`config.ini`, `saves/`,
`mods/`, `last_run.log`). To open it in Finder, choose Go, Go to Folder, and
paste that path. Settings and the About tab of the settings window show the
same places.

F1 (or Back + Start on a controller) opens the settings. The Controls tab
lists the keyboard and controller bindings. Cmd+Q quits.

## Updates

There is no updater. Download the newer version and replace the app in
Applications. Settings and saves are in your home folder, so they carry over.

## Build it yourself

You need the Xcode Command Line Tools (`xcode-select --install`), CMake and
Ninja (Homebrew: `brew install cmake ninja`). Start from a clean checkout of
the `mac` branch with the submodules initialized. Extract the unmodified
FFmpeg n9.0.2 source into a folder beside the checkout. From the checkout:

```sh
tools/macos/build_ffmpeg.sh ../FFmpeg-n9.0.2 ../ffbuild-x86_64 ../ffmpeg-x86_64 x86_64
cmake -S . -B ../build-mac-x64 -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  -DTSSM_SDL=vendored -DTSSM_RENDER_BACKENDS=GL3 -DTSSM_BUILD_TESTS=OFF \
  -DTSSM_PC_TITLE='TSSM Dehydrated' -DTSSM_PC_VERSION=0.9.6 -DTSSM_VERSION_LINE=0.9.6 \
  -DCMAKE_PREFIX_PATH="$(cd ../ffmpeg-x86_64/usr && pwd)" \
  -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON '-DCMAKE_INSTALL_RPATH=@executable_path/../Frameworks'
cmake --build ../build-mac-x64 --target tssm
tools/macos/package.sh ../build-mac-x64 ../ffmpeg-x86_64/usr/lib TSSM-Dehydrated-0.9.6-macOS [icon-1024.png]
```

`-DTSSM_SDL=vendored` builds the pinned SDL in `third_party/SDL` into the
program, rather than a Homebrew SDL the player would not have. The build is
Intel only for now: a native Apple Silicon build cannot yet reserve the memory
below 4 GB the game's allocator needs (`MAC-NOTES.md` on the mac branch's
shared notes).

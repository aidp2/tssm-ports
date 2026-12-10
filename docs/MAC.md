# TSSM Dehydrated on a Mac

TSSM Dehydrated is a fan port of The SpongeBob SquarePants Movie game. The
download holds no game data: you need your own copy of the game (Xbox,
GameCube or PlayStation 2 version) and must extract its files yourself.

## What you need

- macOS 11 (Big Sur) or newer, on an Intel Mac or an Apple Silicon Mac
  (M1 and later). The app runs natively on both; it needs no Rosetta.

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

See [Desktop updates](DESKTOP-UPDATES.md) to update from Settings.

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

The first start on a Mac (and the first after a macOS update) takes about a
second longer: the game prepares its graphics then, so that play does not
stutter later. `gl-pipelines.txt` in the same folder lists what it prepares.

F1 (or Back + Start on a controller) opens the settings. The Controls tab
lists the keyboard and controller bindings. Cmd+Q quits.

## Co-op

Online and home-network co-op for two players is part of this app: open the settings (F1), go to the
Co-op tab, and one player hosts while the other joins with a short code. Windows, Linux, Android and
the Switch play with the Mac. The guides are in the project's `docs/` folder (`HOSTING.txt` over the
internet, `JOINING.txt`, `LAN.txt` on the same home network). Nothing opens a network port until you
press a host button. If the Mac's firewall is on, macOS asks the first time you host whether
"TSSM Dehydrated" may accept incoming network connections: choose Allow (without it, other players
cannot find or join your game). Both players need the same version (this one) and their own copy of
the game's files. Two copies on one computer ("Local co-op") is for Windows only.

## Updates

Open **Settings → Updates** and check for a newer release. For a manual update,
replace the app in Applications. Settings and saves carry over from your home folder.

RecompLauncher can also install and update the zip: it carries the
`recomplauncher.json` the launcher reads, beside the app. Under the launcher,
settings, saves, mods and logs stay in the game's own `recompdata` folder there
(`docs/RECOMPLAUNCHER.md`).

## Build it yourself

You need the Xcode Command Line Tools (`xcode-select --install`), CMake and
Ninja (Homebrew: `brew install cmake ninja`). Start from a clean checkout of
the `mac` branch with the submodules initialized. Extract the unmodified
FFmpeg n9.0.2 source into a folder beside the checkout. The app is universal:
each architecture is built on its own, then the two are joined. From the
checkout:

```sh
for arch in arm64 x86_64; do
  tools/macos/build_ffmpeg.sh ../FFmpeg-n9.0.2 ../ffmpeg-$arch $arch
  cmake -S . -B ../build-mac-$arch -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES=$arch -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
    -DTSSM_SDL=vendored -DTSSM_RENDER_BACKENDS=GL3 -DTSSM_BUILD_TESTS=OFF \
    -DTSSM_PC_TITLE='TSSM Dehydrated' -DTSSM_PC_VERSION=0.9.9 -DTSSM_VERSION_LINE=0.9.9 \
    -DCMAKE_PREFIX_PATH="$(cd ../ffmpeg-$arch/usr && pwd)" \
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON '-DCMAKE_INSTALL_RPATH=@executable_path/../Frameworks'
  cmake --build ../build-mac-$arch --target tssm tssm-update
done
tools/macos/make_universal.sh ../build-mac-arm64 ../build-mac-x86_64 ../ffmpeg-arm64/usr/lib \
  ../ffmpeg-x86_64/usr/lib ../build-mac-universal
tools/macos/package.sh ../build-mac-universal ../build-mac-universal/lib TSSM-Dehydrated-0.9.9-macOS [icon.png]
```

`tools/macos/gl-pipelines.txt` is the list of GPU pipelines the app builds
ahead of play (`tools/librw/sdl3_mac_warm_pipelines.patch`). After a change
to the renderer or its shaders, make it again from a built app and your own
game files: `tools/macos/collect_pipelines.sh <app> <game-files> tools/macos/gl-pipelines.txt`
(about 15 minutes; it boots every level of each release).

`-DTSSM_SDL=vendored` builds the pinned SDL in `third_party/SDL` into the
program, rather than a Homebrew SDL the player would not have. On Apple
Silicon the game's 32-bit addresses live in a window above 4 GB
(`src/SB/Core/pc/compat/types.h`, `TSSM_ADDR32_WINDOW`), because macOS keeps
the whole low 4 GB unmapped there; the Intel slice is linked with a small
`__PAGEZERO` and uses the low memory as the other PC builds do.

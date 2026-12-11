# TSSM Dehydrated on Linux and the Steam Deck

TSSM Dehydrated is a fan port of The SpongeBob SquarePants Movie game. The
download holds no game data: you need your own copy of the game (Xbox,
GameCube or PlayStation 2 version) and must extract its files yourself.

## What you need

- An x86-64 Linux desktop with glibc 2.39 or newer (Ubuntu 24.04, Fedora 40,
  Arch, SteamOS 3 and the like), OpenGL 3.3, and an X11 or Wayland session.
- Sound through PipeWire, PulseAudio or ALSA, whichever your system has.
- The download holds the program and its movie decoder libraries. The window,
  graphics and sound libraries come from your system (SDL is built in).

## Play

1. Extract `TSSM-Dehydrated-0.9.9-Linux-x86_64.tar.gz` into a folder of its own:
   `tar xzf TSSM-Dehydrated-0.9.9-Linux-x86_64.tar.gz`
2. Run `./run.sh` from that folder, or double-click `run.sh` and choose Run
   in your file manager. If the file manager does not offer it, run
   `chmod +x run.sh tssm` once.
3. The first time, the launcher asks for the game's files. Open Settings,
   Game files, type the folder path and press Enter (or press Browse where
   your desktop has a file picker), then choose Play.

The game's files, extracted from a disc you own:

- **Xbox**: the folder that directly holds `boot.HIP`, `font.HIP` and `FMV`.
- **GameCube**: in Dolphin choose Extract Entire Disc and use the resulting
  `files` folder (the US disc was tested).
- **PlayStation 2**: the folder with `SYSTEM.CNF` and `BOOT.HIP`, from a US
  disc.

A disc image (.iso, .rvz) is not read directly: extract it first. The files
are only read, never changed.

Settings are in `${XDG_CONFIG_HOME:-$HOME/.config}/tssm/config.ini`. Saves,
mods and logs are under `${XDG_DATA_HOME:-$HOME/.local/share}/tssm/`.
F1 (or Back + Start on a controller) opens the settings. The Controls tab
lists the keyboard and controller bindings.

See [Desktop updates](DESKTOP-UPDATES.md) to update from Settings.

## Steam Deck

On a Steam Deck the program starts fullscreen and draws at the screen's
1280x800 by default, with the controller prompts of the controller you use.
These are only starting values: anything you have saved in `config.ini` is
kept. The Deck is detected from the `SteamDeck=1` environment variable Steam
sets, or from the board name (Jupiter or Galileo).

Add it to Steam, in Desktop Mode:

1. Extract the download to a folder in your home folder, for example
   `~/Games/tssm`. (Not onto a drive that is mounted without permission to
   run programs.)
2. Put your own game files in a folder, for example `~/Games/tssm-files/xbox`
   (or `gamecube`, `ps2`). A microSD card works: it is under `/run/media/`.
3. In Steam, choose Games, Add a Non-Steam Game to My Library, Browse,
   switch the file filter to All Files, and pick `run.sh` from the folder
   from step 1. Add it. Optionally set Start In to that folder.
4. Launch it once from Desktop Mode, enter the game's folder in the launcher
   (Settings, Game files, type the path, Enter) and choose Play. Your choice
   is saved.
5. Switch back to Game Mode. The game is in the Non-Steam section of your
   library.

In Game Mode the controller works through Steam Input: leave the layout on
the default Gamepad template. A keyboard-and-mouse layout makes Steam press
keys instead; the game plays that way too. Back + Start is View + Menu. The
Steam button plus X opens Steam's on-screen keyboard for typing a folder
path. The game also runs without Steam's runtime container and inside it.

## Co-op

Online and home-network co-op for two players is part of this build: open the
settings (F1), go to the Co-op tab, and one player hosts while the other joins
with a short code. The archive holds the three guides, `HOSTING.txt` (over the
internet), `JOINING.txt` and `LAN.txt` (the same home network), and they are in
`docs/` too. Nothing opens a network port until you press a host button. The
game uses UDP port 2171 for hosting and 2172 to answer the "Games on this
network" search; if your firewall is on (`ufw`, for example), allow both in
(`sudo ufw allow 2171:2172/udp`). Both players need the
same version (this one) and their own copy of the game's files. Windows, macOS,
Android and the Switch play with Linux. Two copies on one PC ("Local co-op") is
for Windows only.

## Updates

Open **Settings → Updates** and check for a newer release. For a manual update,
extract a newer archive to a new folder and run its `run.sh`. Settings and saves
carry over from your home folder.

RecompLauncher can also install and update it: the archive carries the
`recomplauncher.json` it reads. Under the launcher, settings, saves, mods and
logs stay in the game's own `recompdata` folder there (`docs/RECOMPLAUNCHER.md`).

## Build it yourself

Use GCC, CMake, Ninja, and the SDL desktop development packages for Wayland,
X11, PulseAudio, ALSA and PipeWire. Start from a clean checkout with the SDL,
ImGui and librw submodules initialized. Use an x86-64 Ubuntu 24.04 build
environment for the release baseline.

Extract the unmodified FFmpeg n9.0.2 archive attached to the release into the
parent of the source checkout. From the checkout:

```sh
tools/linux/build_ffmpeg.sh ../FFmpeg-n9.0.2 ../ffmpeg-build ../ffmpeg
cmake -S . -B ../build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DTSSM_RENDER_BACKENDS=GL3 -DTSSM_BUILD_TESTS=OFF \
  -DTSSM_DESKTOP_UPDATE=ON -DTSSM_PC_TITLE='TSSM Dehydrated' -DTSSM_PC_VERSION=0.9.9 \
  -DTSSM_VERSION_LINE=0.9.9 \
  -DCMAKE_PREFIX_PATH="$(realpath ../ffmpeg/usr)" \
  -DCMAKE_EXE_LINKER_FLAGS='-static-libstdc++ -static-libgcc' \
  -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON '-DCMAKE_INSTALL_RPATH=$ORIGIN/lib'
cmake --build ../build-linux --target tssm tssm-update
tools/linux/package.sh ../build-linux ../ffmpeg/usr/lib TSSM-Dehydrated-0.9.9-Linux-x86_64
```

`package.sh` needs `patchelf`. The Vulkan renderer is not part of the Linux
download.

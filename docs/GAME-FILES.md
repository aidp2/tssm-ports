# Which game files should I use?

**Xbox files are recommended for the best experience.** They loaded fastest in every
timing test so far, have the sharpest textures and movies and the best sound, and they are
the only files with every Xbox extra. GameCube and PlayStation 2 files work too: the
levels, controls, enemies, the Patty Wagon, cheats and saves are the same with all three,
so you can change files later and keep playing the same save.

The discs tested are the Xbox disc (US), the GameCube USA disc (GGVE78) and the
PlayStation 2 USA disc (SLUS-209.04).

## At a glance

| | Xbox | GameCube | PlayStation 2 |
|---|---|---|---|
| **Recommended** | **yes** | | |
| Loading a level on a PC (SSD) | 34-70 ms, the fastest | 67-126 ms | 67-128 ms |
| Loading No Cheese! on the New 3DS (emulator) | 11.5 s | 20.1 s (+75%) | 15.4 s (+34%) |
| Memory a level uses on the New 3DS | 41 MB, the least | 55-56 MB | 48-49 MB |
| Textures | the sharpest | 21% are smaller | 13% are smaller, with fewer detail levels; halved on the New 3DS |
| Distant objects switch to simpler models | at the Xbox distance | at the GameCube's own (No Cheese!'s crowd at half the distance) | at about half the Xbox distance |
| Xbox water (1) | yes | no | no |
| PS2 water (1) | yes | no | yes |
| Sonic Wave Guitar swirl (3) | yes | no | no |
| Moving fish crowds (2) | No Cheese! and Sandwich Driving 101 | No Cheese! only | both are in the files (Sandwich Driving 101's seen moving, No Cheese!'s not yet checked) |
| Spotlights and disco lights (2) | all | none in Bubble Blowing Baby Hunt | all are in the files (not yet seen switching on) |
| Glow, and 60 fps in the six 30 fps levels (2) | yes | yes | yes |
| Movies | 640x480 | 512x480 | 512x448, with thin black bands |
| Two extra promo trailers | no | yes | yes |
| Music | stereo | stereo | mono |
| Sound effects | 16,000 to 44,100 Hz | 32,000 Hz, mono | 11,025 to 22,050 Hz |
| Cutscene sound | 44,100 or 48,000 Hz | 22,050 Hz, mono, the GameCube's own tracks | 44,100 or 48,000 Hz |
| Sound mix | the Xbox's | the GameCube's | the PS2's |
| Title screen | the Xbox's | the GameCube's own, and its own credits | the PS2's |
| Button pictures and wording | each controller's own | each controller's own | each controller's own |
| HOME Menu banner maker (New 3DS `.cia`) | banner and icon | banner and icon | banner; the standard icon |
| Getting the files | an XISO extractor | Dolphin | 7-Zip |
| Size once extracted | 989 MB | 792 MB | 840 MB |
| Saves and gameplay | the same | the same | the same |
| Testing | the most | | |

(1) Drawn on Direct3D 11, Direct3D 9 in shader mode, OpenGL 3, Android and the Switch (the
PS2 water not yet checked on a phone or a Switch); not on Vulkan, Direct3D 9's fixed mode or
the New 3DS.
(2) An Xbox extra. The New 3DS leaves the Xbox extras out whatever the files, so there all
three look the same on these rows.
(3) Drawn on a PC with Direct3D 11, Direct3D 9 in shader mode or OpenGL 3; not on Vulkan,
Direct3D 9's fixed mode, Android, the Switch or the New 3DS.

## Why they differ

### Load times

- **Xbox files need no converting, so they loaded fastest in the tests.** The port reads the Xbox's data
  as it is. Its level files are the biggest (No Cheese!: 26.2 MB, against 12.4 MB from the
  GameCube and 16.7 MB from the PS2), but on an SSD, where they were timed, reading a few
  more megabytes costs far less than converting. On a hard disk with nothing cached, the
  extra 10 to 14 MB a level can take about a tenth of a second to read, about as long as the
  other files take to convert, so there the three may load in about the same time (not
  timed).
- **GameCube files are converted as each level loads.** The GameCube stores its data in the
  opposite byte order, so every item in every file (2,849 in the main file of DE01 alone) is
  rearranged as the file opens, the texture names the disc leaves blank are filled back in,
  and the textures, models and sound are read in the GameCube's own formats.
- **PlayStation 2 files are partly converted.** Their data already has the Xbox's layout, so
  only the texture names are restored, but every texture has to be unpacked into full colour
  (and halved on the New 3DS) and every world model is rebuilt from the PS2's format.
- **On a PC you will not notice it.** Measured on Windows (64-bit, files on an SSD and
  already in Windows' file cache), three runs each, the middle one shown:

  | Level | Xbox | GameCube | PlayStation 2 |
  |---|---|---|---|
  | No Cheese! (BB02) | 61 ms | 110 ms | 114 ms |
  | JK01 | 68 ms | 124 ms | 128 ms |
  | DE01, the largest level | 70 ms | 126 ms | 123 ms |
  | The Frogfish (B101) | 34 ms | 67 ms | 67 ms |

  GameCube and PlayStation 2 files take about 1.8 to 2 times as long as Xbox files, but that
  is only 33 to 60 thousandths of a second more. From starting the game to playing, the whole
  difference is 0.02 to 0.08 s.
- **On the New 3DS you will.** Its slower processor turns those thousandths of a second
  into seconds: No Cheese! loads in 11.5 s with Xbox files, 15.4 s with PlayStation 2
  files and 20.1 s with GameCube files. PlayStation 2 levels take about a third to a half
  longer than with Xbox files, and GameCube levels about three quarters longer (measured on
  No Cheese! only). On a console, reading the bigger Xbox files from the SD card also takes
  longer, which may narrow the gap a little (not timed). With GameCube files, a level you
  visit again decodes its sounds again, which adds 1.3 to 3.5 s. These figures are from the
  Azahar emulator, not yet from a console. The frame rate is the same with all three.
- **Android, the Switch, Linux and macOS** use the same conversion as the PC. Their load
  times have not been measured.
- **Nothing converted is saved to disk, on purpose.** A store of converted files would take
  up to 478 MB to save a few thousandths of a second on a PC. GameCube files are kept
  converted in memory instead (up to 32 files or 64 MB on a PC), so the start-up and menu
  files are converted only once each time you play.

### Memory

- Converted files take more memory, so Xbox files use the least and GameCube files the most.
  This only matters on the New 3DS (41 MB a level with Xbox files, 48 to 49 MB with
  PlayStation 2 files, 55 to 56 MB with GameCube files).

### Looks

- **Textures:** the GameCube and PS2 discs store some textures smaller than the Xbox disc
  does (21% of the GameCube's, 13% of the PS2's), and the PS2 stores only 1 to 3 detail
  levels per texture where the Xbox stores 6 to 10 (the port makes the rest). On the New 3DS,
  PlayStation 2 textures are also halved.
- **Distant objects:** each disc says how far away objects switch to simpler models. The PS2's
  distances are about half the Xbox's (in AM01, 25 and 75 units against 50 and 150), so the
  simpler models show nearer the camera, as on a PS2. The GameCube files draw No Cheese!'s
  crowd to 75 units, against the Xbox's 150.
- **Xbox water** (the tanks in Google-Eyes and Smelly Knick Knacks and the sea in Dennis
  Strikes Back): only the Xbox files have it. The GameCube files have no water data, and the
  PS2 files lack the extra water textures it needs, so with them the game uses the GameCube
  water.
- **PS2 water:** the port builds it from the Xbox or the PS2 files; the GameCube files cannot
  make it. It needs the same renderers as the Xbox water, and has not yet been checked on a
  phone or a Switch.
- **Dennis Strikes Back with PlayStation 2 files:** the PS2 disc has no GameCube sea, so with
  the GameCube water its sea is a flat lavender-grey surface. Pick the PS2 water instead
  (*Enhancements*, *Water*). On the New 3DS, which has only the GameCube water, it stays flat.
- **Sonic Wave Guitar swirl:** only the Xbox disc has the picture the swirl is made from. It
  is drawn on a PC with Direct3D 11, Direct3D 9 in shader mode or OpenGL 3; not yet on Vulkan,
  Direct3D 9's fixed mode, Android or the Switch, and not on the New 3DS.
- **Moving fish crowds:** the Xbox files have both. The PS2 files have both too; Sandwich
  Driving 101's has been seen moving with them, No Cheese!'s not yet. The GameCube files
  have no moving crowd for Sandwich Driving 101, so it stands still; No Cheese!'s is rebuilt
  from 11 unused fish in them. Not on the New 3DS.
- **Spotlights and disco lights:** the Xbox files have all of them. The PS2 files have all of
  them too (Bubble Blowing Baby Hunt has the Xbox's 12 lights), but with PS2 files they have
  not yet been seen switching on in play. The GameCube files have no disco lights for
  Bubble Blowing Baby Hunt; the spotlights of No Cheese! and Turn the Tables on Plankton
  work with them. Not on the New 3DS.
- **Glow, and 60 fps in the six levels the GameCube holds at 30 fps:** these come from the
  program, not the files, so they are the same with all three. The one exception is Mindy's
  talk window in Bubble Blowing Baby Hunt, which glows only with Xbox files. Not on the
  New 3DS.
- **Movies:** each disc's movies are made at its own size: Xbox 640x480 (one logo 720x486),
  GameCube 512x480, and PS2 512x448, which leaves thin black bands above and below.
- **Extra trailers:** the GameCube and PS2 discs have two promo trailers that the Xbox disc
  lacks (PromoFOP and PromoJmy). A mod can add them to Xbox files (`docs/MODDING.md`).
- **Title screen and credits:** GameCube files keep the GameCube's own title-screen wording
  and background, and its own credits.

### Sound

- **Music:** the PS2's music is the Xbox's stereo music mixed down to mono. Xbox and GameCube
  music is stereo.
- **Sound effects:** each disc stores them at its own quality: Xbox 16,000 to 44,100 Hz,
  GameCube 32,000 Hz mono, PS2 11,025 to 22,050 Hz. They sound clearest from the Xbox files.
- **Cutscene sound:** the GameCube disc has its own cutscene tracks, 22,050 Hz mono and often
  a second or two longer. The Xbox and PS2 ones are 44,100 or 48,000 Hz.
- **The PS2's mix:** with PS2 files the game mixes sound the PS2's way. A sound in the centre
  (music, speech, menus, cutscenes) is about 3 dB quieter than one panned to a side, and
  sounds in the world fade out with distance.

### Words and buttons

- Each disc has its own button pictures and wording (Xbox "Pull ... the Right Trigger",
  GameCube "Press ... R Button", PS2 "Press" with L1, R1, L2 and R2). In practice it makes no
  difference: by default every controller shows its own button pictures whatever the files,
  and the save screen text (Settings tab) can use any disc's wording.

### Other

- **HOME Menu banner maker** (New 3DS, the `.cia` only): it works with all three, but with
  PS2 files the icon stays the standard one, because the PS2 disc has no suitable picture.
- **Getting the files:** Xbox files need an XISO extractor (the folder that holds `boot.HIP`,
  `font.HIP` and `FMV`); GameCube files need Dolphin (right-click the game, *Extract Entire
  Disc*, then the `files` folder); PS2 files need 7-Zip, which opens the disc image (the
  folder that holds `SYSTEM.CNF` and `BOOT.HIP`).
- **Size once extracted:** Xbox 989 MB, PS2 840 MB, GameCube 792 MB. It matters most on an
  SD card.
- **Saves and gameplay:** the same game code runs with all three, and a save is the same
  whichever files made it.
- **Testing:** Xbox files have had the most.


# Gecko and Action Replay data codes

The engine accepts one Gecko or decrypted Action Replay code at a time for
checking. A Dolphin INI section header supplies the format. Choose the format
when the same words can mean different things. Replace value placeholders
before enabling a code.

The port translates retail GameCube addresses to fields in named game objects.
It models those fields in GameCube byte order, even with Xbox assets or on a
64-bit build. An unaligned Action Replay write can affect adjacent fields. The
line report names the fields it touches and shows the bit patterns that change.
Assembly inserts, executable addresses, unregistered objects, and raw heap
addresses are refused. A refused line prevents the rest of its code from
running, with one exception. The two redundant instruction lines in the
recognised flythrough skip sequence are treated as unnecessary.

The port runs active codes at 59.94 Hz during menus and gameplay, with at most
four runs per frame after a hitch. It also runs the active list once after
reading SB04.INI, with an empty controller image. The loading, FMV, and save
screens have no Gecko tick. Controller conditions use the port's current input
translated into the GameCube button word. Codes can use the top 4 KiB of
retail MEM1 as private scratch, shared between active codes for the current
activation.

Turning codes off restores the original contents of modified tables. The game
keeps live changes such as points, upgrades, health, and timers. Fields copied
when a level starts take effect from the next load. A code that changes a
serialized field is identified by the checker. Saves use the same layout.

The release set includes pickup scaling, Popper avoidance, chest counts, enemy
health, and player attack damage. The list's enemy-health version writes only
the health byte. The list's attack-damage version uses the Star Spin entry in
the damage table. The pickup-scale and chest-table end markers are protected.

Gecko direct halfword and word writes use aligned targets in this engine.
Comparison against the Dolphin handler is pending. The supported Gecko set
covers direct writes and fills, byte runs, serial writes, memory conditionals,
basic base/pointer operations, and terminators. Encrypted Action Replay,
register operations, PowerPC hooks, and general heap traversal are outside
this release.

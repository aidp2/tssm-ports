"""Export self-contained codes.ini fixtures for the Dolphin 0.9.9 parity checks.

Use one fixture at a time with the scene listed in its case.json. The points
counter and the memory addresses are for the US retail GameCube game (GGVE78).
Use a blank test save for each fixture.
"""

import argparse
from dataclasses import asdict, dataclass
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
POINTS = (0x804AF834, 4, "globals.player.InvManlinessPoints")
GOOBER = (0x804AF83C, 4, "globals.player.InvGoofyGoober")
MARKERS = {
    "WA-52": ((0x803626B4, 4, "Popper::Config::cfg_popper_v1.ranges.rad_tooclose"), 5210),
    "WA-53": ((0x8036DBF0, 4, "TreasureChestsPerLevel[0].total"), 5310),
    "WA-61": ((0x80393178, 4, "sCustomLevelScales[0].scaling"), 6110),
    "WA-63": ((0x803622F3, 1, "Fogger::Config::cfg_fogger_v2.health.pts_healthMax"), 6310),
    "WA-64": ((0x80361DDB, 1, "NME::DamageTable::dmg_table[5][1]"), 6410),
}


@dataclass
class Case:
    name: str
    scene: str
    operator: str
    codes: list[tuple[str, str, list[str]]]
    targets: list[tuple[int, int, str]]
    expected: list[int | None]
    note: str = ""

def lines(body):
    return [line.strip() for line in body.strip().splitlines() if line.strip()]

def code(name, body, fmt="Gecko"):
    return (fmt, name, lines(body))

def gecko(name, operator, body, expected, *, extra=(), targets=(POINTS,)):
    return Case(name, "PT03", operator, [code("Parity " + name, body), *extra],
                list(targets), list(expected))

def release_fixtures():
    sample = (ROOT/"src/SB/Core/pc/gecko/atlas_data_test.inc").read_text()
    items = re.findall(r'\{ "([^"]+)", IGECKO_FORMAT_(AR|GECKO), [A-Z_]+,\s*(.*?)\s*\},', sample, re.DOTALL)
    return {name:(fmt, "\n".join(re.findall(r'"([^"]+)\\n"', stanzas))) for name, fmt, stanzas in items}

def release():
    fixtures = release_fixtures()
    specs = [("WA-52", "PT03", "Poppers Don't Evade You", 0),
             ("WA-53", "PT03", "Level Chest Count Modifier", 2),
             ("WA-61", "TR01", "Disable Driving and Sliding Pickup Scales", 0),
             ("WA-63", "PT03", "Enemy Health Modifier", 1),
             ("WA-64", "PT03", "Player Attack Damage Modifier", 7)]
    for name, scene, label, expected in specs:
        target, marker = MARKERS[name]
        # Read the actual changed field and show a diagnostic number in the native
        # points HUD. Keep the witness independent of the table-writing AR code.
        addr, width, _ = target
        targets = [target, POINTS]
        values = [expected, marker]
        if name == "WA-52":
            # The first byte of the unaligned AR word is the health byte.
            # The memory readback and write log also check the following float.
            opcode = 0x283626B2
            compare = 0xFF000005
            targets.insert(1, (0x803626B0, 4, "Popper::Config::cfg_popper_v1.health.pts_healthMax"))
            values.insert(1, 5)
        elif width == 1:
            opcode = 0x28000000 | ((addr & ~1) & 0x01FFFFFF)
            compare = (0xFF000000 | expected) if addr & 1 else (0x00FF0000 | (expected << 8))
        else:
            opcode = 0x20000000 | (addr & 0x01FFFFFF)
            compare = expected
        witness = (
            f"044AF834 00000000\n{opcode:08X} {compare:08X}\n"
            f"044AF834 {marker:08X}\nE0000000 80008000"
        )
        yield Case(
            name, scene, "release-list Action Replay",
            [code(label, fixtures[name + "-release"][1], "ActionReplay"),
             code("Readback witness " + name, witness)],
            targets, values,
            "The points counter reports the diagnostic conditional.",
        )
    yield Case("WA-62", "TR01", "refused Action Replay",
               [code("Make a level have Driving/Sliding Pickup Scales", fixtures["WA-62"][1], "ActionReplay")],
               [(0x803931AC, 4, "sCustomLevelScales[7].levelID"), (0x803931B0, 4, "sCustomLevelScales[7].scaling")],
               [0x42423032, 0x8039314C], "Retail overwrites the terminator. Port should refuse.")

def all_cases():
    probes = [
        gecko("write8", "00 byte write", "044AF834 00000000\n004AF837 0000007B", [123]),
        gecko("write16", "02 halfword write", "044AF834 00000000\n024AF836 000004D2", [1234]),
        gecko("write32", "04 word write", "044AF834 00000929", [2345]),
        gecko("fill8", "00 byte fill", "044AF834 00000000\n004AF836 00010012", [0x1212]),
        gecko("fill16", "02 halfword fill", "024AF834 00010001", [0x10001]),
        gecko("bytes06", "06 byte run", "064AF834 00000004\n00000D80 AABBCCDD", [3456]),
        gecko("serial08", "08 serial write", "044AF834 00000000\n084AF835 00000001\n00020001 00000001", [0x10203]),
        gecko("if16", "28/2A/2C/2E masked conditions", """
            044AF834 00001542
            284AF836 FF000042
            2A4AF836 FF000043
            2C4AF836 FF000040
            2E4AF836 FF000043
            044AF834 00000FAB
            E0000000 80008000
        """, [4011]),
        gecko("nested-else", "nested 28 and E2100000 else", """
            044AF834 00001542
            284AF836 FF000042
            284AF836 FF000043
            044AF834 00000001
            E2100000 00000000
            044AF834 00000FAC
            E2000001 00000000
            E2100000 00000000
            044AF834 00000002
            E0000000 80008000
        """, [4012]),
        gecko("skipped-outer", "nested 28 else under a false outer if", """
            044AF834 00000FAD
            284AF836 FF000099
            284AF836 FF0000AD
            044AF834 00000001
            E2100000 00000000
            044AF834 00000002
            E0000000 80008000
        """, [4013]),
        gecko("if32-unaligned", "unaligned 20 and 22/24/26 comparisons", """
            044AF834 00001200
            204AF836 00001200
            224AF834 00001201
            244AF834 000011FF
            264AF834 00001201
            044AF834 0000104D
            E0000000 80008000
        """, [4173]),
        gecko("ba-load-store", "40Y dereference and 44 without Y", """
            044AF834 00000000
            057FF000 804AF834
            40010000 017FF000
            44000000 017FF004
            217FF004 804AF834
            044AF834 00001389
            E0000000 80008000
        """, [5001, 0x804AF834], targets=(POINTS, (0x817FF004, 4, "scratch"))),
        gecko("po-load-y", "48Y loads relative to kept ba", """
            057FF000 804AF834
            4A000000 80400000
            48010000 017FF000
            14000000 0000138A
            E0000000 80008000
        """, [5002]),
        gecko("po-set-y", "4AY uses kept ba, not po", """
            42000000 80400000
            4A000000 80400000
            4A010000 004AF834
            14000000 0000138B
            E0000000 80008000
        """, [5003]),
        gecko("po-store", "4C without Y writes at kept ba", """
            42000000 80400010
            4A000000 804AF834
            4C000000 017FF014
            217FF014 804AF834
            044AF834 0000138C
            E0000000 80008000
        """, [5004, 0x804AF834], targets=(POINTS, (0x817FF014, 4, "scratch"))),
        gecko("list-scope", "ba and po state between Gecko entries",
              "42000000 80400000\n4A100000 00000008", [5005, 15, 0x80400000],
              targets=(POINTS, GOOBER, (0x817FF020, 4, "scratch")), extra=(code("Scope consumer", """
            44000000 017FF020
            144AF834 0000000F
            217FF020 80400000
            204AF83C 0000000F
            044AF834 0000138D
            E0000000 80008000
        """),)),
        gecko("f0", "F0000000 mid-list inside a false condition",
              "044AF834 00001771\n204AF834 00000005\nF0000000 00000000\nE0000000 80008000\n044AF834 00001772",
              [6001], extra=(code("Must stay stopped", "044AF834 00001773"),)),
        Case("ar-direct", "PT03", "decrypted Action Replay word write",
             [code("AR points diagnostic", "044AF834 00001B59", "ActionReplay")],
             [POINTS], [7001]),
    ]
    atlas = release_fixtures()
    probes.extend([
        Case("WA-25", "PT03", "atlas Action Replay 00 fill and byte write",
             [code("Patrick All Upgrades", atlas["WA-25"][1], "ActionReplay"),
              code("Readback witness WA-25",
                   "044AF834 00000000\n284AE55C FF000002\n284AE55E 00000202\n"
                   "284AE560 00FF0200\n044AF834 0000007D\nE0000000 80008000")],
             [(0x804AE559 + i, 1, f"globals.player.g.PowerUp[{i}]") for i in (4, 5, 6, 7, 9)]
             + [POINTS],
             [2, 2, 2, 2, 3, 125]),
        Case("WA-27", "PT03", "atlas Action Replay 00 byte write",
             [code("Infinite Upgrade Points", atlas["WA-27"][1], "ActionReplay"),
              code("Readback witness WA-27",
                   "044AF834 00000000\n284AF948 0000001E\n044AF834 0000007F\nE0000000 80008000")],
             [(0x804AF948, 2, "globals.player.CurrentUnusedSkillPoints"), POINTS], [30, 127]),
        Case("WA-28", "PT03", "atlas Action Replay 52 and two 02 writes",
             [code("Infinite Health", atlas["WA-28"][1], "ActionReplay"),
              code("Readback witness WA-28",
                   "044AF834 00000000\n204AE9E0 00000006\n204AEE50 00000006\n"
                   "044AF834 00000080\nE0000000 80008000")],
             [(0x804AE9E0, 4, "globals.player.sb.Health"),
              (0x804AEE50, 4, "globals.player.patrick.Health"), POINTS], [6, 6, 128]),
        Case("WA-67", "PT03", "atlas Action Replay 00 fill into scratch",
             [code("No FMVs", atlas["WA-67"][1], "ActionReplay")],
             [(0x817FFDC5, 1, "scratch")], [0],
             "Retail Action Replay zeroes the top-of-memory disc file table range."),
        Case("WA-62-marker", "TR01", "Gecko witness for the protected end row",
             [code("Make a level have Driving/Sliding Pickup Scales", atlas["WA-62"][1], "ActionReplay"),
              code("Zero end-row witness", "044AF834 00000000\n203931AC 00000000\n203931B0 00000000\n044AF834 0000003E\nE0000000 80008000")],
             [(0x803931AC, 4, "sCustomLevelScales[7].levelID"), (0x803931B0, 4, "sCustomLevelScales[7].scaling"), POINTS],
             [0, 0, 62]),
    ])
    return [Case("control-PT03", "PT03", "no codes", [], [POINTS], [None]),
            Case("control-TR01", "TR01", "no codes", [], [(0x803931AC, 4, "end-marker scene ID"),
                  (0x803931B0, 4, "word after table")], [None, None]),
            *release(), *probes]

def ini(case):
    result = []
    for fmt in ("ActionReplay", "Gecko"):
        group = [row for row in case.codes if row[0] == fmt]
        if group:
            result.append(f"[{fmt}]")
            for _, name, body in group:
                result.extend(["$" + name, *body])
            result.append(f"[{fmt}_Enabled]")
            result.extend("$" + name for _, name, _ in group)
    return "\n".join(result) + "\n"

def save(destination):
    for case in all_cases():
        where = destination / case.name
        where.mkdir(parents=True, exist_ok=True)
        (where / "codes.ini").write_text(ini(case), encoding="ascii")
        (where / "case.json").write_text(json.dumps(asdict(case), indent=2) + "\n", encoding="ascii")

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="output directory for fixture subfolders")
    save(parser.parse_args().destination)

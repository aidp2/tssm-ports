
"""Select the GameCube retail symbols and C++ fields registered by Gecko.

Each root names the unity unit that can see it. Member paths are deliberately
explicit because reachability alone does not establish safe write semantics.
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SYMBOLS = ROOT / "config/GGVE78/symbols.txt"

def symbols():
    pattern = re.compile(r"^(.+?) = \.(\w+):0x([0-9A-Fa-f]+);.*?type:(\w+).*?size:0x([0-9A-Fa-f]+)")
    return {
        name: (section, int(addr, 16), kind, int(size, 16))
        for line in SYMBOLS.read_text(encoding="utf-8").splitlines()
        if (match := pattern.match(line))
        for name, section, addr, kind, size in [match.groups()]
    }

def demangle(name):
    if "__Q" not in name:
        return name
    name, encoding = name.split("__Q")
    count, encoding = int(encoding[0]), encoding[1:]
    names = []
    for _ in range(count):
        length = re.match(r"\d+", encoding).group()
        encoding = encoding[len(length):]
        names.append(encoding[:int(length)])
        encoding = encoding[int(length):]
    if encoding:
        raise ValueError(encoding)
    return "::".join([*names, name])

def array(path, count, flags="0", maximum="UINT32_MAX"):
    return [(f"{path}[{i}]", flags, maximum) for i in range(count)]

def field(path="", flags="0", maximum="UINT32_MAX"):
    return (path, flags, maximum)

def roots():
    # RestoreGlobal: set once at start-up, so put back when codes turn off.
    # RestoreIfUnchanged: as RestoreGlobal, unless a port cheat or setting changed it since.
    yield "zMain", "globals", [
        *[field(f".player.{path}", "RestoreIfUnchanged")
          for path in ("g.CheatAlwaysPortal", "g.CheatFlyToggle")],
        field(".player.g.FriendlySelectMode", "RestoreGlobal"),
        *[field(f".player.{path}") for path in (
            "sb.Health", "patrick.Health", "spongepat.Health", "ControlOffTimer",
            "Jump_CurrGravity", "bbowlInitVel", "IsBubbleBowling", "CurrentUnusedSkillPoints",
        )],
        field(".player.carry.fruitLifetime", "NextLoad"),
        *[field(f".player.{path}", "Save") for path in (
            "InvManlinessPoints", "InvGoofyGoober", "InvTreasureChestTotal",
            "InvTreasureChestOpened", "CurrentSpentSkillPoints",
        )],
        *array(".player.g.PowerUp", 10, "Save", "3"),
        *array(".player.InvTreasureChest", 20, "Save"),
        *array(".player.InvLevelPickups", 20, "Save"),
    ]
    yield "zMain", "xglobals", [field("", "Ptr | ReadOnly")]
    yield "zMain", "gSkipTimeFlythrough", [field("", "RestoreGlobal")]
    yield "zWad1", "zcam_playervel", [field("", "Ptr | ReadOnly")]
    yield "zWad1", "MAX_NITROS", [field("", "RestoreGlobal", "0x7FFFFFFF")]
    yield "zWad2", "g_flg_chEnabled", [field("", "Save")]
    yield "xCamera", "xcam_do_collis", [field()]
    yield "xWad5", "sFullScreenGlareEnabled", [field("", "RestoreGlobal")]
    yield "xWad4", "mPad", [field(f"[{i}].on", "ReadOnly") for i in range(4)]
    yield "zWadEnt", "gCurrentPlayer", [field("", "0", "3")]
    for name in ("sPlayerAttackInAir", "sBubbleBowlTimer", "sPlayerIn"):
        yield "zWadEnt", name, [field()]
    yield "zWadEnt", "shared__Q29oob_state8OOBState", [field(".flags")]
    for name in ("sPickupScalingPlatform", "sPickupScalingDrive", "sPickupScalingSlide"):
        yield "zWadEnt", name, [
            field(f"[{i}]", "Table | ScaleArray" if i == 0 else "Table") for i in range(5)
        ]
    yield "zWadEnt", "sCustomLevelScales", [
        field(f"[{i}].{member}", "Table" + (" | Ptr" if member == "scaling" else "")
              + (" | EndRow" if i == 7 else ""))
        for i in range(8) for member in ("levelID", "scaling")
    ]
    yield "zWadEnt", "TreasureChestsPerLevel", [
        field(f"[{i}].{member}", "Table | NextLoad" + (
            " | ZeroTail" if i == 14 else " | Preserve" if member == "level" else ""))
        for i in range(15) for member in ("level", "total")
    ]
    yield "zWadEnt", "spongebobCostumeAtomicOrder", [
        field(f"[{row}][{column}]", "Table", "10") for row in range(11) for column in range(11)
    ]
    yield "zWadNME", "dmg_table__Q23NME11DamageTable", [
        field(f"[{row}][{column}]", "Table") for row in range(10) for column in range(4)
    ]

    configs = [
        ("Popper", "popper_v", 3, "ranges.rad_tooclose"),
        ("Slammer", "slammer_v", 3, "chase.spd_chase"),
        ("Fogger", "fogger_v", 3, "battle.tym_predict"),
        ("Flinger", "flinger_v", 3, "ranges.rad_tooclose"),
        ("Spinner", "spinner_v", 3, "battle.spd_move"),
        ("Mervyn", "mervyn_v", (3,), "ranges.rad_tooclose"),
        ("Barrel", "tb_v", 3, "ranges.rad_plyrSeen"),
        ("Zapper", "zapper_v", 1, "ranges.rad_tooclose"),
        ("Dennis", "junkyard_s", 3, "ranges.rad_tooclose[0]"),
        ("DennisToo", "hoffride_s", 3, "ranges.rad_tooclose"),
    ]
    for namespace, prefix, variants, neighbor in configs:
        for i in range(1, variants + 1) if isinstance(variants, int) else variants:
            symbol = f"cfg_{prefix}{i}__Q2{len(namespace)}{namespace}6Config"
            yield "zWadNME", symbol, [
                field(".health.pts_healthMax", "Table | NextLoad"),
                field("." + neighbor, "Table | NextLoad"),
            ]
    yield "zWadNME", "cfg_frogfish", [
        field(f".health.{member}", "Table | NextLoad")
        for member in ("maxStage1", "maxStage2", "maxStage3", "radBound")
    ]
    yield "zWadNME", "cfg_neptune_default__Q27Neptune6Config", [
        *array(".stageHealth", 3, "Table | NextLoad"),
        field(".tailattack_rad", "Table | NextLoad"),
    ]

def unit_path(unit):
    directory = "Core/x" if unit.startswith("x") else "Game"
    return Path(f"src/SB/{directory}/{unit}.cpp")

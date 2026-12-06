#!/usr/bin/env python3
"""The Codes list: tools/gecko/list-rows.csv + list-codes.txt + list-map.ini ->
src/SB/Core/pc/gecko/list.inc (docs/CODES.md, "The list").

    python tools/gecko/list.py           write list.inc, after the checks
    python tools/gecko/list.py --check   the checks only; fails if list.inc is stale

The checks: every id once, with exactly one route; every setting a row ticks is in
iConfigTable.cpp with a value its domain admits; every game cheat and Extras item a row
ticks is in iCheats.cpp; short labels within 18 characters; every engine row has code
text, and a value row has X digits for its value; every "<id> list" block belongs to a
row that runs it.
"""
import csv
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
PC = os.path.join(ROOT, "src", "SB", "Core", "pc")
OUT = os.path.join(PC, "gecko", "list.inc")

ROUTES = ["setting", "planned-setting", "engine", "engine+", "planned", "not-needed", "co-op"]
RELEASES = {"0.9.9": "ICODE_RELEASE_099", "1.0.0": "ICODE_RELEASE_100", "later": "ICODE_RELEASE_LATER",
            "none": "ICODE_RELEASE_NONE"}
SOURCES = {"wiki AR": "ICODE_SOURCE_WIKI_AR", "wiki Gecko": "ICODE_SOURCE_WIKI_GECKO", "kit": "ICODE_SOURCE_KIT"}
MAX_SHORT = 18

errors = []


def fail(msg):
    errors.append(msg)


def read_rows():
    with open(os.path.join(HERE, "list-rows.csv"), encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))


def read_codes():
    """{name: (format, [lines])}; name is "WA-01" or "WA-63 list"."""
    codes = {}
    cur = None
    with open(os.path.join(HERE, "list-codes.txt"), encoding="utf-8") as f:
        for n, ln in enumerate(f, 1):
            ln = ln.strip()
            if not ln or ln.startswith("#"):
                continue
            m = re.match(r"^\[([A-Z]{2}-\d\d(?: list)?)\] (AR|Gecko)$", ln)
            if m:
                cur = m.group(1)
                if cur in codes:
                    fail("list-codes.txt:%d: %s twice" % (n, cur))
                codes[cur] = (m.group(2), [])
                continue
            if cur is None or not re.match(r"^[0-9A-FX]{8} [0-9A-FX]{8}$", ln):
                fail("list-codes.txt:%d: not a code line: %r" % (n, ln))
                continue
            codes[cur][1].append(ln)
    return codes


def read_map():
    """{id: {key: [values]}} in file order."""
    out = {}
    cur = None
    with open(os.path.join(HERE, "list-map.ini"), encoding="utf-8") as f:
        for n, ln in enumerate(f, 1):
            s = ln.strip()
            if not s or s.startswith(";"):
                continue
            m = re.match(r"^\[([A-Z]{2}-\d\d)\]$", s)
            if m:
                cur = m.group(1)
                if cur in out:
                    fail("list-map.ini:%d: [%s] twice" % (n, cur))
                out[cur] = {}
                continue
            m = re.match(r"^(\w+)\s*=\s*(.*)$", s)
            if cur is None or not m:
                fail("list-map.ini:%d: %r" % (n, s))
                continue
            out[cur].setdefault(m.group(1), []).append(m.group(2))
    return out


def read_config_table():
    """{"section.key": (default, kind, choices, min, max)} from iConfigTable.cpp."""
    text = open(os.path.join(PC, "iConfigTable.cpp"), encoding="utf-8").read()
    table = {}
    # { "section", "name", "default" | MACRO, "comment" "comment"..., KIND, choices, min, max
    for m in re.finditer(r'\{\s*"(\w+)",\s*"(\w+)",\s*("([^"]*)"|\w+),(.*?)(ICONFIG_\w+),\s*'
                         r'(NULL|"[^"]*"),\s*([-\w.]+),\s*([-\w.]+)', text, re.S):
        default = m.group(4) if m.group(4) is not None else m.group(3)
        choices = None if m.group(7) == "NULL" else m.group(7).strip('"').split("|")

        def num(s):
            try:
                return float(s.rstrip("f"))
            except ValueError:
                return None
        table["%s.%s" % (m.group(1), m.group(2))] = (default, m.group(6), choices, num(m.group(8)),
                                                     num(m.group(9)))
    return table


def read_cheat_words():
    text = open(os.path.join(PC, "iCheats.cpp"), encoding="utf-8").read()
    codes_part = text.split("kCodes[] = {", 1)[1].split("};", 1)[0]
    extras_part = text.split("kExtras[] = {", 1)[1].split("};", 1)[0]
    codes = set(re.findall(r'\{\s*"(\w+)",', codes_part))
    extras = set(re.findall(r'\{\s*\d+,\s*\d+,\s*"(\w+)"', extras_part))
    return codes, extras


def valid_value(table, key, value):
    row = table.get(key)
    if row is None:
        return "%s is not in iConfigTable.cpp" % key
    default, kind, choices, lo, hi = row
    if kind == "ICONFIG_BOOL":
        return None if value in ("on", "off") else "%s is on/off, not %r" % (key, value)
    if kind == "ICONFIG_ENUM":
        return None if choices and value in choices else "%s is %s, not %r" % (key, "|".join(choices or []), value)
    if kind == "ICONFIG_INT":
        if choices and value in choices:
            return None
        try:
            v = int(value)
        except ValueError:
            return "%s is a number, not %r" % (key, value)
        if lo is not None and hi is not None and lo != hi and not (lo <= v <= hi):
            return "%s is %g to %g, not %d" % (key, lo, hi, v)
        return None
    return "%s is a %s: the list ticks only on/off, choices and numbers" % (key, kind)


def c_str(s):
    if s is None:
        return "NULL"
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def x_runs(lines):
    """Lengths of the runs of X digits in a code's text."""
    runs = []
    for ln in lines:
        for word in ln.split():
            runs += [len(r) for r in re.findall(r"X+", word)]
    return runs


def main():
    check_only = "--check" in sys.argv[1:]
    rows = read_rows()
    codes = read_codes()
    mapping = read_map()
    table = read_config_table()
    cheat_codes, cheat_extras = read_cheat_words()

    if len(table) < 100:
        fail("read only %d settings from iConfigTable.cpp: the table's layout changed?" % len(table))

    seen = set()
    entries = []
    counts = {r: 0 for r in ROUTES}
    not_yet = []
    used_lists = set()
    for r in rows:
        rid = r["id"]
        if rid in seen:
            fail("%s twice in list-rows.csv" % rid)
        seen.add(rid)
        m = mapping.get(rid, {})

        def one(key, default=None):
            v = m.get(key)
            if v is None:
                return default
            if len(v) > 1:
                fail("%s: %s given %d times" % (rid, key, len(v)))
            return v[0]

        route = one("route", r["route"])
        if route not in ROUTES:
            fail("%s: route %r is not one of %s" % (rid, route, ", ".join(ROUTES)))
            continue
        counts[route] += 1
        release = one("release", r["release"])
        if release not in RELEASES:
            fail("%s: release %r" % (rid, release))
            continue
        if r["source"] not in SOURCES:
            fail("%s: source %r" % (rid, r["source"]))
            continue

        name = one("name", r["name"])
        short = one("short", r["short_label"])
        desc = one("desc", r["description"])
        if len(short) > MAX_SHORT or "{" in short:
            fail("%s: short label %r: at most %d characters, no button names" % (rid, short, MAX_SHORT))

        sets = []
        for s in m.get("set", []):
            key, _, value = s.partition(" ")
            why = valid_value(table, key, value.strip())
            if why:
                fail("%s: set: %s" % (rid, why))
            sets.append("%s=%s" % (key, value.strip()))
        offs = []
        for s in m.get("off", []):
            key, _, value = s.partition(" ")
            why = valid_value(table, key, value.strip())
            if why:
                fail("%s: off: %s" % (rid, why))
            if not any(x.startswith(key + "=") for x in sets):
                fail("%s: off %s with no set line for it" % (rid, key))
            offs.append("%s=%s" % (key, value.strip()))
        # Unticking puts back the off lines and every set key that is not at its default;
        # a row whose set lines are all defaults would untick to nothing.
        if sets and not offs and all(s.split("=", 1)[0] in table and
                                     table[s.split("=", 1)[0]][0] == s.split("=", 1)[1] for s in sets):
            fail("%s: every set line is the default: give an off line" % rid)
        games = []
        for g in m.get("game", []):
            kind, _, word = g.partition(":")
            if kind == "code" and word in cheat_codes or kind == "extra" and word in cheat_extras:
                games.append(g)
            else:
                fail("%s: game %r is not in iCheats.cpp" % (rid, g))
        valueset = one("valueset", "")
        if valueset and (valueset not in table or table[valueset][1] != "ICONFIG_INT"):
            fail("%s: valueset %s is not a number setting" % (rid, valueset))
        place = one("place", "")
        why = one("why", "")

        if route in ("setting", "planned-setting"):
            if route == "setting" and not (sets or games or place):
                fail("%s: a setting row needs set, game or place" % rid)
            if route == "planned-setting" and not (sets or games):
                not_yet.append(rid)
        elif sets or games or valueset:
            fail("%s: route %s has no setting to tick" % (rid, route))

        if rid not in codes:
            fail("%s: no code text in list-codes.txt" % rid)
            continue
        fmt, pattern = codes[rid]
        run = None
        vdef = vmin = vmax = 0
        vlabel = ""
        if one("list", "") == "yes":
            if rid + " list" not in codes:
                fail("%s: list = yes but no [%s list] block" % (rid, rid))
                continue
            used_lists.add(rid + " list")
            lfmt, run = codes[rid + " list"]
            if lfmt != fmt:
                fail("%s: the list version's format differs" % rid)
        elif route in ("engine", "engine+"):
            run = pattern
        value = one("value", "")
        if value:
            parts = value.split(None, 3)
            try:
                vdef, vmin, vmax = int(parts[0]), int(parts[1]), int(parts[2])
                vlabel = parts[3]
            except (ValueError, IndexError):
                fail("%s: value = <default> <min> <max> <label>, not %r" % (rid, value))
            runs = x_runs(run or [])
            if not runs or len(set(runs)) != 1:
                fail("%s: a value row's code needs X runs of one width (has %s)" % (rid, runs))
            elif not (vmin <= vdef <= vmax and vmax < 16 ** runs[0]):
                fail("%s: value %d (%d to %d) does not fit %d digits" % (rid, vdef, vmin, vmax, runs[0]))
        elif run and x_runs(run):
            fail("%s: the code it runs has X digits but no value line" % rid)
        if route in ("engine", "engine+") and not run:
            fail("%s: engine row with nothing to run" % rid)

        entries.append(dict(id=rid, name=name, short=short, desc=desc, source=SOURCES[r["source"]],
                            route=route, release=RELEASES[release], place=place, set="\n".join(sets),
                            off="\n".join(offs), game="\n".join(games), valueset=valueset,
                            format="IGECKO_FORMAT_AR" if fmt == "AR" else "IGECKO_FORMAT_GECKO",
                            pattern="\n".join(pattern), run=None if run is None else "\n".join(run),
                            vdef=vdef, vmin=vmin, vmax=vmax, vlabel=vlabel,
                            save=r["save"] == "yes", why=why, twins=r["duplicates"]))

    for k in mapping:
        if k not in seen:
            fail("list-map.ini: [%s] is not a row" % k)
    for k in codes:
        if k.endswith(" list") and k not in used_lists:
            fail("list-codes.txt: [%s] is run by no row" % k)
        if not k.endswith(" list") and k not in seen:
            fail("list-codes.txt: [%s] is not a row" % k)
    if len(entries) != 158:
        fail("%d rows, not 158" % len(entries))

    if errors:
        for e in errors:
            print("list.py: " + e, file=sys.stderr)
        return 1

    lines = ["// Generated by tools/gecko/list.py from tools/gecko/list-rows.csv, list-codes.txt and",
             "// list-map.ini. Do not edit: change those and run it again (docs/CODES.md).",
             "// %d rows: %s." % (len(entries), ", ".join("%s %d" % (k, v) for k, v in counts.items())),
             "", "static const iCodeListEntry kCodeList[] = {"]
    route_enum = {"setting": "ICODE_ROUTE_SETTING", "planned-setting": "ICODE_ROUTE_PLANNED_SETTING",
                  "engine": "ICODE_ROUTE_ENGINE", "engine+": "ICODE_ROUTE_ENGINE_PLUS",
                  "planned": "ICODE_ROUTE_PLANNED", "not-needed": "ICODE_ROUTE_NOT_NEEDED",
                  "co-op": "ICODE_ROUTE_COOP"}
    for e in entries:
        lines.append("    { %s, %s, %s,\n      %s,\n      %s, %s, %s, %s,\n      %s, %s, %s, %s,\n"
                     "      %s,\n      %s,\n      %s,\n      %d, %d, %d, %s, %s, %s, %s }," % (
                         c_str(e["id"]), c_str(e["name"]), c_str(e["short"]), c_str(e["desc"]),
                         e["source"], route_enum[e["route"]], e["release"], c_str(e["place"]),
                         c_str(e["set"]), c_str(e["off"]), c_str(e["game"]), c_str(e["valueset"]),
                         e["format"], c_str(e["pattern"]), c_str(e["run"]),
                         e["vdef"], e["vmin"], e["vmax"], c_str(e["vlabel"]),
                         "true" if e["save"] else "false", c_str(e["why"]), c_str(e["twins"])))
    lines.append("};")
    text = "\n".join(lines) + "\n"

    old = open(OUT, encoding="utf-8").read() if os.path.exists(OUT) else None
    if check_only:
        if old != text:
            print("list.py: %s is stale: run tools/gecko/list.py" % OUT, file=sys.stderr)
            return 1
    elif old != text:
        os.makedirs(os.path.dirname(OUT), exist_ok=True)
        with open(OUT, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    print("list.py: %d rows (%s)" % (len(entries), ", ".join("%s %d" % (k, v) for k, v in counts.items())))
    if not_yet:
        print("list.py: planned settings not in this build yet (greyed): " + ", ".join(not_yet))
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""Checks recomplauncher.json, the file RecompLauncher reads from each desktop download.

    python -I tools/recomplauncher/validate.py recomplauncher.json --table src/SB/Core/pc/iConfigTable.cpp
                                              [--schema recomplauncher.schema.json] [--self-test]

Three checks, and a fourth when the launcher's schema is given:
  settings  every INI key the settings write is in the port's settings table, every value is one
            the table allows, and every default is the table's;
  guide     the launcher guide's rules the schema cannot express (paths only under {install} or
            {data}, no unknown {input:...}, actions open declared folders, Easy Setup has start
            and a required game input);
  port      what the port relies on: the env names the same files the config, saves and mods
            entries name (the launcher backs up and opens those); no setting writes to [assets]
            (iRecompLauncher.cpp tells the launcher's first config.ini from the game's by that);
            the name is "TSSM Dehydrated"; the program list covers the three desktop downloads;
  schema    against the launcher's JSON schema (Draft 7) with the jsonschema package. The schema
            is the launcher's and is not in this repository: without --schema, a missing file
            or no jsonschema module this check is SKIPPED, and the others still decide.

--self-test also checks a deliberately broken copy and fails unless every check catches it.
Exit 0 when every check that ran passed. ctest runs it (tssm_recomplauncher_check).
"""
import argparse
import copy
import json
import os
import re
import sys


# The consoles' builds of the table (the 3DS's and the Switch's branches, Android) have
# defaults of their own in #ifdef blocks; recomplauncher.json is for the desktop downloads,
# so those blocks are read as a desktop build reads them. Any other condition is left as it
# is (every branch kept, as before).
CONSOLES = ("__3DS__", "__SWITCH__", "__ANDROID__")


def desktop_text(text):
    def evaluate(cond):
        names = re.findall(r"defined\s*\(\s*(\w+)\s*\)", cond)
        rest = re.sub(r"defined\s*\(\s*\w+\s*\)", "", cond)
        if not names or any(n not in CONSOLES for n in names) or re.sub(r"[\s()|&!]", "", rest):
            return None
        expr = re.sub(r"defined\s*\(\s*\w+\s*\)", " False ", cond)
        expr = expr.replace("||", " or ").replace("&&", " and ").replace("!", " not ")
        return bool(eval(expr, {"__builtins__": {}}, {}))

    out = []
    stack = []  # per open conditional: [evaluated, a branch taken, this branch read]
    for line in text.splitlines(keepends=True):
        m = re.match(r"\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)", line)
        if m:
            kind, cond = m.group(1), m.group(2).strip()
            if kind in ("ifdef", "ifndef"):
                cond = ("!" if kind == "ifndef" else "") + "defined(%s)" % cond
                kind = "if"
            if kind == "if":
                v = evaluate(cond)
                stack.append([v is not None, bool(v), bool(v) if v is not None else True])
            elif kind == "elif" and stack:
                top = stack[-1]
                if top[0]:
                    v = evaluate(cond)
                    if v is None:
                        top[0] = False
                        top[2] = True
                    else:
                        top[2] = (not top[1]) and v
                        top[1] = top[1] or v
            elif kind == "else" and stack:
                top = stack[-1]
                if top[0]:
                    top[2] = not top[1]
            elif kind == "endif" and stack:
                stack.pop()
            out.append("\n")
            continue
        out.append(line if all(t[2] for t in stack) else "\n")
    return "".join(out)


def read_table(path):
    table = {}
    text = desktop_text(open(path, encoding="utf-8").read())
    pattern = (r'\{ "(\w+)", "(\w+)", ("[^"]*"|TSSM_EXTRAS_DEFAULT),(.*?)ICONFIG_(\w+),\s*'
               r'(NULL|"[^"]*"),\s*([-0-9.f]+|kNone),\s*([-0-9.f]+|kNone)\s*\}')
    for m in re.finditer(pattern, text, re.S):
        section, name, default, _, kind, words, lo, hi = m.groups()
        default = "xbox" if default == "TSSM_EXTRAS_DEFAULT" else default.strip('"')
        words = [] if words == "NULL" else words.strip('"').split("|")

        def num(s):
            return None if s == "kNone" else float(s.rstrip("f"))

        table["%s/%s" % (section, name)] = (default, kind, words, num(lo), num(hi))
    return table


def allowed(table, key, value):
    default, kind, words, lo, hi = table[key]
    if value in words:
        return True
    if kind == "BOOL":
        return value in ("on", "off", "true", "false", "yes", "no", "1", "0")
    if kind in ("INT", "FLOAT"):
        try:
            v = float(value)
        except ValueError:
            return False
        return ((lo is None or v >= lo) and (hi is None or v <= hi) and
                (kind == "FLOAT" or v == int(v)))
    return kind != "ENUM"


def check_settings(manifest, table, say):
    problems = 0
    for s in manifest.get("settings", []):
        keys = {}
        for c in s.get("choices", []):
            for k, v in c.get("set", {}).items():
                keys.setdefault(k, []).append(v)
        if "slider" in s:
            keys.setdefault(s["slider"]["key"], [])
        for k in s.get("defaults", {}):
            keys.setdefault(k, [])
        for k, values in keys.items():
            if k not in table:
                say("  KEY NOT IN TABLE: %s %s" % (s["id"], k))
                problems += 1
                continue
            bad = [v for v in values if not allowed(table, k, v)]
            if bad:
                say("  VALUE NOT ALLOWED: %s %s %s" % (s["id"], k, bad))
                problems += 1
            d = s.get("defaults", {}).get(k)
            if d is not None and d != table[k][0]:
                say("  DEFAULT DIFFERS: %s %s file %s, table %s" % (s["id"], k, d, table[k][0]))
                problems += 1
        if "slider" in s:
            sl = s["slider"]
            if sl["key"] in table:
                _, _, _, lo, hi = table[sl["key"]]
                if lo is not None and (sl["min"] < lo or sl["max"] > hi):
                    say("  SLIDER OUT OF RANGE: %s" % s["id"])
                    problems += 1
    return problems


def check_guide(manifest, say):
    rules = 0
    paths = list(manifest.get("saves", []))
    for c in manifest.get("config", []):
        paths += [f["path"] for f in c["file"]]
    for places in manifest.get("folders", {}).values():
        paths += [f["path"] for f in places]
    for p in paths:
        if not (p.startswith("{data}") or p.startswith("{install}")) or ".." in p:
            say("  PATH OUTSIDE {install}/{data}: %s" % p)
            rules += 1
    ids = {i["id"] for i in manifest.get("inputs", [])}
    start = manifest.get("start", {})
    for v in list(start.get("env", {}).values()) + start.get("args", []):
        for ref in re.findall(r"\{input:([^}]+)\}", v):
            if ref not in ids:
                say("  UNKNOWN INPUT: %s" % ref)
                rules += 1
    config_ids = {c.get("id", "main") for c in manifest.get("config", [])} | {"args"}
    for s in manifest.get("settings", []):
        if s.get("in", "main") not in config_ids:
            say("  SETTING NAMES NO CONFIG: %s" % s["id"])
            rules += 1
    folders = set(manifest.get("folders", {}))
    for a in manifest.get("actions", []):
        if "open" in a and a["open"] not in folders:
            say("  ACTION OPENS UNKNOWN FOLDER: %s" % a["id"])
            rules += 1
    game_inputs = [i for i in manifest.get("inputs", [])
                   if i.get("role", "game") in ("game", "disc") and not i.get("optional")]
    if not (start and game_inputs):
        say("  NO EASY SETUP: needs start and a required game/disc input")
        rules += 1
    return rules


def check_port(manifest, say):
    rules = 0
    env = manifest.get("start", {}).get("env", {})

    def first(entries):
        return entries[0]["path"] if entries else None

    pairs = [
        ("TSSM_CONFIG", first(manifest.get("config", [{}])[0].get("file", []))),
        ("TSSM_SAVE_DIR", first(manifest.get("folders", {}).get("saves", []))),
        ("TSSM_MODS_DIR", first(manifest.get("folders", {}).get("mods", []))),
    ]
    for var, path in pairs:
        if env.get(var) is None or env.get(var) != path:
            say("  %s IS %r, BUT THE FILE'S OWN ENTRY IS %r" % (var, env.get(var), path))
            rules += 1
    if env.get("TSSM_SAVE_DIR") not in manifest.get("saves", []):
        say("  THE SAVE FOLDER IS NOT IN saves (BACKUPS)")
        rules += 1
    for s in manifest.get("settings", []):
        keys = [k for c in s.get("choices", []) for k in c.get("set", {})]
        keys += list(s.get("defaults", {}))
        if "slider" in s:
            keys.append(s["slider"]["key"])
        for k in keys:
            if k.lower().startswith("assets/"):
                say("  SETTING WRITES [assets]: %s %s" % (s["id"], k))
                rules += 1
    if manifest.get("name") != "TSSM Dehydrated":
        say("  NAME IS %r, NOT 'TSSM Dehydrated'" % manifest.get("name"))
        rules += 1
    program = manifest.get("start", {}).get("program", [])
    for p in ("tssm.exe", "TSSM Dehydrated.app", "tssm"):
        if p not in program:
            say("  PROGRAM LIST LACKS %s" % p)
            rules += 1
    return rules


def check_schema(manifest, schema_path, say):
    """Returns None when skipped, else the number of errors."""
    if not schema_path:
        say("schema check: SKIPPED (no --schema given; the schema is the launcher's)")
        return None
    if not os.path.isfile(schema_path):
        say("schema check: SKIPPED (%s is not here)" % schema_path)
        return None
    try:
        import jsonschema
    except ImportError:
        say("schema check: SKIPPED (this Python has no jsonschema module)")
        return None
    schema = json.load(open(schema_path, encoding="utf-8"))
    cls = jsonschema.validators.validator_for(schema)
    cls.check_schema(schema)
    errors = sorted(cls(schema).iter_errors(manifest), key=lambda e: list(e.path))
    for e in errors:
        say("  SCHEMA ERROR at %s: %s" % ("/".join(str(p) for p in e.path), e.message))
    return len(errors)


def run(manifest, table, schema_path, say):
    results = {}
    results["settings"] = check_settings(manifest, table, say)
    results["guide"] = check_guide(manifest, say)
    results["port"] = check_port(manifest, say)
    results["schema"] = check_schema(manifest, schema_path, say)
    for name, n in results.items():
        if n is not None:
            say("%s check: %s" % (name, "PASS" if n == 0 else "FAIL (%d)" % n))
    return results


def broken(manifest):
    b = copy.deepcopy(manifest)
    b["inputs"][0]["formats"][0]["type"] = "directory"       # schema
    b["settings"][0]["choices"][0]["set"] = {"video/modes": "borderless"}  # settings
    b["saves"].append("{appdata}/tssm/saves")                 # guide
    b["start"]["env"]["TSSM_SAVE_DIR"] = "{data}/save"        # port
    return b


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("manifest")
    ap.add_argument("--table", required=True, help="src/SB/Core/pc/iConfigTable.cpp")
    ap.add_argument("--schema", help="the launcher's recomplauncher.schema.json (optional)")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()

    manifest = json.load(open(args.manifest, encoding="utf-8"))
    table = read_table(args.table)
    print("settings table entries read: %d" % len(table))
    if len(table) < 100:
        print("FAIL: the settings table was not read (its layout changed?)")
        return 1

    results = run(manifest, table, args.schema, print)
    ok = all(n in (None, 0) for n in results.values())

    if args.self_test:
        print("self-test: a deliberately broken copy must fail every check that runs")
        bad = run(broken(manifest), table, args.schema, lambda s: None)
        missed = [name for name, n in bad.items() if n == 0]
        for name, n in bad.items():
            print("  broken copy, %s check: %s" % (name, "skipped" if n is None else
                                                    "caught (%d)" % n if n else "MISSED"))
        if missed:
            print("self-test: FAIL, not caught by %s" % ", ".join(missed))
            ok = False
        else:
            print("self-test: PASS")

    print("result:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())

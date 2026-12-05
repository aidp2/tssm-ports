"""Script release codes with Xbox and GameCube game files on Windows."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys

from roots import ROOT

sys.path.insert(0, str(ROOT / "tools"))
import regress

CASES = {
    "WA-52-release": ("PT03", "Popper::Config::cfg_popper_v1.ranges.rad_tooclose", "0"),
    "WA-53-release": ("PT03", "TreasureChestsPerLevel[0].total", "2"),
    "WA-61-release": ("TR01", "sCustomLevelScales[0].scaling", "0"),
    "WA-63-release": ("PT03", "Fogger::Config::cfg_fogger_v2.health.pts_healthMax", "1"),
    "WA-64-release": ("PT03", "NME::DamageTable::dmg_table[5][1]", "7"),
    "WA-61-release@BB01": ("BB01", "sCustomLevelScales[0].scaling", "0"),
    "WA-62": ("TR01", None, None),
}

def fixtures():
    file = ROOT / "src/SB/Core/pc/gecko/atlas_data_test.inc"
    text = file.read_text(encoding="utf-8")
    rows = re.findall(r'\{ "([^"]+)", IGECKO_FORMAT_(AR|GECKO), [A-Z_]+,\s*(.*?)\s*\},',
                      text, re.DOTALL)
    return {ident: (section, "\n".join(re.findall(r'"([^"]+)\\n"', lines)) + "\n")
            for ident, section, lines in rows}

def fixture_ini(ident, section, text):
    name = "ActionReplay" if section == "AR" else "Gecko"
    return f"[{name}]\n${ident}\n{text}[{name}_Enabled]\n${ident}\n"

def run(exe, assets, folder, scene, rate=60, code=None, capture=False, off=True):
    for sub in ("save", "mods-none", "frames"):
        (folder / sub).mkdir(parents=True, exist_ok=True)
    (folder / "config.ini").write_text(
        "[video]\naspect = 4:3\nwidth = 640\nheight = 480\nbackend = d3d9\n"
        f"mode = windowed\nframerate = {rate}\nvsync = off\n"
        f"[game]\nintro_movies = off\nboot = {scene}\n[extras]\nframe_lock = xbox\n",
        encoding="ascii",
    )
    env = {key: value for key, value in os.environ.items() if not key.upper().startswith("TSSM_")}
    env.update({
        "TSSM_ASSETS": str(assets),
        "TSSM_CONFIG": str(folder / "config.ini"),
        "TSSM_SAVE_DIR": str(folder / "save"),
        "TSSM_MODS_DIR": str(folder / "mods-none"),
        "TSSM_LOG": str(folder / "tssm.log"),
        "TSSM_CAPTURE_DIR": str(folder / "frames"),
        "TSSM_EXIT_AFTER": "230" if capture else "185",
        "TSSM_INPUT": "9000:start",
        "SDL_AUDIO_DRIVER": "dummy",
    })
    if capture:
        env.update(TSSM_CAPTURE_FRAMES="100,160,220",
                   TSSM_TEST_PLACE="80:-39.3:21.5:-337.1:90", TSSM_TEST_HOLD="81-230")
    if code:
        path = folder / "codes.ini"
        path.write_text(code, encoding="ascii")
        env.update(TSSM_TEST_CODES=str(path), TSSM_TEST_CODELOG="30")
        if off:
            env["TSSM_TEST_CODE_OFF_FRAME"] = "90"
    if code and not off:
        env.update(TSSM_TEST_CHEATLOG="1", TSSM_INPUT=f"240:y/{rate * 5},9000:start",
                   TSSM_EXIT_AFTER=str(240 + rate * 5 + 8))

    stdout = folder / "stdout.txt"
    with stdout.open("wb") as stream:
        proc = subprocess.run([str(exe)], env=env, cwd=folder, stdout=stream,
                              stderr=subprocess.STDOUT, timeout=90)
    if proc.returncode:
        raise RuntimeError(f"{folder}: game exit {proc.returncode}")
    return (folder / "tssm.log").read_text(errors="replace")

def hashes(folder):
    return {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted((folder / "frames").glob("*.png"))}


def pictures_within_tolerance(before, after):
    original = hashes(before)
    engine = hashes(after)
    if len(original) != 3 or original.keys() != engine.keys():
        print(f"capture count: {len(original)} baseline, {len(engine)} engine", flush=True)
        return False
    mean_limit, block_limit = regress.TOLERANCE["game"]
    ok = True
    for name in original:
        mean, blocks = regress.compare(before / "frames" / name, after / "frames" / name)
        passed = mean <= mean_limit and blocks <= block_limit
        ok &= passed
        print(f"{name}: {'PASS' if passed else 'FAIL'} mean={mean:.5f} "
              f"blocks={blocks:.5f} identical={original[name] == engine[name]}", flush=True)
    return ok

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--xbox", type=Path, required=True)
    parser.add_argument("--gc", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--skip-codes", action="store_true")
    parser.add_argument("--skip-cadence", action="store_true")
    parser.add_argument("--score-pictures", action="store_true",
                        help="score picture pairs already captured under --out")
    args = parser.parse_args()
    args.out = args.out.resolve()
    cases = fixtures()
    failures = 0
    for label, assets in (("xbox", args.xbox), ("gc", args.gc)):
        base = args.out / label
        if not args.skip_codes and not args.score_pictures:
            for case, (scene, field, expected) in CASES.items():
                ident = case.split("@", 1)[0]
                section, text = cases[ident]
                report = run(args.exe, assets, base / case, scene, code=fixture_ini(ident, section, text))
                if field:
                    transition = re.search(rf"frame 0 {ident} line \d+ \[\d+\].*"
                                           rf"{re.escape(field)} [0-9A-F]+ -> {expected}(?:,|\r?\n)",
                                           report)
                    restored = f"restore {field} = " in report
                    # Some default fields already hold the selected value.
                    ok = bool(transition) and restored
                    detail = f"change={bool(transition)} restore={restored}"
                else:
                    ok = f"{ident} status 3" in report and "end-marker row is protected" in report
                    detail = "end marker refused"
                print(f"{label} {case}: {'PASS' if ok else 'FAIL'} {detail}", flush=True)
                failures += not ok

            for rate in (() if args.skip_cadence else (30, 60, 120)):
                section, text = cases["WA-29"]
                report = run(args.exe, assets, base / f"cadence-{rate}", "PT03", rate,
                             code=fixture_ini("WA-29", section, text), off=False)
                values = {int(frame): int(points) for frame, points in
                          re.findall(r"tssm: test: frame (\d+): points (\d+)", report)}
                start = values.get(237)
                end = values.get(240 + rate * 5 + 3)
                delta = None if start is None or end is None else end - start
                ok = delta is not None and abs(delta - 600) <= 2
                print(f"{label} {rate} fps: {'PASS' if ok else 'FAIL'} points delta={delta}", flush=True)
                failures += not ok

        if args.baseline or args.score_pictures:
            pictures = base / "pictures"
            before = pictures / "base"
            after = pictures / "engine"
            if not args.score_pictures:
                run(args.baseline, assets, before, "PT03", capture=True)
                run(args.exe, assets, after, "PT03", capture=True)
            print(f"{label} default pictures", flush=True)
            ok = pictures_within_tolerance(before, after)
            failures += not ok

    raise SystemExit(bool(failures))

if __name__ == "__main__":
    main()

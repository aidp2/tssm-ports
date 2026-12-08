"""modkit_text_check: `tools/modkit.py extract` writes a TEXT asset's letters as
the letters they are (docs/MODDING.md).

    python -I modkit_text_check.py <modkit.py> <scratch folder> [<Xbox asset folder>]

The game stores every character above ASCII as two bytes, 7 bits of its code in
each (the discs store the copyright sign as 81 A9). modkit has to write such a
pair as the one letter it stands for, so that a .txt a translator edits shows
real letters and the port's .txt reader turns them back into the same pair
(tssm_modtest checks that half over every TEXT of the disc).

With an asset folder: font_US.hip's legal text is extracted with modkit's own
command line and has to start with the copyright sign, and no TEXT asset of the
disc may come out with a C1 control character (what the older modkit wrote for
the first byte of each pair).

It also writes every TEXT asset of the disc the way `extract` writes it, to
<scratch folder>/all/<package path, '/' as '~'>/<asset id>.txt, and a file
named `done` when all are written. tssm_modtest (run after this one) reads
those files back with the port's reader, so the round trip it checks is
modkit's own output, not a copy of it.
"""

import importlib.util
import os
import shutil
import struct
import subprocess
import sys

failures = 0


def check(cond, what):
    global failures
    if not cond:
        failures += 1
        print("FAIL", what)


def text_asset(raw):
    return struct.pack("<I", len(raw)) + raw + b"\0" * (4 - len(raw) % 4)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    modkit_path, scratch = sys.argv[1], sys.argv[2]
    assets = sys.argv[3] if len(sys.argv) > 3 else ""
    spec = importlib.util.spec_from_file_location("modkit", modkit_path)
    modkit = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(modkit)

    cases = [
        (b"Load Game", "Load Game"),
        (b"\x81\xa9 2004 THQ", "© 2004 THQ"),
        (b"D\x81\xe9j\x81\xe0", "Déjà"),
        (b"Bikini\x81\x99", "Bikini™"),
        (b"\x81\x29", "©"),  # the second byte's top bit is not read
        (b"\x81\x81", "\x81\x81"),  # no Windows-1252 letter: the pair as it is
    ]
    for raw, want in cases:
        got = modkit.text_of(text_asset(raw))
        check(got == want, "text_of(%r) = %r, not %r" % (raw, got, want))
    got = modkit.text_of(struct.pack(">I", 2) + b"\x81\xae\0\0", gamecube=True)
    check(got == "®", "GameCube text_of = %r" % got)

    if assets and os.path.isfile(os.path.join(assets, "font_US.hip")):
        os.makedirs(scratch, exist_ok=True)
        every = os.path.join(scratch, "all")
        if os.path.isdir(every):
            shutil.rmtree(every)
        out = os.path.join(scratch, "legal.txt")
        if os.path.exists(out):
            os.remove(out)
        r = subprocess.run([sys.executable, "-I", modkit_path, "extract",
                            os.path.join(assets, "font_US.hip"), "8C4268D8", out],
                           capture_output=True, text=True)
        check(r.returncode == 0, "modkit extract: %s %s" % (r.stdout, r.stderr))
        if os.path.exists(out):
            with open(out, encoding="utf-8") as f:
                legal = f.read()
            check(legal.startswith("© 2004 THQ Inc."), "legal text: %r" % legal[:40])

        texts = 0
        for path in modkit.packages(assets):
            try:
                b, found, _ = modkit.read_package(path)
            except ValueError:
                continue
            folder = os.path.join(every, os.path.relpath(path, assets).replace(os.sep, "/")
                                  .replace("/", "~"))
            os.makedirs(folder, exist_ok=True)
            for a in found:
                if a.type != "TEXT":
                    continue
                texts += 1
                t = modkit.text_of(modkit.asset_bytes(b, a))
                bad = [c for c in t if 0x80 <= ord(c) < 0xA0]
                check(not bad, "%s %08X %s: %r" % (os.path.basename(path), a.id, a.name, bad[:3]))
                # As cmd_extract writes it.
                with open(os.path.join(folder, "%08X.txt" % a.id), "w", encoding="utf-8",
                          newline="") as f:
                    f.write(t)
        check(texts > 1000, "%d TEXT assets" % texts)
        print("%d TEXT assets read" % texts)
        if texts > 0:
            with open(os.path.join(every, "done"), "w") as f:
                f.write("%d TEXT assets" % texts)

    print("%d failed" % failures)
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()

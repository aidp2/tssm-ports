"""Makes a TSSM Dehydrated Windows zip from a release build and the release's texts.

    python -I tools/windows/package.py BIN-DIR TEXTS-DIR OUT-ZIP

BIN-DIR    the release recipe's output (src/SB/Core/pc/README.md, "Building the TSSM Dehydrated
           release"): tssm.exe, the five FFmpeg DLLs, and tssm-update.exe
           for builds with desktop updates enabled.
TEXTS-DIR  the release's texts for this zip: README.txt, LEGAL-NOTICE.md,
           THIRD-PARTY-NOTICES.txt and licenses/*.txt.
OUT-ZIP    TSSM-Dehydrated-<version>-Windows-x64.zip or -Windows-x86.zip (the names from 0.9.9;
           0.9.8 and earlier were -Windows.zip and -Windows-32bit.zip). Another name is refused,
           because the launchers and the release page go by it.

The zip has no folder on top: tssm.exe and recomplauncher.json (from the repository root, read
by RecompLauncher beside the program, docs/RECOMPLAUNCHER.md) at the top, then the texts, then
the co-op guides the Co-op tab names (docs/HOSTING.txt, JOINING.txt, LAN.txt) and Local co-op.bat
(docs/), which the build copies beside tssm.exe (CMake target tssm_guides, not built by
--target tssm), as the earlier zips had them.
A program built with TSSM_DESKTOP_UPDATE_TEST (the updater's test build: a local test server
and the test signing key) is refused, unless TSSM_PACKAGE_UPDATER_TEST=1 asks for a package for
tools/desktop/update_e2e.py; a private signing key among the files is always refused.
Members are in a fixed order with one fixed date (SOURCE_DATE_EPOCH if set, else the date of
the code's last commit), so the same input makes the same zip.
"""
import os
import re
import subprocess
import sys
import time
import zipfile

PROGRAM = ["tssm.exe", "avcodec-63.dll", "avformat-63.dll", "avutil-61.dll",
           "swresample-7.dll", "swscale-10.dll"]
TEXTS = ["README.txt", "LEGAL-NOTICE.md", "THIRD-PARTY-NOTICES.txt"]
GUIDES = ["HOSTING.txt", "JOINING.txt", "LAN.txt", "Local co-op.bat"]
NAME = re.compile(r"^TSSM-Dehydrated-\d+(\.\d+)+-Windows-(x64|x86)\.zip$")
# What only an updater test build holds (CMake TSSM_DESKTOP_UPDATE_TEST): the local test server's
# switches and the test signing key, whose private half is public (src/SB/Core/pc/iUpdateSign.cpp).
TEST_BUILD = [b"TSSM_UPDATE_TEST_SERVER", b"TSSM_UPDATE_TEST_AUTO",
              bytes.fromhex("7051d80849b1f368ee5c3f177d009e4a57fdd916a725021fe93a050753b4f564")]
# The first line of a private signing key file (tools/update-signing/tssm_sign.cpp), in two
# parts so that this file does not hold it.
SECRET = b"TSSM Dehydrated update signing key " + b"(PRIVATE"


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    bin_dir, texts_dir, out = sys.argv[1:4]
    root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))

    if not NAME.match(os.path.basename(out)):
        sys.exit("%s: the name must be TSSM-Dehydrated-<version>-Windows-x64.zip or "
                 "-Windows-x86.zip" % os.path.basename(out))
    have = sorted(os.listdir(bin_dir))
    program = PROGRAM + (["tssm-update.exe"] if "tssm-update.exe" in have else [])
    if have != sorted(program):
        sys.exit("%s holds %r, expected exactly %r" % (bin_dir, have, sorted(program)))
    if "tssm-update.exe" in program:
        # The updater offers a version by the package's name and compares it with the
        # program's own (docs/DESKTOP-UPDATES.md): they must be the same, or every copy
        # would take the same update again at each check.
        version = re.match(r"^TSSM-Dehydrated-(\d+(?:\.\d+)+)-", os.path.basename(out)).group(1)
        stamp = ("TSSM desktop update version " + version).encode()
        with open(os.path.join(bin_dir, "tssm.exe"), "rb") as f:
            data = f.read()
        # Its end, as the bytes before it can belong to the constant before it.
        if not re.search(re.escape(stamp) + b"[\0\n]", data):
            sys.exit("tssm.exe is not version %s, as the name %s says (configure with "
                     "-DTSSM_PC_VERSION=%s)" % (version, os.path.basename(out), version))
    with open(os.path.join(bin_dir, "tssm.exe"), "rb") as f:
        data = f.read()
    if any(t in data for t in TEST_BUILD):
        # TSSM_PACKAGE_UPDATER_TEST=1: for tools/desktop/update_e2e.py alone.
        if os.environ.get("TSSM_PACKAGE_UPDATER_TEST") != "1":
            sys.exit("tssm.exe is an updater test build (TSSM_DESKTOP_UPDATE_TEST), never a release")
        print("note: an updater test build, packaged for update_e2e.py only", file=sys.stderr)
    for t in TEXTS:
        if not os.path.isfile(os.path.join(texts_dir, t)):
            sys.exit("%s has no %s" % (texts_dir, t))
    lic_dir = os.path.join(texts_dir, "licenses")
    licenses = sorted(os.listdir(lic_dir)) if os.path.isdir(lic_dir) else []
    if not licenses:
        sys.exit("%s has no licenses/" % texts_dir)
    manifest = os.path.join(root, "recomplauncher.json")
    if not os.path.isfile(manifest):
        sys.exit("no recomplauncher.json at the repository root")

    for g in GUIDES:
        if not os.path.isfile(os.path.join(root, "docs", g)):
            sys.exit("no docs/%s in the repository" % g)

    stamp = os.environ.get("SOURCE_DATE_EPOCH")
    if not stamp:
        stamp = subprocess.run(["git", "-C", root, "log", "-1", "--format=%ct"],
                               capture_output=True, text=True).stdout.strip()
    if not stamp:
        sys.exit("no git history here; set SOURCE_DATE_EPOCH")
    date = time.gmtime(int(stamp))[:6]

    members = [(n, os.path.join(bin_dir, n)) for n in program]
    if "tssm-update.exe" in program:
        marker = "tssm-update-package"
        members.append((marker, os.path.join(root, "tools", "desktop", marker)))
    members += [(n, os.path.join(texts_dir, n)) for n in TEXTS]
    members += [(n, os.path.join(root, "docs", n)) for n in GUIDES]
    members.append(("recomplauncher.json", manifest))
    members += [("licenses/" + n, os.path.join(lic_dir, n)) for n in licenses]

    for name, path in members:
        with open(path, "rb") as f:
            if SECRET in f.read():
                sys.exit("%s is a private signing key: it never goes in a package" % path)

    if os.path.exists(out):
        os.remove(out)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, path in members:
            zi = zipfile.ZipInfo(name, date)
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = 0o100644 << 16
            zi.create_system = 0
            with open(path, "rb") as f:
                z.writestr(zi, f.read(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    print("%s: %d members" % (out, len(members)))


if __name__ == "__main__":
    main()

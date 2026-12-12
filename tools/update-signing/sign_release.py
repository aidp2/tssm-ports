"""Signs a release's SHA256SUMS, and checks a published one (docs/DESKTOP-UPDATES.md, "Signed
updates"). A signature can never be withdrawn, so signing is the last gate before a release.

    python -I tools/update-signing/sign_release.py check FOLDER
    python -I tools/update-signing/sign_release.py sign TSSM-SIGN KEY-FILE FOLDER
    python -I tools/update-signing/sign_release.py published TSSM-SIGN [TAG] [--api URL]

check: FOLDER holds the release's files as they will be uploaded. Every file SHA256SUMS lists is
there with that sum, and no file (nor anything inside a .zip, .apk or .tar.gz) holds an updater
test build's parts (tools/desktop/check_release_build.py) or a private signing key.
sign: check, then `tssm-sign sign KEY-FILE FOLDER/SHA256SUMS`, which writes SHA256SUMS.sig.
published: after an upload, reads SHA256SUMS and SHA256SUMS.sig back from the GitHub release
(the Latest one, or TAG) and checks them as the updaters do: the signature with the keys built into
tssm-sign, and every listed file's GitHub checksum against its line.

Exits 0 when all is well.
"""
import hashlib
import importlib.util
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_API = "https://api.github.com/repos/aidp2/tssm-ports/releases"
SUMS = "SHA256SUMS"
SIG = "SHA256SUMS.sig"
LINE = re.compile(rb"^([0-9a-fA-F]{64}) [ *]([^\r\n]+)$")


def markers():
    spec = importlib.util.spec_from_file_location(
        "check_release_build", os.path.join(HERE, "..", "desktop", "check_release_build.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    found = dict(module.MARKERS)
    # In two parts, so that this file does not hold it (check_no_keys.py).
    found["a private signing key"] = b"TSSM Dehydrated update signing key " + b"(PRIVATE"
    return found


def read_sums(data):
    """[(sum, name)] in sha256sum's format, or None."""
    if not data or not data.endswith(b"\n"):
        return None
    lines = []
    for raw in data[:-1].split(b"\n"):
        m = LINE.match(raw)
        if not m:
            return None
        lines.append((m.group(1).decode().lower(), m.group(2).decode("utf-8", "replace")))
    return lines


def scan(name, data, marks, problems, depth=0):
    """Every marker in the bytes as they are, and in each member of an archive."""
    for what, marker in marks.items():
        if marker in data:
            problems.append("%s holds %s" % (name, what))
    if depth > 2:
        return
    if data[:4] == b"PK\x03\x04":
        try:
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                for info in z.infolist():
                    if not info.is_dir():
                        scan(name + " > " + info.filename, z.read(info), marks, problems, depth + 1)
        except (zipfile.BadZipFile, OSError, RuntimeError, NotImplementedError) as e:
            problems.append("%s cannot be opened as a zip: %s" % (name, e))
    elif data[:2] == b"\x1f\x8b" or data[257:262] == b"ustar":
        try:
            with tarfile.open(fileobj=io.BytesIO(data)) as t:
                for member in t:
                    if member.isfile():
                        scan(name + " > " + member.name, t.extractfile(member).read(), marks, problems,
                             depth + 1)
        except (tarfile.TarError, OSError, EOFError) as e:
            problems.append("%s cannot be opened as a tar: %s" % (name, e))


def check(folder):
    problems = []
    path = os.path.join(folder, SUMS)
    if not os.path.isfile(path):
        print("%s has no %s" % (folder, SUMS))
        return False
    with open(path, "rb") as f:
        lines = read_sums(f.read())
    if lines is None:
        print("%s is not sha256sum's lines, each ending in a line feed" % path)
        return False
    listed = set()
    for want, name in lines:
        listed.add(name)
        file = os.path.join(folder, name)
        if os.path.basename(name) != name or name in (".", "..") or not os.path.isfile(file):
            problems.append("%s is in %s but not in the folder" % (name, SUMS))
            continue
        h = hashlib.sha256()
        with open(file, "rb") as f:
            for block in iter(lambda: f.read(1 << 20), b""):
                h.update(block)
        if h.hexdigest() != want:
            problems.append("%s does not match its line in %s" % (name, SUMS))
    marks = markers()
    for name in sorted(os.listdir(folder)):
        file = os.path.join(folder, name)
        if name == SIG or not os.path.isfile(file):
            continue
        if name != SUMS and name not in listed:
            print("note: %s is not in %s, so no updater takes it" % (name, SUMS))
        if name.lower().endswith(".dmg"):
            print("note: %s is a disk image, looked at only as it is (no updater takes it)" % name)
        with open(file, "rb") as f:
            scan(name, f.read(), marks, problems)
    for p in problems:
        print("REFUSED: " + p)
    if not problems:
        print("%s: %d files in %s, all there and fit for a release" % (folder, len(lines), SUMS))
    return not problems


def fetch(url, accept=None):
    request = urllib.request.Request(url, headers={"User-Agent": "tssm-release-check"})
    if accept:
        request.add_header("Accept", accept)
    with urllib.request.urlopen(request, timeout=60) as r:
        return r.read()


def published(tssm_sign, tag, api):
    url = api.rstrip("/") + ("/tags/" + tag if tag else "/latest")
    release = json.loads(fetch(url, "application/vnd.github+json"))
    assets = {a["name"]: a for a in release.get("assets", [])}
    print("release %s (%s)" % (release.get("tag_name"), "Latest" if not tag else "tag " + tag))
    if release.get("draft") or release.get("prerelease"):
        print("note: a draft or pre-release; the updaters never offer it")
    for name in (SUMS, SIG):
        if name not in assets:
            print("REFUSED: the release has no %s, so every copy from 0.9.10 on refuses it" % name)
            return False
    work = tempfile.mkdtemp(prefix="tssm-published-")
    try:
        problems = []
        for name in (SUMS, SIG):
            data = fetch(assets[name]["browser_download_url"])
            digest = assets[name].get("digest", "")
            if digest and digest != "sha256:" + hashlib.sha256(data).hexdigest():
                problems.append("%s does not match GitHub's own checksum of it" % name)
            with open(os.path.join(work, name), "wb") as f:
                f.write(data)
        r = subprocess.run([tssm_sign, "verify", os.path.join(work, SUMS)], capture_output=True, text=True)
        print((r.stdout + r.stderr).strip())
        if r.returncode != 0:
            problems.append("the signature is refused: sign SHA256SUMS again and upload both files")
        with open(os.path.join(work, SUMS), "rb") as f:
            lines = read_sums(f.read())
        if lines is None:
            problems.append("%s is not sha256sum's lines" % SUMS)
            lines = []
        for want, name in lines:
            asset = assets.get(name)
            if asset is None:
                problems.append("%s is in %s but not in the release" % (name, SUMS))
            elif asset.get("digest", "sha256:" + want) != "sha256:" + want:
                problems.append("%s on GitHub does not match its line in %s" % (name, SUMS))
        listed = {name for _, name in lines}
        for name in sorted(assets):
            if name.startswith("TSSM-Dehydrated-") and name not in listed:
                print("note: %s is not in %s, so no updater takes it" % (name, SUMS))
        for p in problems:
            print("REFUSED: " + p)
        if not problems:
            print("published release OK: signed, and its %d listed files match" % len(lines))
        return not problems
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    args = sys.argv[1:]
    api = REPO_API
    if "--api" in args:
        i = args.index("--api")
        api = args[i + 1]
        del args[i:i + 2]
    if len(args) == 2 and args[0] == "check":
        return 0 if check(args[1]) else 1
    if len(args) == 4 and args[0] == "sign":
        tssm_sign, key, folder = args[1:]
        if not check(folder):
            print("nothing was signed")
            return 1
        return subprocess.call([tssm_sign, "sign", key, os.path.join(folder, SUMS)])
    if len(args) in (2, 3) and args[0] == "published":
        return 0 if published(args[1], args[2] if len(args) == 3 else None, api) else 1
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(main())

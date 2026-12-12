"""Refuses an update signing key in the repository (src/SB/Core/pc/iUpdateSign.h; the release's
side is docs/DESKTOP-UPDATES.md, "Signed updates", in the desktop source).

    python -I tools/update-signing/check_no_keys.py [--staged] [REPOSITORY]

Looks at every file git tracks, or with --staged at what is about to be committed (the
pre-commit hook in tools/git-hooks), for a private key: a *.tssm-signing-key file, or a file
holding the first line tssm-sign writes into one. Exits 1, naming the files, when it finds one.
"""
import os
import subprocess
import sys

# In two parts, so that this file does not hold it.
SECRET = b"TSSM Dehydrated update signing key " + b"(PRIVATE"
EXTENSION = ".tssm-signing-key"


def git(repo, *args):
    return subprocess.run(["git", "-C", repo] + list(args), capture_output=True, check=True).stdout


def main():
    args = sys.argv[1:]
    staged = "--staged" in args
    rest = [a for a in args if a != "--staged"]
    repo = rest[0] if rest else os.getcwd()
    if staged:
        names = git(repo, "diff", "--cached", "--name-only", "--diff-filter=ACMR", "-z").split(b"\0")
    else:
        names = git(repo, "ls-files", "-z").split(b"\0")
    found = []
    for raw in names:
        if not raw:
            continue
        name = raw.decode("utf-8", "replace")
        if name.lower().endswith(EXTENSION):
            found.append(name)
            continue
        if staged:
            data = git(repo, "show", ":" + name)
        else:
            path = os.path.join(repo, name)
            if not os.path.isfile(path) or os.path.islink(path):
                continue
            with open(path, "rb") as f:
                data = f.read()
        if SECRET in data:
            found.append(name)
    if found:
        print("A private update signing key must never be committed. Remove it from %s:" %
              ("the commit" if staged else "the repository"))
        for name in found:
            print("  " + name)
        return 1
    print("no signing keys among %d files" % len([n for n in names if n]))
    return 0


if __name__ == "__main__":
    sys.exit(main())

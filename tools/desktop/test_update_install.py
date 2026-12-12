"""Exercise the standalone updater in disposable installation folders."""
from contextlib import contextmanager
import io
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile


MARKER = "tssm-update-package"
MARKER_VALUE = "TSSM desktop update package 1\n"
WINDOWS = sys.platform == "win32"
MAC = sys.platform == "darwin"
EXE = "tssm.exe" if WINDOWS else "tssm"
HELPER = "tssm-update.exe" if WINDOWS else "tssm-update"
RUNNER = "game-run.exe" if WINDOWS else "game-run"
# Letters no one PC code page has all of.
FOLDER = "desktop update J\u00fcrgen \u0416 \u65e5\u672c-"


def put(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def fixture(root, helper, game):
    install = root / "TSSM Dehydrated.app" if MAC else root
    stage = root / ".tssm-update"
    stage.mkdir()
    shutil.copy2(helper, stage / HELPER)
    payload = stage / "payload"
    resources = Path("Contents/Resources") if MAC else Path()
    executable = Path("Contents/MacOS/tssm") if MAC else Path(EXE)
    bundled_helper = payload / executable.parent / HELPER
    bundled_helper.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(helper, bundled_helper)
    for directory in (install, payload):
        put(directory / resources / MARKER, MARKER_VALUE.encode())
    new = payload / executable
    if not MAC:
        # Bytes past a program's end do not change it. A real program, as the
        # updater takes only one built for this system.
        put(install / executable, game.read_bytes() + b"old executable")
        put(new, game.read_bytes() + b"new executable")
    else:
        put(install / executable, b"old executable")
        put(new, b"new executable")
    if not WINDOWS:
        for directory in (install, payload):
            launch = directory / executable if MAC else directory / "run.sh"
            put(launch, b'#!/bin/sh\n: > "$(dirname "$0")/started"\n# ' + directory.name.encode() + b"\n")
            launch.chmod(0o755)
    shutil.copy2(helper, install / executable.parent / HELPER)
    put(install / resources / "README.txt", b"old packaged file")
    put(payload / resources / "README.txt", b"new packaged file")
    if not MAC:
        for lib in ("avcodec", "avformat", "avutil", "swresample", "swscale"):
            name = lib + "-1.dll" if WINDOWS else "lib/lib" + lib + ".so.1"
            put(payload / name, b"new packaged library")
    for name in ("config.ini", "saves/player.sav", "mods/player/mod.ini"):
        put(root / name, b"player data")
    return install, stage, executable, resources


def make_archive(root, stage):
    payload = stage / "payload"
    archive = root / "synthetic-release"
    files = [(path, path.relative_to(payload).as_posix()) for path in payload.rglob("*")
             if path.is_file()]
    ignored = root / "unmanaged"
    ignored.write_bytes(b"an unrelated file in the release archive")
    files.append((ignored, "unmanaged"))
    if WINDOWS:
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as output:
            for path, name in files:
                output.write(path, name)
    else:
        prefix = "TSSM-Dehydrated-1.2.3-Linux-x86_64/"
        with tarfile.open(archive, "w:gz") as output:
            for path, name in files:
                output.add(path, prefix + name)
    return archive


def stage_archive(root, stage, stage_test):
    archive = make_archive(root, stage)
    payload = stage / "payload"
    shutil.rmtree(payload)
    # Relative: a test's argv is in the code page that cannot spell the folder.
    subprocess.run([stage_test, "--stage", archive.name, payload.relative_to(root)], cwd=root,
                   check=True, timeout=30)
    assert not (payload / "unmanaged").exists()


def wait_for(what, seconds=15):
    end = time.monotonic() + seconds
    while not what():
        assert time.monotonic() < end, "timed out"
        time.sleep(0.05)


@contextmanager
def folder():
    with tempfile.TemporaryDirectory(prefix=FOLDER, ignore_cleanup_errors=True) as temporary:
        yield Path(temporary)


class Game:
    """The updater as the game runs it, in one installation folder (not on a Mac: its
    installation is a bundle)."""

    def __init__(self, root, stage_test):
        self.root = root
        if not (root / RUNNER).exists():
            shutil.copy2(stage_test, root / RUNNER)
        self.env = dict(os.environ)
        for name in ("RECOMPLAUNCHER", "TSSM_LOCAL_COOP"):
            self.env.pop(name, None)
        library = "PATH" if WINDOWS else "LD_LIBRARY_PATH"
        self.env[library] = str(stage_test.parent) + os.pathsep + self.env.get(library, "")

    def start(self, *args):
        return subprocess.Popen([self.root / RUNNER, "--run", *args], cwd=self.root, env=self.env,
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                                encoding="utf-8", errors="replace")

    def run(self, *args):
        process = self.start(*args)
        out, _ = process.communicate("\n", timeout=60)
        return process.returncode, out


def install(helper, stage_test, game, lock=False, restart=True):
    """The installer, from the game's end on."""
    with folder() as root:
        install, stage, executable, resources = fixture(root, helper, game)
        old, new = ((d / executable).read_bytes() for d in (install, stage / "payload"))
        if stage_test and not MAC:
            stage_archive(root, stage, stage_test)
        started = install / executable.parent / "started"
        blocker = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(20)"])
        updater = None
        lock_file = None
        try:
            if lock:
                # Windows' normal CRT file handle denies rename while it is open.
                lock_file = (install / executable).open("rb")
            updater = subprocess.Popen([stage / HELPER, install, str(blocker.pid)] +
                                       ([] if restart else ["quit"]))
            time.sleep(0.25)
            assert updater.poll() is None
            assert (install / executable).read_bytes() == old
            blocker.terminate()
            blocker.wait(timeout=5)
            result = updater.wait(timeout=20)
            message = (stage / "result.txt").read_text()
            if lock:
                assert result != 0 and "Could not update" in message, message
                assert (install / executable).read_bytes() == old
                assert not list(p for p in (stage / "backup").rglob("*") if p.is_file())
                expected = b"old packaged file"
            else:
                assert result == 0, message
                assert (install / executable).read_bytes() == new
                assert (stage / "complete").is_file()
                if not MAC:
                    assert (stage / "backup" / executable).read_bytes() == old
                expected = b"new packaged file"
            assert (install / resources / "README.txt").read_bytes() == expected
            for name in ("config.ini", "saves/player.sav", "mods/player/mod.ini"):
                assert (root / name).read_bytes() == b"player data"
            if restart:
                wait_for(started.exists)  # the new game, or after a failure the old one
            else:
                time.sleep(0.5)
                assert not started.exists()
            if lock and stage_test:
                # The old game's next start says so, once, and clears the folder.
                lock_file.close()
                code, out = Game(root, stage_test).run("start")
                assert code == 0 and "not installed. Could not update " + EXE in out, out
                wait_for(lambda: not stage.exists())
                code, out = Game(root, stage_test).run("start")
                assert "not installed" not in out, out
        finally:
            if lock_file:
                lock_file.close()
            for child in (updater, blocker):
                if child is not None and child.poll() is None:
                    child.kill()
                    child.wait()


def leftovers(helper, stage_test, game):
    """What a game that was ended part way through an update left behind."""
    # A download, or a staged update that was never installed.
    with folder() as root:
        install, stage, executable, _ = fixture(root, helper, game)
        put(stage / "download", b"half a download")
        old = (install / executable).read_bytes()
        code, out = Game(root, stage_test).run("download")
        assert code == 0, "a leftover folder stops every later update: " + out
        assert not (stage / "payload").exists() and (install / executable).read_bytes() == old

    # Not while another copy of the game is using it.
    with folder() as root:
        stage = root / ".tssm-update"
        holder = Game(root, stage_test).start("hold")
        wait_for(stage.exists)
        assert holder.stdout.readline() and holder.stdout.readline().startswith("ok")
        put(stage / "download", b"half a download")
        code, out = Game(root, stage_test).run("start")
        assert code == 0 and (stage / "download").is_file(), out
        code, out = Game(root, stage_test).run("download")
        assert code != 0 and (stage / "download").is_file(), out
        holder.communicate("\n", timeout=20)
        assert not stage.exists()


def interrupted(helper, stage_test, game):
    """A power cut during the swap: one file swapped, one not yet."""
    for undo in ("start", HELPER):
        with folder() as root:
            install, stage, executable, _ = fixture(root, helper, game)
            old = (install / executable).read_bytes()
            shutil.copytree(install, stage / "backup", ignore=shutil.ignore_patterns(
                stage.name, "config.ini", "saves", "mods", HELPER))
            shutil.copy2(stage / "payload" / "README.txt", install / "README.txt")
            (stage / "payload" / "README.txt").unlink()
            put(stage / "result.txt", b"")
            if undo == "start":
                code, out = Game(root, stage_test).run("start")
                assert code == 0 and "the old files were put back" in out, out
                wait_for(lambda: not stage.exists())
            else:
                subprocess.run([install / HELPER], check=True, timeout=20, stdin=subprocess.DEVNULL)
                wait_for((root / "started").exists)
            assert (install / "README.txt").read_bytes() == b"old packaged file"
            assert (install / executable).read_bytes() == old


def interrupted_undo(helper, stage_test, game):
    """tssm-update stopped part way through putting the old version back: the
    game's next start, or tssm-update again, finishes it."""
    for finish in ("start", HELPER):
        with folder() as root:
            install, stage, executable, _ = fixture(root, helper, game)
            old = (install / executable).read_bytes()
            shutil.copytree(install, stage / "backup", ignore=shutil.ignore_patterns(
                stage.name, "config.ini", "saves", "mods", HELPER))
            payload = stage / "payload"
            for path in [p for p in payload.rglob("*") if p.is_file()]:
                target = install / path.relative_to(payload)
                target.parent.mkdir(parents=True, exist_ok=True)
                os.replace(path, target)
            put(stage / "complete", b"")
            put(stage / "result.txt", b"The desktop update was installed.\n")
            # Stopped after the first file; the program goes back last.
            os.replace(stage / "backup" / "README.txt", install / "README.txt")
            put(stage / "undo", b"Putting the old version back\n")
            if finish == "start":
                code, out = Game(root, stage_test).run("start")
                assert code == 0 and "Putting the old version back stopped part way" in out, out
                wait_for(lambda: not stage.exists())
            else:
                result = subprocess.run([install / HELPER], timeout=20, stdin=subprocess.DEVNULL,
                                        capture_output=True, text=True)
                assert result.returncode == 0 and "(y/n)" not in result.stdout, result.stdout
                wait_for((root / "started").exists)
                assert not (stage / "undo").exists()
            assert (install / executable).read_bytes() == old
            assert (install / "README.txt").read_bytes() == b"old packaged file"


def whole_update(helper, stage_test, game):
    """Download, quit the normal way, and the first runs of the new version."""
    with folder() as root:
        install, stage, executable, _ = fixture(root, helper, game)
        old, new = ((d / executable).read_bytes() for d in (install, stage / "payload"))
        make_archive(root, stage)
        shutil.rmtree(stage)
        runs = Game(root, stage_test)
        code, out = runs.run("update", "synthetic-release")
        assert code == 0, out
        wait_for((stage / "complete").exists)
        time.sleep(0.5)
        assert not (root / "started").exists()
        assert (install / executable).read_bytes() == new
        assert (install / "README.txt").read_bytes() == b"new packaged file"
        # The old files are kept until a run of the new version ends normally.
        code, out = runs.run("crash")
        assert code == 0 and (stage / "backup" / executable).read_bytes() == old, out
        assert (install / executable).read_bytes() == new
        # The player can go back to them, and only on a yes.
        for answer, expected in (("n\n", new), ("y\n", old)):
            subprocess.run([install / HELPER], check=True, timeout=20, input=answer.encode())
            assert (install / executable).read_bytes() == expected
        wait_for((root / "started").exists)
        assert (install / "README.txt").read_bytes() == b"old packaged file"
        runs.run("start")
        wait_for(lambda: not stage.exists())

    # Or, after a normal end, they are gone.
    with folder() as root:
        install, stage, executable, _ = fixture(root, helper, game)
        new = (stage / "payload" / executable).read_bytes()
        make_archive(root, stage)
        shutil.rmtree(stage)
        runs = Game(root, stage_test)
        runs.run("update", "synthetic-release")
        wait_for((stage / "complete").exists)
        time.sleep(0.5)
        code, out = runs.run("start")
        assert code == 0 and not stage.exists(), out
        assert (install / executable).read_bytes() == new


def other_system(program):
    """The same program, marked for the other Windows (x86 for x64 and back) or,
    on Linux, for 32-bit x86."""
    data = bytearray(program)
    if WINDOWS:
        at = int.from_bytes(data[0x3c:0x40], "little") + 4
        machine = int.from_bytes(data[at:at + 2], "little")
        data[at:at + 2] = (0x14c if machine == 0x8664 else 0x8664).to_bytes(2, "little")
    else:
        data[18:20] = (3).to_bytes(2, "little")
    return bytes(data)


def wrong_system(helper, stage_test, game):
    """A package whose program is for another system is refused, and nothing changes."""
    for which in (EXE, HELPER):
        with folder() as root:
            install, stage, executable, _ = fixture(root, helper, game)
            old = (install / executable).read_bytes()
            target = stage / "payload" / which
            target.write_bytes(other_system(target.read_bytes()))
            make_archive(root, stage)
            shutil.rmtree(stage)
            code, out = Game(root, stage_test).run("update", "synthetic-release")
            assert code != 0 and "not for this system" in out, out
            code, out = Game(root, stage_test).run("start")
            assert (install / executable).read_bytes() == old
            assert (install / "README.txt").read_bytes() == b"old packaged file"
            wait_for(lambda: not stage.exists())


def new_files(helper, stage_test, game):
    """A later release's new files go in; the player's own never change, even
    when a package names them."""
    with folder() as root:
        install, stage, executable, _ = fixture(root, helper, game)
        payload = stage / "payload"
        added = ["CODES.txt", "licenses/Something-New-MIT.txt", "start-here.md"]
        added.append("newlib-2.dll" if WINDOWS else "lib/libnew.so.2")
        if WINDOWS:
            added.append("Another guide.bat")
        else:
            added.append("tools.sh")
        for name in added:
            put(payload / name, b"new in this release")
        put(root / "gamecontrollerdb.txt", b"player data")
        for name in ("config.ini", "gamecontrollerdb.txt", "mods/player/mod.ini", "saves/player.sav"):
            put(payload / name, b"a package must not carry this")
        new = (payload / executable).read_bytes()
        make_archive(root, stage)
        shutil.rmtree(stage)
        runs = Game(root, stage_test)
        code, out = runs.run("update", "synthetic-release")
        assert code == 0, out
        wait_for((stage / "complete").exists)
        time.sleep(0.5)
        assert (install / executable).read_bytes() == new
        for name in added:
            assert (install / name).read_bytes() == b"new in this release", name
        for name in ("config.ini", "gamecontrollerdb.txt", "mods/player/mod.ini", "saves/player.sav"):
            assert (root / name).read_bytes() == b"player data", name
        if not WINDOWS:
            assert os.access(install / "tools.sh", os.X_OK)
            assert os.access(install / "lib/libnew.so.2", os.X_OK)
        runs.run("start")
        wait_for(lambda: not stage.exists())


def odd_entries(helper, stage_test, game):
    """What tar makes of an archive's entries: an empty text goes in; a link, two
    entries tar takes as one ("./" or not, or one under the other) and an empty
    program do not. A package all in "./" goes in."""
    with folder() as root:
        _, stage, executable, _ = fixture(root, helper, game)
        payload = stage / "payload"
        base = [("file", p.relative_to(payload).as_posix(), p.read_bytes())
                for p in sorted(payload.rglob("*")) if p.is_file()]
        prefix = "" if WINDOWS else "TSSM-Dehydrated-1.2.3-Linux-x86_64/"
        program = executable.as_posix()

        def stage_entries(label, entries, dot=""):
            archive = root / ("odd-" + label)
            # A name given with "./" has it in front of the folder too.
            entries = [(kind, name[2:], data, "./") if name.startswith("./") else (kind, name, data, dot)
                       for kind, name, data in entries]
            if WINDOWS:
                with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as output:
                    for kind, name, data, dot in entries:
                        info = zipfile.ZipInfo(dot + prefix + name, (2026, 12, 11, 0, 0, 0))
                        info.create_system = 3
                        mode = 0o120777 if kind == "symlink" else 0o100644
                        info.external_attr = mode << 16
                        output.writestr(info, data if kind == "file" else data.encode())
            else:
                with tarfile.open(archive, "w:gz") as output:
                    for kind, name, data, dot in entries:
                        info = tarfile.TarInfo(dot + prefix + name)
                        if kind == "file":
                            info.size = len(data)
                            info.mode = 0o755
                            output.addfile(info, io.BytesIO(data))
                        else:
                            info.type = tarfile.SYMTYPE if kind == "symlink" else tarfile.LNKTYPE
                            info.linkname = data if kind == "symlink" else dot + prefix + data
                            output.addfile(info)
            out = root / ("staged-" + label)
            code = subprocess.run([stage_test, "--stage", archive.name, out.name], cwd=root,
                                  timeout=60).returncode
            return code, out

        code, out = stage_entries("plain", base)
        assert code == 0, "plain"
        code, out = stage_entries("empty-texts", base + [("file", "CHANGES.md", b""),
                                                         ("file", "licenses/New-Empty.txt", b"")])
        assert code == 0, "empty texts"
        assert (out / "CHANGES.md").read_bytes() == b"" and (out / "licenses/New-Empty.txt").is_file()
        assert (out / program).read_bytes() == (payload / program).read_bytes()
        code, out = stage_entries("dot-slash", base, dot="./")
        assert code == 0, "all in ./"
        assert (out / program).read_bytes() == (payload / program).read_bytes()
        assert (out / "README.txt").read_bytes() == b"new packaged file"

        refused = {
            "empty-program": [e if e[1] != program else ("file", program, b"") for e in base],
            "empty-helper": [e if e[1] != HELPER else ("file", HELPER, b"") for e in base],
            "twin": base + [("file", "./" + program, b"another program")],
            "under": base + [("file", program + "/x.txt", b"under the program's name")],
            "symlink-text": base + [("symlink", "licenses/Link.txt", "../README.txt")],
        }
        if WINDOWS:
            refused["case-twin"] = base + [("file", program.upper(), b"another program")]
        else:
            refused["symlink-lib"] = base + [("symlink", "lib/libextra.so.1", "libavcodec.so.1")]
            refused["hard-link"] = base + [("hardlink", "licenses/Hard.txt", "README.txt")]
        for label, entries in refused.items():
            code, out = stage_entries(label, entries)
            assert code != 0, label + " was staged"


def read_only(helper, stage_test, game):
    """A folder the game cannot change: said before any download, and nothing is left."""
    if not WINDOWS and os.geteuid() == 0:
        print("read_only: skipped (root can change any folder)", flush=True)
        return
    with folder() as root:
        install, stage, executable, _ = fixture(root, helper, game)
        shutil.rmtree(stage)
        runs = Game(root, stage_test)
        code, out = runs.run("allowed")
        assert code == 0 and "allowed" in out, out
        if WINDOWS:
            user = os.environ["USERNAME"]
            deny = ["icacls", str(root), "/deny", user + ":(WD,AD)"]
            undo = ["icacls", str(root), "/remove:d", user]
            subprocess.run(deny, check=True, capture_output=True)
        else:
            root.chmod(0o555)
        try:
            code, out = runs.run("allowed")
            assert code != 0 and "cannot change" in out, out
            assert not stage.exists() and not (root / ".tssm-update-check").exists()
        finally:
            if WINDOWS:
                subprocess.run(undo, check=True, capture_output=True)
            else:
                root.chmod(0o755)
        code, out = runs.run("allowed")
        assert code == 0 and "allowed" in out, out


def main():
    helper, stage_test, game = (Path(arg).resolve() for arg in sys.argv[1:4])
    # One test by name, or all of them.
    tests = {
        "install": lambda: install(helper, stage_test, game),
        "quit": lambda: install(helper, stage_test, game, restart=False),
    }
    if WINDOWS:
        tests["lock"] = lambda: install(helper, stage_test, game, lock=True)
    if not MAC:
        for test in (leftovers, interrupted, interrupted_undo, whole_update, wrong_system, new_files,
                     odd_entries, read_only):
            tests[test.__name__] = lambda test=test: test(helper, stage_test, game)
    for name in sys.argv[4:] or tests:
        tests[name]()
        print(name + ": ok", flush=True)


if __name__ == "__main__":
    main()

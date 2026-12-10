"""Exercise the standalone updater in disposable installation folders."""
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


def put(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def fixture(root, helper):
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
    put(install / executable, b"old executable")
    new = payload / executable
    put(new, b"new executable")
    if WINDOWS:
        shutil.copy2(helper, new)
    else:
        launch = new if MAC else payload / "run.sh"
        put(launch, b"#!/bin/sh\nexit 0\n")
        launch.chmod(0o755)
    put(install / resources / "README.txt", b"old packaged file")
    put(payload / resources / "README.txt", b"new packaged file")
    if not MAC:
        for lib in ("avcodec", "avformat", "avutil", "swresample", "swscale"):
            name = lib + "-1.dll" if WINDOWS else "lib/lib" + lib + ".so.1"
            put(payload / name, b"new packaged library")
    for name in ("config.ini", "saves/player.sav", "mods/player/mod.ini"):
        put(root / name, b"player data")
    return install, stage, executable, resources, new.read_bytes()


def stage_archive(root, stage, stage_test):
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
    shutil.rmtree(payload)
    subprocess.run([stage_test, "--stage", archive, payload], check=True, timeout=30)
    assert not (payload / "unmanaged").exists()


def run(helper, stage_test, lock=False):
    with tempfile.TemporaryDirectory(prefix="desktop update Spiel-") as temporary:
        root = Path(temporary)
        install, stage, executable, resources, new = fixture(root, helper)
        if stage_test and not MAC:
            stage_archive(root, stage, stage_test)
        blocker = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(20)"])
        updater = None
        lock_file = None
        try:
            if lock:
                # Windows' normal CRT file handle denies rename while it is open.
                lock_file = (install / executable).open("rb")
            updater = subprocess.Popen([stage / HELPER, install, str(blocker.pid)])
            time.sleep(0.25)
            assert updater.poll() is None
            assert (install / executable).read_bytes() == b"old executable"
            blocker.terminate()
            blocker.wait(timeout=5)
            result = updater.wait(timeout=12)
            if lock:
                message = (stage / "result.txt").read_text()
                assert result != 0 and "Could not update" in message, message
                assert (install / executable).read_bytes() == b"old executable"
                expected = b"old packaged file"
            else:
                assert result == 0, (stage / "result.txt").read_text()
                assert (install / executable).read_bytes() == new
                assert (stage / "complete").is_file()
                expected = b"new packaged file"
            assert (install / resources / "README.txt").read_bytes() == expected
            for name in ("config.ini", "saves/player.sav", "mods/player/mod.ini"):
                assert (root / name).read_bytes() == b"player data"
        finally:
            if lock_file:
                lock_file.close()
            for child in (updater, blocker):
                if child is not None and child.poll() is None:
                    child.kill()
                    child.wait()
        # The relaunched Windows fixture can briefly hold the executable open.
        if WINDOWS:
            time.sleep(0.25)


def main():
    helper = Path(sys.argv[1]).resolve()
    stage_test = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else None
    run(helper, stage_test)
    if WINDOWS:
        run(helper, stage_test, lock=True)
    print("Desktop update waited for the game and preserved player files.")


if __name__ == "__main__":
    main()

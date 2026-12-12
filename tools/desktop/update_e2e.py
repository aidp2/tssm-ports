"""The whole desktop update, from a player's installed package to the next one, with the real
game (docs/DESKTOP-UPDATES.md, "Testing a release").

    python -I tools/desktop/update_e2e.py --installed PACKAGE --offered DIR --wrong DIR
                                          --assets DIR --saves DIR --out DIR [--lock DIR]
                                          [--port N] [SCENARIO ...]

PACKAGE  the installed version: a package (zip on Windows, tar.gz on Linux) made the release's
         way from a build with TSSM_DESKTOP_UPDATE_TEST, so that its updater asks
         tools/desktop/update_server.py instead of GitHub.
DIR      --offered: the newer release's files as they would be uploaded (this system's package
         and SHA256SUMS); --wrong: the same with a package for another system under this
         system's name. update_server.py signs each SHA256SUMS with the test key, which only a
         test build trusts.
--assets the game's files (a copy: a run can write to them); --saves a save folder to copy.

Each scenario installs PACKAGE in a folder of its own under --out, named with spaces and letters
outside any one PC code page, and plays the game there under the GPU lock:

  restart    check at start-up, download, Restart now: the new version starts, every packaged
             file is the offered one; saves, settings and the player's own files beside the game
             are as they were. Then a run of the new version finds itself up to date, and its
             normal end clears the old version's files.
  quit       the same, ending with a quit instead: installed, nothing started.
  rollback   after an update, tssm-update in the game's folder puts the old version back.
  badsum     the download does not match its checksum: refused, nothing changed.
  partial    the connection breaks half way: refused, nothing changed.
  nosums     the release has no SHA256SUMS: not downloaded, nothing changed.
  unsigned   the release has no SHA256SUMS.sig: said so at the check, nothing downloaded or changed.
  badsig     a byte of SHA256SUMS.sig's signature is changed: refused before the package is
             downloaded, nothing changed.
  prerelease the release says it is a pre-release: not offered.
  offline    nothing answers: said so, nothing changed.
  wrong      a package for another system under this system's name: refused, nothing changed.
  locked     (Windows) another program holds tssm.exe open while the installer runs: the old
             files are put back, the old version starts and says the update did not go in.
  readonly   a folder the game cannot change: said before any download; nothing is made there.
  default    the settings as a new player has them: nothing is asked of the server.
  launcher   started as RecompLauncher starts it: the updater is off, nothing is asked.

On a Mac the package is the macOS zip and the game's folder holds the app; the rollback scenario
is left out there (the Mac's way back is moving the app from .tssm-update/backup by hand). The Mac
side has not been run yet.

Prints one line per check and exits 0 when all passed. Only the Python standard library is used.
"""

import argparse
import contextlib
import hashlib
import json
import re
import os
import shutil
import signal
import socket
import subprocess
import sys
import tarfile
import time
import traceback
import zipfile
from pathlib import Path

WINDOWS = sys.platform == "win32"
MAC = sys.platform == "darwin"
APP = "TSSM Dehydrated.app"
EXE = "tssm.exe" if WINDOWS else (APP + "/Contents/MacOS/tssm" if MAC else "tssm")
HELPER = "tssm-update.exe" if WINDOWS else "tssm-update"
FOLDER = "TSSM Dehydrated Jürgen Ж 日本"
HERE = Path(__file__).resolve().parent

results = []


def check(name, ok, detail=""):
    results.append((name, bool(ok)))
    print("%s  %s%s" % ("PASS" if ok else "FAIL", name, (" -- " + detail) if detail and not ok else ""),
          flush=True)
    return ok


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def package_files(package):
    """{relative path: sha256} of a package's files, as installed (no top folder; on a Mac the
    app in the game's folder)."""
    files = {}
    if str(package).endswith(".zip"):
        with zipfile.ZipFile(package) as z:
            for info in z.infolist():
                name = info.filename.split("/", 1)[1] if MAC else info.filename
                if not info.is_dir() and (not MAC or name.startswith(APP + "/")):
                    files[name] = hashlib.sha256(z.read(info)).hexdigest()
    else:
        with tarfile.open(package) as t:
            for m in t.getmembers():
                if m.isfile():
                    files[m.name.split("/", 1)[1]] = hashlib.sha256(t.extractfile(m).read()).hexdigest()
    return files


def unpack(package, dest):
    dest.mkdir(parents=True)
    if MAC:
        # ditto keeps the app's modes and signature as the Finder does.
        scratch = dest.parent / (dest.name + ".unzip")
        subprocess.run(["/usr/bin/ditto", "-x", "-k", str(package), str(scratch)], check=True)
        top, = scratch.iterdir()
        shutil.move(str(top / APP), str(dest / APP))
        shutil.rmtree(scratch)
    elif str(package).endswith(".zip"):
        with zipfile.ZipFile(package) as z:
            z.extractall(dest)
    else:
        with tarfile.open(package) as t:
            for m in t.getmembers():
                parts = m.name.split("/", 1)
                if len(parts) < 2:
                    continue
                m.name = parts[1]
                t.extract(m, dest, filter="tar")


def installed_matches(install, files):
    wrong = [n for n, h in files.items() if not (install / n).is_file() or sha(install / n) != h]
    return wrong


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


@contextlib.contextmanager
def server(release, mode, log, port):
    p = subprocess.Popen([sys.executable, "-I", str(HERE / "update_server.py"), "--port", str(port),
                          "--release", str(release), "--mode", mode],
                         stdout=open(log, "w", encoding="utf-8"), stderr=subprocess.STDOUT)
    try:
        end = time.time() + 15
        while time.time() < end:
            with contextlib.suppress(OSError), socket.create_connection(("127.0.0.1", port), timeout=0.5):
                break
            time.sleep(0.1)
        yield
    finally:
        p.terminate()
        p.wait(timeout=10)


@contextlib.contextmanager
def gpu_lock(lock):
    if not lock:
        yield
        return
    while True:
        try:
            os.mkdir(lock)
            break
        except FileExistsError:
            time.sleep(0.05)
    Path(lock, "owner.txt").write_text("update_e2e.py (desktop updater 0.9.10) pid %d %s\n"
                                       % (os.getpid(), time.ctime()))
    try:
        yield
    finally:
        with contextlib.suppress(OSError):
            os.remove(os.path.join(lock, "owner.txt"))
        os.rmdir(lock)


# --- the game's processes ---------------------------------------------------------------------

if WINDOWS:
    import ctypes
    import ctypes.wintypes as wt
    k32 = ctypes.windll.kernel32
    u32 = ctypes.windll.user32

    def image(pid):
        h = k32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not h:
            return None
        try:
            buf = ctypes.create_unicode_buffer(32768)
            size = wt.DWORD(32768)
            return buf.value if k32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(size)) else None
        finally:
            k32.CloseHandle(h)

    def pids_of(program):
        want = os.path.normcase(str(program))
        found = set()
        proc = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

        def each(hwnd, _):
            pid = wt.DWORD()
            u32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
            path = image(pid.value)
            if path and os.path.normcase(path) == want:
                found.add(pid.value)
            return True

        u32.EnumWindows(proc(each), 0)
        return found

    def close_normally(program):
        """WM_CLOSE to the game's windows: the player's close."""
        proc = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
        want = os.path.normcase(str(program))

        def each(hwnd, _):
            pid = wt.DWORD()
            u32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
            path = image(pid.value)
            if path and os.path.normcase(path) == want and u32.IsWindowVisible(hwnd):
                u32.PostMessageW(hwnd, 0x0010, 0, 0)
            return True

        u32.EnumWindows(proc(each), 0)
elif MAC:
    def pids_of(program):
        out = subprocess.run(["/bin/ps", "-axo", "pid=,comm="], capture_output=True, text=True).stdout
        return {int(l.split(None, 1)[0]) for l in out.splitlines()
                if len(l.split(None, 1)) == 2 and l.split(None, 1)[1].strip() == str(program)}

    def close_normally(program):
        for pid in pids_of(program):
            with contextlib.suppress(OSError):
                os.kill(pid, signal.SIGTERM)
else:
    def pids_of(program):
        found = set()
        for entry in os.listdir("/proc"):
            if entry.isdigit():
                with contextlib.suppress(OSError):
                    if os.readlink("/proc/%s/exe" % entry) == str(program):
                        found.add(int(entry))
        return found

    def close_normally(program):
        for pid in pids_of(program):
            with contextlib.suppress(OSError):
                os.kill(pid, signal.SIGTERM)


def wait_for(what, seconds):
    end = time.time() + seconds
    while time.time() < end:
        if what():
            return True
        time.sleep(0.2)
    return what()


def text(path):
    return Path(path).read_bytes().decode("utf-8", "replace") if Path(path).exists() else ""


class Scenario:
    def __init__(self, args, name):
        self.args = args
        self.name = name
        self.root = Path(args.out) / name
        if self.root.exists():
            shutil.rmtree(self.root)
        self.install = self.root / FOLDER
        unpack(args.installed, self.install)
        self.program = self.install / EXE
        self.stage = self.install / ".tssm-update"
        (self.root / "save").mkdir(parents=True)
        for f in Path(args.saves).iterdir():
            if f.is_file():
                shutil.copy2(f, self.root / "save" / f.name)
        self.saves = {f.name: sha(f) for f in (self.root / "save").iterdir() if f.is_file()}
        self.config = self.root / "config.ini"
        self.check_at_start = True
        self.config.write_text("[video]\nmode = windowed\naspect = 4:3\nwidth = 640\nheight = 480\n"
                               "[game]\nintro_movies = off\nskip_startup = on\n[gui]\nlauncher = never\n"
                               "[update]\ncheck_at_start = on\n", encoding="utf-8")
        # The player's own files beside the game.
        (self.install / "mods" / "player").mkdir(parents=True)
        (self.install / "mods" / "player" / "notes.txt").write_text("a player's file\n")
        (self.install / "gamecontrollerdb.txt").write_text("# a player's own controller layouts\n")
        self.own = {p: sha(self.install / p) for p in ("mods/player/notes.txt", "gamecontrollerdb.txt")}
        self.before = package_files(args.installed)
        self.port = free_port()

    def env(self, **extra):
        env = {k: v for k, v in os.environ.items()
               if not k.upper().startswith("TSSM_") and k.upper() not in ("RECOMPLAUNCHER", "RECOMPLAUNCHER_DATA")}
        env.update({
            "TSSM_ASSETS": str(self.args.assets),
            "TSSM_CONFIG": str(self.config),
            "TSSM_SAVE_DIR": str(self.root / "save"),
            "TSSM_LOG": str(self.root / "tssm.log"),
            "TSSM_GUI_LAUNCHER": "never",
            "TSSM_AUDIO": "0",
            "SDL_AUDIO_DRIVER": "dummy",
            "TSSM_UPDATE_TEST_SERVER": "http://127.0.0.1:%d" % self.port,
        })
        env.update(extra)
        return env

    def start(self, run, **extra):
        launch = [str(self.program)] if WINDOWS or MAC else ["/bin/sh", str(self.install / "run.sh")]
        out = open(self.root / ("%s.stdout.txt" % run), "wb")
        return subprocess.Popen(launch, cwd=self.root, env=self.env(**extra), stdout=out,
                                stderr=subprocess.STDOUT)

    def run(self, run, timeout=180, **extra):
        p = self.start(run, **extra)
        try:
            code = p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            code = "killed"
        return code, text(self.root / ("%s.stdout.txt" % run))

    def unchanged(self, label):
        wrong = installed_matches(self.install, self.before)
        check("%s: every installed file is the old version's" % label, not wrong, str(wrong[:5]))
        self.kept(label)

    def kept(self, label):
        # The game may add files of its own; the player's saves are the same.
        now = {n: sha(self.root / "save" / n) for n in self.saves if (self.root / "save" / n).is_file()}
        check("%s: saves as they were" % label, now == self.saves, str(now))
        cfg = text(self.config)
        check("%s: settings kept" % label, "width = 640" in cfg and
              ("check_at_start = on" in cfg) == self.check_at_start, cfg[:200])
        own = {p: sha(self.install / p) for p in self.own if (self.install / p).exists()}
        check("%s: the player's own files beside the game as they were" % label, own == self.own, str(own))


def offered_package(args):
    name, = [n for n in os.listdir(args.offered) if n.startswith("TSSM-Dehydrated-")]
    return Path(args.offered) / name


def scenario_restart(args):
    s = Scenario(args, "restart")
    offered = package_files(offered_package(args))
    with server(args.offered, "normal", s.root / "server.log", s.port), gpu_lock(args.lock):
        code, out = s.run("first", TSSM_UPDATE_TEST_AUTO="restart", TSSM_EXIT_AFTER="3000")
        check("restart: the first run found 0.9.11", "Version 0.9.11 is available" in out, out[-1500:])
        check("restart: downloaded, checked and staged", "update test: done:" in out, out[-1500:])
        check("restart: the release's signature was checked", "SHA256SUMS.sig: signed by the test key" in out,
              out[-1500:])
        check("restart: the first run ended", code == 0, str(code))
        new_started = wait_for(lambda: "PC port 0.9.11" in text(s.root / "tssm.log"), 90)
        check("restart: the new version started by itself", new_started, text(s.root / "tssm.log")[:400])
        check("restart: the installer finished", wait_for(lambda: (s.stage / "complete").exists(), 30))
        log = text(s.root / "tssm.log")
        check("restart: the new version knows it is in", "the new version is in" in log, log[:1500])
        wait_for(lambda: s.program.exists() and pids_of(s.program), 20)
        time.sleep(25)  # ten seconds of play make a run one that counts
        close_normally(s.program)
        check("restart: the new version closed normally", wait_for(lambda: not pids_of(s.program), 60))
    wrong = installed_matches(s.install, offered)
    check("restart: every packaged file is the offered one", not wrong, str(wrong[:5]))
    check("restart: the old version's files are gone after the new one's normal end", not s.stage.exists())
    s.kept("restart")
    result = text(s.root / "server.log")
    check("restart: the download went through the release's redirect", "release-assets" in result, result[-800:])
    # The new version: up to date with the release it came from.
    with server(args.offered, "normal", s.root / "server2.log", s.port), gpu_lock(args.lock):
        code, out = s.run("again", TSSM_EXIT_AFTER="600")
    log = text(s.root / "tssm.log")
    check("restart: the new version is up to date with that release",
          "You have the newest version (0.9.11)" in log + out, (log + out)[-1500:])


def scenario_quit(args):
    s = Scenario(args, "quit")
    offered = package_files(offered_package(args))
    with server(args.offered, "normal", s.root / "server.log", s.port), gpu_lock(args.lock):
        code, out = s.run("first", TSSM_UPDATE_TEST_AUTO="quit", TSSM_EXIT_AFTER="3000")
        check("quit: staged, then quit", "update test: quit" in out, out[-1500:])
        check("quit: installed after the quit", wait_for(lambda: (s.stage / "complete").exists(), 30))
        time.sleep(3)
        check("quit: no new version started", "PC port 0.9.11" not in text(s.root / "tssm.log") and
              not pids_of(s.program))
    wrong = installed_matches(s.install, offered)
    check("quit: every packaged file is the offered one", not wrong, str(wrong[:5]))
    s.kept("quit")
    return s


def scenario_rollback(args):
    s = scenario_quit(args)
    s.name = "rollback"
    helper = s.install / HELPER
    with gpu_lock(args.lock):
        env = s.env(TSSM_EXIT_AFTER="300")
        p = subprocess.run([str(helper)], input=b"y\n", cwd=s.root, env=env, capture_output=True, timeout=60)
        out = (p.stdout + p.stderr).decode("utf-8", "replace")
        check("rollback: tssm-update says the old version is back", "The old version is back" in out, out)
        started = wait_for(lambda: "PC port 0.9.10" in text(s.root / "tssm.log"), 60)
        check("rollback: and starts it", started, text(s.root / "tssm.log")[:300])
        wait_for(lambda: not pids_of(s.program), 90)
    s.unchanged("rollback")


def refused(args, name, mode, words, release=None):
    s = Scenario(args, name)
    with server(release or args.offered, mode, s.root / "server.log", s.port), gpu_lock(args.lock):
        code, out = s.run("first", TSSM_UPDATE_TEST_AUTO="restart", TSSM_EXIT_AFTER="900")
    out += text(s.root / "tssm.log")
    hit = [w for w in words if w in out]
    check("%s: refused with its reason" % name, hit, out[-1500:])
    check("%s: no update started" % name, "update test: restart now" not in out and
          "PC port 0.9.11" not in text(s.root / "tssm.log"))
    check("%s: nothing left in the update folder" % name, not s.stage.exists(),
          str(list(s.stage.rglob("*"))[:5]) if s.stage.exists() else "")
    s.unchanged(name)


def scenario_signature(args, name, mode):
    refused(args, name, mode, ["isn't signed by TSSM Dehydrated"])
    served = text(Path(args.out) / name / "server.log")
    check("%s: the package was never downloaded" % name, "/a/TSSM-Dehydrated-" not in served, served[-800:])
    if mode == "badsig":
        check("%s: the signature was read" % name, "/a/SHA256SUMS.sig" in served, served[-800:])


def scenario_offline(args):
    s = Scenario(args, "offline")
    with gpu_lock(args.lock):
        code, out = s.run("first", TSSM_UPDATE_TEST_AUTO="restart", TSSM_EXIT_AFTER="900")
    out += text(s.root / "tssm.log")
    check("offline: said so", "update test: error:" in out and
          any(w in out for w in ("connect", "internet", "reach")), out[-1500:])
    check("offline: nothing left in the update folder", not s.stage.exists())
    s.unchanged("offline")


def scenario_locked(args):
    s = Scenario(args, "locked")
    with gpu_lock(args.lock):
        with server(args.offered, "normal", s.root / "server.log", s.port):
            p = s.start("first", TSSM_UPDATE_TEST_AUTO="restart", TSSM_EXIT_AFTER="3000")
            staged = wait_for(lambda: "update test: done:" in text(s.root / "first.stdout.txt"), 120)
        # The server is gone, so the old version, started again, finds nothing to download.
        # Another program reads tssm.exe, as a virus scanner can, and keeps it open.
        holder = open(s.program, "rb")
        try:
            p.wait(timeout=120)
            # The old version, started again, reads the result and clears the folder.
            done = wait_for(lambda: "Could not update tssm.exe" in text(s.stage / "result.txt") + text(s.root / "tssm.log"), 60)
            result = text(s.stage / "result.txt") + text(s.root / "tssm.log")
        finally:
            holder.close()
        check("locked: staged", staged)
        check("locked: the installer could not replace tssm.exe", done and "tssm.exe" in result, result)
        back = wait_for(lambda: "PC port 0.9.10" in text(s.root / "tssm.log"), 60)
        check("locked: the old version started again", back, text(s.root / "tssm.log")[:300])
        said = wait_for(lambda: "The update was not installed" in text(s.root / "tssm.log"), 30)
        check("locked: and says the update was not installed", said, text(s.root / "tssm.log")[:2000])
        time.sleep(5)
        close_normally(s.program)
        wait_for(lambda: not pids_of(s.program), 60)
    s.unchanged("locked")


def scenario_readonly(args):
    s = Scenario(args, "readonly")
    if WINDOWS:
        user = os.environ["USERNAME"]
        subprocess.run(["icacls", str(s.install), "/deny", user + ":(WD,AD)"], check=True, capture_output=True)
    else:
        if os.geteuid() == 0:
            check("readonly: skipped as root", True)
            return
        s.install.chmod(0o555)
    try:
        with server(args.offered, "normal", s.root / "server.log", s.port), gpu_lock(args.lock):
            code, out = s.run("first", TSSM_UPDATE_TEST_AUTO="restart", TSSM_EXIT_AFTER="900")
    finally:
        if WINDOWS:
            subprocess.run(["icacls", str(s.install), "/remove:d", user], check=True, capture_output=True)
        else:
            s.install.chmod(0o755)
    check("readonly: told before any download", "not offered:" in out and "cannot change" in out, out[-1500:])
    served = text(s.root / "server.log")
    check("readonly: nothing downloaded", "release-assets" not in served and "/download/" not in served, served)
    check("readonly: nothing made in the folder", not s.stage.exists() and
          not (s.install / ".tssm-update-check").exists())
    s.unchanged("readonly")


def scenario_quiet(args, name, extra, config_off):
    s = Scenario(args, name)
    if config_off:
        s.config.write_bytes(re.sub(rb"\[update\]\r?\ncheck_at_start = on\r?\n", b"", s.config.read_bytes()))
        check("%s: the settings as a new player has them" % name, b"check_at_start" not in s.config.read_bytes())
        s.check_at_start = False
    with server(args.offered, "normal", s.root / "server.log", s.port), gpu_lock(args.lock):
        code, out = s.run("first", TSSM_EXIT_AFTER="600", **extra)
    served = text(s.root / "server.log")
    check("%s: nothing asked of the server" % name, "GET" not in served, served)
    check("%s: no check at start-up" % name, "checking at start-up" not in out, out[-800:])
    s.unchanged(name)


SCENARIOS = {
    "restart": scenario_restart,
    "quit": scenario_quit,
    "rollback": scenario_rollback,
    "badsum": lambda a: refused(a, "badsum", "badsum", ["did not match its checksum"]),
    "partial": lambda a: refused(a, "partial", "partial", ["incomplete", "connection", "broke off"]),
    "nosums": lambda a: refused(a, "nosums", "nosums", ["no checksum file"]),
    "unsigned": lambda a: scenario_signature(a, "unsigned", "unsigned"),
    "badsig": lambda a: scenario_signature(a, "badsig", "badsig"),
    "prerelease": lambda a: refused(a, "prerelease", "prerelease", ["No update information found"]),
    "offline": scenario_offline,
    "wrong": lambda a: refused(a, "wrong", "normal", ["not for this system"], release=a.wrong),
    "readonly": scenario_readonly,
    "default": lambda a: scenario_quiet(a, "default", {}, True),
    "launcher": lambda a: scenario_quiet(a, "launcher", {"RECOMPLAUNCHER": "1",
                                                         "RECOMPLAUNCHER_DATA": str(Path(a.out) / "launcher-data")},
                                         False),
}
if WINDOWS:
    SCENARIOS["locked"] = scenario_locked
if MAC:
    del SCENARIOS["rollback"]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--installed", required=True)
    parser.add_argument("--offered", required=True)
    parser.add_argument("--wrong", required=True)
    parser.add_argument("--assets", required=True)
    parser.add_argument("--saves", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--lock")
    parser.add_argument("scenarios", nargs="*")
    args = parser.parse_args()
    # The game's folder has letters outside any one code page.
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    Path(args.out).mkdir(parents=True, exist_ok=True)
    for name in args.scenarios or SCENARIOS:
        print("--- %s" % name, flush=True)
        try:
            SCENARIOS[name](args)
        except Exception as error:  # a scenario's crash is its failure, not the run's end
            traceback.print_exc()
            check("%s: ran to the end" % name, False, repr(error))
    failed = [n for n, ok in results if not ok]
    print("%d checks, %d failed" % (len(results), len(failed)), flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

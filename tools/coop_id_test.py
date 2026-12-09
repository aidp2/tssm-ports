"""Regression test for the co-op version's PC gameplay inputs. Run with Python 3."""

from pathlib import Path
import re
import subprocess
import tempfile


SCRIPT = Path(__file__).with_name("coop_id.cmake").resolve()
GAMEPLAY_FILES = (
    "iCheats.cpp", "iCheats.h", "iCheatsGame.cpp", "iCoopBowl.cpp", "iCoopLook.cpp", "iCoopPuppet.cpp",
    "iNetProto.cpp",
    "iGameplayShared.cpp", "iGameplayShared.h", "iPlayerOpts.cpp", "iPlayerOpts.h",
    "iChallengeConfig.cpp", "iChallengeConfig.h",
    "iChallenges.cpp", "iChallenges.h", "iReplay.cpp", "iReplay.h", "iReplayRules.cpp",
    "iGhost.cpp", "iGhost.h", "iGhostSettings.cpp", "iGhostSettings.h", "iGhostFiles.cpp",
)


def fingerprint(repo):
    result = subprocess.run(
        ["cmake", f"-DSRC={repo}", "-DVERBOSE=ON", "-P", str(SCRIPT)],
        check=True, capture_output=True, text=True,
    )
    match = re.search(r"protocol 14, id ([0-9a-f]{64})", result.stdout)
    if not match:
        raise AssertionError(result.stdout + result.stderr)
    return match.group(1), result.stdout


def test_gameplay_inputs():
    with tempfile.TemporaryDirectory() as work:
        repo = Path(work)
        pc = repo / "src/SB/Core/pc"
        pc.mkdir(parents=True)
        for tree in ("src/SB/Core/x", "src/SB/Core/gc", "src/SB/Game", "include",
                     "src/rwsdk", "src/dolphin"):
            directory = repo / tree
            directory.mkdir(parents=True)
            (directory / "fixture").touch()
        (pc / "iNetProto.h").write_text("const int kProtoVersion = 14;\n")
        excluded = "iCoopLocal.cpp"
        for name in (*GAMEPLAY_FILES, excluded):
            (pc / name).touch()

        def git(*args):
            subprocess.run(["git", *args], cwd=repo, check=True)

        git("init", "--quiet")
        git("add", ".")
        git("-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
            "-c", "commit.gpgSign=false", "commit", "--quiet", "-m", "Fingerprint fixture")
        baseline, inputs = fingerprint(repo)
        for name in GAMEPLAY_FILES:
            path = pc / name
            assert f"blob src/SB/Core/pc/{name} " in inputs, name
            path.write_text("// changed\n")
            assert fingerprint(repo)[0] != baseline, name
            path.write_bytes(b"")
        (pc / excluded).write_text("// local co-op only\n")
        assert fingerprint(repo)[0] == baseline, excluded


if __name__ == "__main__":
    test_gameplay_inputs()
    print(f"Co-op fingerprint passed for {len(GAMEPLAY_FILES)} gameplay files and the local-only control.")

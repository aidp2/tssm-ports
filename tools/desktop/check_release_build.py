"""Whether a program is fit for a release: it holds neither the updater test build's local test
server switches nor the test signing key (CMake TSSM_DESKTOP_UPDATE_TEST;
src/SB/Core/pc/iUpdateSign.cpp). The packagers refuse such a program the same way.

    python -I tools/desktop/check_release_build.py PROGRAM...
    python -I tools/desktop/check_release_build.py --test-build PROGRAM...   (the opposite: each
                                                                             must be a test build)

Exits 0 when every program is as asked.
"""
import sys

MARKERS = {
    "the test server switch": b"TSSM_UPDATE_TEST_SERVER",
    "the test buttons switch": b"TSSM_UPDATE_TEST_AUTO",
    "the test signing key": bytes.fromhex("7051d80849b1f368ee5c3f177d009e4a57fdd916a725021fe93a050753b4f564"),
}


def main():
    args = sys.argv[1:]
    want_test = bool(args) and args[0] == "--test-build"
    programs = args[1:] if want_test else args
    if not programs:
        sys.exit(__doc__)
    bad = 0
    for program in programs:
        with open(program, "rb") as f:
            data = f.read()
        found = [what for what, marker in MARKERS.items() if marker in data]
        if want_test and len(found) != len(MARKERS):
            print("%s: not a whole test build (has %s)" % (program, ", ".join(found) or "none of it"))
            bad += 1
        elif not want_test and found:
            print("%s: an updater test build, never a release: %s" % (program, ", ".join(found)))
            bad += 1
        else:
            print("%s: %s" % (program, "a test build" if want_test else "fit for a release"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

"""ctest tssm_sign_release_test: signing refuses anything but the packages really being released.

    python -I tools/update-signing/test_sign_release.py TSSM-SIGN FIXTURES SCRATCH

Uses a throwaway key made in SCRATCH (deleted afterwards), so a signature it writes is refused by
the keys built into tssm-sign; FIXTURES is src/SB/Core/pc/tests/update (a SHA256SUMS signed by the
primary key, for `published`).
"""
import hashlib
import http.server
import io
import json
import os
import shutil
import subprocess
import sys
import tarfile
import threading
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "sign_release.py")
TEST_KEY = bytes.fromhex("7051d80849b1f368ee5c3f177d009e4a57fdd916a725021fe93a050753b4f564")
TEST_SERVER = b"TSSM_UPDATE_" + b"TEST_SERVER"
PRIVATE = b"TSSM Dehydrated update signing key " + b"(PRIVATE: never commit, upload or share)\n"
failures = 0


def expect(what, ok):
    global failures
    print("%s: %s" % ("ok  " if ok else "FAIL", what))
    failures += 0 if ok else 1


def run(*args):
    r = subprocess.run(list(args), capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def zip_bytes(members):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in members.items():
            z.writestr(name, data)
    return out.getvalue()


def tgz_bytes(members):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w:gz") as t:
        for name, data in members.items():
            info = tarfile.TarInfo(name)
            info.size = len(data)
            t.addfile(info, io.BytesIO(data))
    return out.getvalue()


def release(folder, files, sums=None):
    """A release folder; SHA256SUMS lists `sums` (default: every file) with their real sums."""
    if os.path.isdir(folder):
        shutil.rmtree(folder)
    os.makedirs(folder)
    for name, data in files.items():
        with open(os.path.join(folder, name), "wb") as f:
            f.write(data)
    lines = "".join("%s  %s\n" % (hashlib.sha256(files[n]).hexdigest() if n in files else "0" * 64, n)
                    for n in (sums if sums is not None else sorted(files)))
    with open(os.path.join(folder, "SHA256SUMS"), "w", newline="\n") as f:
        f.write(lines)
    return folder


def clean_files():
    program = b"MZ" + b"\0" * 64 + b"a release program"
    return {
        "TSSM-Dehydrated-9.9.9-Windows-x64.zip": zip_bytes({"tssm.exe": program, "tssm-update.exe": program}),
        "TSSM-Dehydrated-9.9.9-Linux-x86_64.tar.gz": tgz_bytes({"TSSM-Dehydrated-9.9.9-Linux-x86_64/tssm": program}),
        "TSSM-Dehydrated-9.9.9-Android.apk": zip_bytes({"lib/arm64-v8a/libmain.so": program}),
        "TSSM-Dehydrated-9.9.9-Switch.nro": program,
    }


def published_server(root, release_json):
    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == "/releases/latest":
                body = json.dumps(release_json).encode()
            else:
                path = os.path.join(root, os.path.basename(self.path))
                if not os.path.isfile(path):
                    self.send_error(404)
                    return
                with open(path, "rb") as f:
                    body = f.read()
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def main():
    tssm_sign, fixtures, scratch = (os.path.abspath(a) for a in sys.argv[1:4])
    if os.path.isdir(scratch):
        shutil.rmtree(scratch)
    os.makedirs(scratch)
    keys = os.path.join(scratch, "keys")
    os.makedirs(keys)
    try:
        code, out = run(tssm_sign, "keygen", "throwaway", keys)
        expect("a throwaway key is made", code == 0)
        key = os.path.join(keys, "tssm-update-throwaway.tssm-signing-key")
        sig = lambda folder: os.path.join(folder, "SHA256SUMS.sig")

        # tssm-sign sign on its own.
        files = clean_files()
        d = release(os.path.join(scratch, "alone"), {}, sums=sorted(files))
        code, out = run(tssm_sign, "sign", key, os.path.join(d, "SHA256SUMS"))
        expect("tssm-sign refuses a SHA256SUMS without its files", code != 0 and not os.path.exists(sig(d))
               and "not beside it" in out)
        d = release(os.path.join(scratch, "changed"), files)
        with open(os.path.join(d, "TSSM-Dehydrated-9.9.9-Switch.nro"), "ab") as f:
            f.write(b"!")
        code, out = run(tssm_sign, "sign", key, os.path.join(d, "SHA256SUMS"))
        expect("tssm-sign refuses a file that changed after SHA256SUMS", code != 0 and not os.path.exists(sig(d))
               and "does not match" in out)
        d = release(os.path.join(scratch, "slash"), files, sums=sorted(files) + ["../SHA256SUMS"])
        code, out = run(tssm_sign, "sign", key, os.path.join(d, "SHA256SUMS"))
        expect("tssm-sign refuses a name that is not a file name", code != 0 and not os.path.exists(sig(d)))
        d = release(os.path.join(scratch, "good"), files)
        code, out = run(tssm_sign, "sign", key, os.path.join(d, "SHA256SUMS"))
        expect("tssm-sign signs a whole release (and the game would not trust a throwaway key)",
               os.path.getsize(sig(d)) == 182 and "a key this updater does not know" in out and code != 0)

        # sign_release.py check.
        py = [sys.executable, "-I", SCRIPT]
        d = release(os.path.join(scratch, "clean"), files)
        code, out = run(*py, "check", d)
        expect("check passes a clean release", code == 0)
        bad = {
            "a zip member holding the test key": ("TSSM-Dehydrated-9.9.9-Windows-x64.zip",
                                                  zip_bytes({"tssm.exe": b"MZ" + TEST_KEY})),
            "a tar.gz member holding the test server switch": ("TSSM-Dehydrated-9.9.9-Linux-x86_64.tar.gz",
                                                               tgz_bytes({"x/tssm": b"\x7fELF" + TEST_SERVER})),
            "an .apk's library holding the test key": ("TSSM-Dehydrated-9.9.9-Android.apk",
                                                        zip_bytes({"lib/arm64-v8a/libmain.so": TEST_KEY})),
            "an .nro holding the test key": ("TSSM-Dehydrated-9.9.9-Switch.nro", b"NRO0" + TEST_KEY),
            "a package holding a private key": ("TSSM-Dehydrated-9.9.9-Windows-x64.zip",
                                                zip_bytes({"notes.txt": PRIVATE})),
            "a file outside SHA256SUMS holding the test key": ("extra.bin", TEST_KEY),
        }
        for what, (name, data) in bad.items():
            changed = dict(files)
            changed[name] = data
            d = release(os.path.join(scratch, "bad"), changed,
                        sums=sorted(files) if name not in files else None)
            code, out = run(*py, "check", d)
            expect("check refuses " + what, code != 0 and "REFUSED" in out)
        d = release(os.path.join(scratch, "missing"), files, sums=sorted(files) + ["TSSM-Dehydrated-9.9.9-3DS.cia"])
        code, out = run(*py, "check", d)
        expect("check refuses a listed file that is not there", code != 0 and "not in the folder" in out)

        # sign_release.py sign: refuses before tssm-sign runs; signs a clean release.
        changed = dict(files)
        changed["TSSM-Dehydrated-9.9.9-Switch.nro"] = b"NRO0" + TEST_KEY
        d = release(os.path.join(scratch, "test-build"), changed)
        code, out = run(*py, "sign", tssm_sign, key, d)
        expect("sign refuses a test build and writes nothing", code != 0 and not os.path.exists(sig(d)))
        d = release(os.path.join(scratch, "clean-sign"), files)
        code, out = run(*py, "sign", tssm_sign, key, d)
        expect("sign signs a clean release", os.path.getsize(sig(d)) == 182)

        # sign_release.py published, against a stand-in for GitHub.
        site = os.path.join(scratch, "site")
        os.makedirs(site)
        with open(os.path.join(fixtures, "SHA256SUMS-signing-fixture"), "rb") as f:
            sums = f.read()
        with open(os.path.join(fixtures, "SHA256SUMS-signing-fixture.primary.sig"), "rb") as f:
            signature = f.read()
        listed = sums.split(b"  ", 1)[1].strip().decode()
        for name, data in (("SHA256SUMS", sums), ("SHA256SUMS.sig", signature), ("changed.sig", b"x" + signature[1:])):
            with open(os.path.join(site, name), "wb") as f:
                f.write(data)
        holder = {}
        server = published_server(site, holder)
        base = "http://127.0.0.1:%d" % server.server_address[1]

        def asset(name, url_name=None, digest=None):
            return {"name": name, "browser_download_url": base + "/" + (url_name or name),
                    "digest": digest or "sha256:" + hashlib.sha256(
                        open(os.path.join(site, url_name or name), "rb").read()).hexdigest()}

        listed_asset = {"name": listed, "browser_download_url": base + "/none", "digest": "sha256:" + "0" * 64}
        cases = [
            ("published passes a signed release whose files match", 0,
             [asset("SHA256SUMS"), asset("SHA256SUMS.sig"), listed_asset]),
            ("published refuses a release without SHA256SUMS.sig", 1, [asset("SHA256SUMS"), listed_asset]),
            ("published refuses a signature that does not match", 1,
             [asset("SHA256SUMS"), asset("SHA256SUMS.sig", "changed.sig"), listed_asset]),
            ("published refuses a file whose GitHub checksum is not its line", 1,
             [asset("SHA256SUMS"), asset("SHA256SUMS.sig"), dict(listed_asset, digest="sha256:" + "1" * 64)]),
            ("published refuses a listed file missing from the release", 1,
             [asset("SHA256SUMS"), asset("SHA256SUMS.sig")]),
        ]
        for what, want, assets in cases:
            holder.clear()
            holder.update({"tag_name": "v0.0.0", "draft": False, "prerelease": False, "assets": assets})
            code, out = run(*py, "published", tssm_sign, "--api", base + "/releases")
            expect(what, (code == 0) == (want == 0))
            if (code == 0) != (want == 0):
                print(out)
        server.shutdown()
    finally:
        shutil.rmtree(keys, ignore_errors=True)
    print("%d failed" % failures)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

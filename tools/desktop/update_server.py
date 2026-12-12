"""A stand-in for GitHub's release pages, for a test build of the game's updater
(CMake TSSM_DESKTOP_UPDATE_TEST; docs/DESKTOP-UPDATES.md, "Testing a release").

    python -I tools/desktop/update_server.py --port PORT --release DIR [--tag TAG]
                                             [--repo OWNER/NAME] [--mode MODE]

The game started with TSSM_UPDATE_TEST_SERVER=http://127.0.0.1:PORT asks this server for
https://<host><path> as /<host><path>. It answers as GitHub does:

  /api.github.com/repos/OWNER/NAME/releases/latest     the release's JSON, made from DIR's files
                                                       (their names, sizes and SHA-256 digests)
  /github.com/OWNER/NAME/releases/download/TAG/<name>  a redirect to release-assets...
  /release-assets.githubusercontent.com/a/<name>       the file

The release has SHA256SUMS.sig too: DIR's own if it has one, or else SHA256SUMS signed with the
test key below, which only a test build trusts (src/SB/Core/pc/iUpdateSign.cpp).

MODE changes one thing, for the refusals the updater must make:

  normal      as above
  badsum      the file's bytes differ from its checksum (same size)
  partial     the connection closes half way through the file
  nosums      the release has no SHA256SUMS (and so no SHA256SUMS.sig)
  unsigned    the release has no SHA256SUMS.sig
  badsig      one byte of the signature in SHA256SUMS.sig is changed
  prerelease  the release says it is a pre-release
  draft       the release says it is a draft
  slow        the file comes in slowly, 64 KB a second (for a cancel or a quit part way)

Each request is printed, one line each. Only the Python standard library is used.
"""

import argparse
import hashlib
import http.server
import json
import os
import sys
import time
import urllib.parse

# --- Ed25519 (RFC 8032, section 6), signing only -------------------------------------------------
# The test key's seed is public on purpose: only a test build trusts its public key.
TEST_SEED = bytes.fromhex("980d681ef668dbc73594ff8f852acaf4171342542bc1689b08c404f344e9a9f8")
P = 2 ** 255 - 19
Q = 2 ** 252 + 27742317777372353535851937790883648493
D = -121665 * pow(121666, P - 2, P) % P


def _add(a, b):
    e, f = (a[1] - a[0]) * (b[1] - b[0]) % P, (a[1] + a[0]) * (b[1] + b[0]) % P
    g, h = 2 * a[3] * b[3] * D % P, 2 * a[2] * b[2] % P
    e, f, g, h = f - e, h - g, h + g, f + e
    return (e * f % P, g * h % P, f * g % P, e * h % P)


def _mul(s, point):
    out = (0, 1, 1, 0)
    while s:
        if s & 1:
            out = _add(out, point)
        point = _add(point, point)
        s >>= 1
    return out


def _compress(point):
    z = pow(point[2], P - 2, P)
    x, y = point[0] * z % P, point[1] * z % P
    return (y | (x & 1) << 255).to_bytes(32, "little")


def _base():
    y = 4 * pow(5, P - 2, P) % P
    xx = (y * y - 1) * pow(D * y * y + 1, P - 2, P) % P
    x = pow(xx, (P + 3) // 8, P)
    if (x * x - xx) % P:
        x = x * pow(2, (P - 1) // 4, P) % P
    if x & 1:
        x = P - x
    return (x, y, 1, x * y % P)


def _hash(data):
    return int.from_bytes(hashlib.sha512(data).digest(), "little")


def ed25519(seed, message):
    """(public key, signature)."""
    digest = hashlib.sha512(seed).digest()
    a = (int.from_bytes(digest[:32], "little") & ((1 << 254) - 8)) | (1 << 254)
    base = _base()
    public = _compress(_mul(a, base))
    r = _hash(digest[32:] + message) % Q
    big_r = _compress(_mul(r, base))
    s = (r + _hash(big_r + public + message) % Q * a) % Q
    return public, big_r + s.to_bytes(32, "little")


def signature_file(sums):
    """SHA256SUMS.sig for these bytes, by the test key (iUpdateSign.h's format)."""
    public, signature = ed25519(TEST_SEED, sums)
    return b"tssm-update-signature 1\nkey %s\ned25519 %s\n" % (public[:8].hex().encode(),
                                                                signature.hex().encode())


def files(args):
    """{name: bytes} of the release, as this mode has it."""
    out = {}
    for name in sorted(os.listdir(args.release)):
        path = os.path.join(args.release, name)
        if os.path.isfile(path):
            out[name] = open(path, "rb").read()
    if "SHA256SUMS" in out and "SHA256SUMS.sig" not in out:
        out["SHA256SUMS.sig"] = signature_file(out["SHA256SUMS"])
    if args.mode == "nosums":
        out.pop("SHA256SUMS", None)
        out.pop("SHA256SUMS.sig", None)
    if args.mode == "unsigned":
        out.pop("SHA256SUMS.sig", None)
    if args.mode == "badsig" and "SHA256SUMS.sig" in out:
        sig = bytearray(out["SHA256SUMS.sig"])
        sig[-2] = ord("1") if sig[-2] == ord("0") else ord("0")
        out["SHA256SUMS.sig"] = bytes(sig)
    return out


def release(args):
    assets = []
    for name, data in sorted(files(args).items()):
        assets.append({
            "name": name,
            "label": None,
            "state": "uploaded",
            "content_type": "application/octet-stream",
            "size": len(data),
            "digest": "sha256:" + hashlib.sha256(data).hexdigest(),
            "download_count": 0,
            "browser_download_url": "https://github.com/%s/releases/download/%s/%s"
                                    % (args.repo, args.tag, urllib.parse.quote(name)),
        })
    return {
        "tag_name": args.tag,
        "name": "TSSM Dehydrated " + args.tag.lstrip("v"),
        "draft": args.mode == "draft",
        "prerelease": args.mode == "prerelease",
        "assets": assets,
        "body": "Test release notes.",
    }


def handler(args):
    latest = "/api.github.com/repos/%s/releases/latest" % args.repo
    download = "/github.com/%s/releases/download/%s/" % (args.repo, args.tag)
    assets = "/release-assets.githubusercontent.com/a/"

    class Handler(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt, *values):
            print("%s %s" % (time.strftime("%H:%M:%S"), fmt % values), flush=True)

        def reply(self, status, body=b"", headers=()):
            self.send_response(status)
            for key, value in headers:
                self.send_header(key, value)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            path = urllib.parse.unquote(self.path.split("?", 1)[0])
            if path == latest:
                body = json.dumps(release(args), indent=2).encode()
                self.reply(200, body, [("Content-Type", "application/json; charset=utf-8")])
            elif path.startswith(download):
                name = path[len(download):]
                if name not in files(args):
                    self.reply(404)
                    return
                where = "https://release-assets.githubusercontent.com/a/%s?sp=r&sig=test" % urllib.parse.quote(name)
                self.reply(302, b"", [("Location", where)])
            elif path.startswith(assets):
                name = path[len(assets):]
                served = files(args)
                if name not in served:
                    self.reply(404)
                    return
                data = served[name]
                if args.mode == "badsum" and not name.startswith("SHA256SUMS"):
                    data = data[:-1] + bytes([data[-1] ^ 0xFF])
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(len(data)))
                self.send_header("Connection", "close")
                self.end_headers()
                if args.mode == "partial" and not name.startswith("SHA256SUMS"):
                    self.wfile.write(data[:len(data) // 2])
                    self.wfile.flush()
                    self.close_connection = True
                    return
                if args.mode == "slow" and not name.startswith("SHA256SUMS"):
                    for at in range(0, len(data), 16384):
                        self.wfile.write(data[at:at + 16384])
                        self.wfile.flush()
                        time.sleep(0.25)
                    return
                self.wfile.write(data)
            else:
                self.reply(404)

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--port", type=int, required=True)
    parser.add_argument("--release", required=True)
    parser.add_argument("--tag", default="v0.9.11")
    parser.add_argument("--repo", default="aidp2/tssm-ports")
    parser.add_argument("--mode", default="normal",
                        choices=["normal", "badsum", "partial", "nosums", "unsigned", "badsig", "prerelease",
                                 "draft", "slow"])
    args = parser.parse_args()
    server = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), handler(args))
    print("serving %s as %s %s on port %d (%s)" % (args.release, args.repo, args.tag, args.port, args.mode),
          flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())

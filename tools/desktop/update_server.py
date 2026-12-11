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

MODE changes one thing, for the refusals the updater must make:

  normal      as above
  badsum      the file's bytes differ from its checksum (same size)
  partial     the connection closes half way through the file
  nosums      the release has no SHA256SUMS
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


def release(args):
    assets = []
    for name in sorted(os.listdir(args.release)):
        path = os.path.join(args.release, name)
        if not os.path.isfile(path) or (args.mode == "nosums" and name == "SHA256SUMS"):
            continue
        data = open(path, "rb").read()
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
    files = "/release-assets.githubusercontent.com/a/"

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
                if not os.path.isfile(os.path.join(args.release, name)):
                    self.reply(404)
                    return
                where = "https://release-assets.githubusercontent.com/a/%s?sp=r&sig=test" % urllib.parse.quote(name)
                self.reply(302, b"", [("Location", where)])
            elif path.startswith(files):
                name = path[len(files):]
                full = os.path.join(args.release, name)
                if "/" in name or "\\" in name or not os.path.isfile(full):
                    self.reply(404)
                    return
                data = open(full, "rb").read()
                if args.mode == "badsum" and name != "SHA256SUMS":
                    data = data[:-1] + bytes([data[-1] ^ 0xFF])
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(len(data)))
                self.send_header("Connection", "close")
                self.end_headers()
                if args.mode == "partial" and name != "SHA256SUMS":
                    self.wfile.write(data[:len(data) // 2])
                    self.wfile.flush()
                    self.close_connection = True
                    return
                if args.mode == "slow" and name != "SHA256SUMS":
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
                        choices=["normal", "badsum", "partial", "nosums", "prerelease", "draft", "slow"])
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

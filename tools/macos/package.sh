#!/bin/sh
# Make the Mac app, a zip and a disk image of it:
#
#   package.sh BUILD-DIR FFMPEG-LIB-DIR NAME [ICON.png]
#
# BUILD-DIR holds the tssm executable, FFMPEG-LIB-DIR the dylibs
# tools/macos/build_ffmpeg.sh installed (same architectures as tssm). ICON.png is
# a square picture, 1024 px ideally; without it the icon is the 256 px picture in
# dist/pc/default_icon.ico. The app is signed ad hoc (no Apple developer ID), so
# macOS asks the player to confirm the first time it is opened (docs/MAC.md).
# Writes BUILD-DIR/NAME/TSSM Dehydrated.app, BUILD-DIR/NAME.zip and NAME.dmg.
set -eu
if [ "$#" -lt 3 ] || [ "$#" -gt 4 ]; then
    echo "Usage: $0 build-folder ffmpeg-lib-folder name [icon.png]" >&2
    exit 2
fi
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
root=$(CDPATH= cd -- "$here/../.." && pwd -P)
build=$(CDPATH= cd -- "$1" && pwd -P)
ffl=$(CDPATH= cd -- "$2" && pwd -P)
name=$3
icon=${4:-}
version=${TSSM_VERSION:-0.9.10}
title="TSSM Dehydrated"
out="$build/$name"
app="$out/$title.app"

rm -rf -- "$out" "$build/$name.zip" "$build/$name.dmg"
mkdir -p -- "$app/Contents/MacOS" "$app/Contents/Frameworks" "$app/Contents/Resources/licenses"

# --- the program and FFmpeg ---------------------------------------------------------
# An updater test build (CMake TSSM_DESKTOP_UPDATE_TEST) is never a release: it holds the
# local test server's switches and the test signing key (src/SB/Core/pc/iUpdateSign.cpp).
# TSSM_PACKAGE_UPDATER_TEST=1 packages one for tools/desktop/update_e2e.py alone.
test_key=' 70 51 d8 08 49 b1 f3 68 ee 5c 3f 17 7d 00 9e 4a 57 fd d9 16 a7 25 02 1f e9 3a 05 07 53 b4 f5 64'
if grep -aq -e TSSM_UPDATE_TEST_SERVER -e TSSM_UPDATE_TEST_AUTO "$build/tssm" ||
   od -An -v -tx1 "$build/tssm" | tr -s ' \n' '  ' | grep -q "$test_key"; then
    if [ "${TSSM_PACKAGE_UPDATER_TEST:-}" != 1 ]; then
        echo "$0: tssm is an updater test build (TSSM_DESKTOP_UPDATE_TEST), never a release" >&2
        exit 1
    fi
    echo "note: an updater test build, packaged for update_e2e.py only" >&2
fi
install -m 755 "$build/tssm" "$app/Contents/MacOS/tssm"
strip -x "$app/Contents/MacOS/tssm"
# With the helper in BUILD-DIR (a release build, -DTSSM_DESKTOP_UPDATE=ON) the app has the
# updater, whatever icon it is given.
if [ -x "$build/tssm-update" ]; then
    # The updater compares the package name's version with the program's own: they
    # must be the same (docs/DESKTOP-UPDATES.md).
    if [ "$name" != "TSSM-Dehydrated-$version-macOS" ]; then
        echo "$0: with the updater the name must be TSSM-Dehydrated-$version-macOS (TSSM_VERSION=$version)" >&2
        exit 1
    fi
    # Its end: the bytes before it can belong to the constant before it.
    if ! tr '\0' '\n' < "$build/tssm" | grep -aq "TSSM desktop update version $(printf '%s' "$version" | sed 's/\./\\./g')\$"; then
        echo "$0: tssm is not version $version (configure with -DTSSM_PC_VERSION=$version)" >&2
        exit 1
    fi
    install -m 755 "$build/tssm-update" "$app/Contents/MacOS/tssm-update"
    strip -x "$app/Contents/MacOS/tssm-update"
    install -m 644 "$root/tools/desktop/tssm-update-package" "$app/Contents/Resources/"
fi
for l in libavcodec.63 libavformat.63 libavutil.61 libswresample.7 libswscale.10; do
    cp -L "$ffl/$l.dylib" "$app/Contents/Frameworks/$l.dylib"
    chmod 755 "$app/Contents/Frameworks/$l.dylib"
    strip -x "$app/Contents/Frameworks/$l.dylib"
done
# The executable finds them through its rpath; check it is there.
otool -l "$app/Contents/MacOS/tssm" | grep -q '@executable_path/../Frameworks' || {
    echo "tssm has no @executable_path/../Frameworks rpath (configure with -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON)" >&2
    exit 1
}

# --- the icon --------------------------------------------------------------------
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
if [ -z "$icon" ]; then
    icon="$work/default-256.png"
    /usr/bin/python3 - "$root/dist/pc/default_icon.ico" "$icon" <<'EOF'
import struct, sys
d = open(sys.argv[1], 'rb').read()
best = None
for i in range(struct.unpack('<HHH', d[:6])[2]):
    w, _, _, _, _, _, size, off = struct.unpack('<BBBBHHII', d[6 + 16 * i:22 + 16 * i])
    blob = d[off:off + size]
    if blob[:4] == b'\x89PNG' and (best is None or (w or 256) > best[0]):
        best = (w or 256, blob)
open(sys.argv[2], 'wb').write(best[1])
EOF
fi
set=$work/tssm.iconset
mkdir -p "$set"
for s in 16 32 128 256 512; do
    sips -z $s $s "$icon" --out "$set/icon_${s}x${s}.png" >/dev/null
    d=$((s * 2))
    sips -z $d $d "$icon" --out "$set/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$set" -o "$app/Contents/Resources/tssm.icns"

# --- Info.plist ------------------------------------------------------------------
cat > "$app/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key>
	<string>en</string>
	<key>CFBundleDisplayName</key>
	<string>$title</string>
	<key>CFBundleName</key>
	<string>$title</string>
	<key>CFBundleExecutable</key>
	<string>tssm</string>
	<key>CFBundleIconFile</key>
	<string>tssm</string>
	<key>CFBundleIdentifier</key>
	<string>io.github.aidp2.tssm-dehydrated</string>
	<key>CFBundleInfoDictionaryVersion</key>
	<string>6.0</string>
	<key>CFBundlePackageType</key>
	<string>APPL</string>
	<key>CFBundleShortVersionString</key>
	<string>$version</string>
	<key>CFBundleVersion</key>
	<string>$version</string>
	<key>LSApplicationCategoryType</key>
	<string>public.app-category.action-games</string>
	<key>LSMinimumSystemVersion</key>
	<string>11.0</string>
	<key>NSHighResolutionCapable</key>
	<true/>
	<key>NSSupportsAutomaticGraphicsSwitching</key>
	<true/>
	<key>NSHumanReadableCopyright</key>
	<string>Unofficial, non-commercial fan project. Needs your own copy of the game.</string>
</dict>
</plist>
EOF
printf 'APPL????' > "$app/Contents/PkgInfo"
plutil -lint "$app/Contents/Info.plist" >/dev/null

# --- the GPU pipelines built ahead of play (tools/macos/collect_pipelines.sh) ---------
if [ -f "$here/gl-pipelines.txt" ]; then
    install -m 644 "$here/gl-pipelines.txt" "$app/Contents/Resources/gl-pipelines.txt"
else
    echo "note: no tools/macos/gl-pipelines.txt; the app builds its GPU pipelines in play" >&2
fi

# --- notices ---------------------------------------------------------------------
install -m 644 "$root/tools/linux/LEGAL-NOTICE.md" "$app/Contents/Resources/"
install -m 644 "$here/THIRD-PARTY-NOTICES.txt" "$app/Contents/Resources/"
for f in "$root"/tools/linux/licenses/*; do
    case "$(basename "$f")" in GCC-runtime-*) continue ;; esac
    install -m 644 "$f" "$app/Contents/Resources/licenses/"
done

# Never a private signing key: tools/update-signing/tssm_sign.cpp starts one with this line
# (split here, so that this file does not hold it).
if grep -rqF "TSSM Dehydrated update signing key (PRIV""ATE" "$out"; then
    echo "$0: a private signing key is among the package's files: it never goes in a package" >&2
    exit 1
fi
# Regular files only: an updater takes no links (docs/DESKTOP-UPDATES.md).
if [ -n "$(find "$app" -type l)" ] || [ -n "$(find "$app" -type f -links +1)" ]; then
    echo "$0: $app holds a link; the app has regular files only" >&2
    exit 1
fi

# --- ad-hoc signature: the libraries first, then the app around them ---------------
for l in "$app"/Contents/Frameworks/*.dylib; do
    codesign --force --sign - --timestamp=none "$l"
done
if [ -x "$app/Contents/MacOS/tssm-update" ]; then
    codesign --force --sign - --timestamp=none "$app/Contents/MacOS/tssm-update"
fi
codesign --force --sign - --timestamp=none "$app"
codesign --verify --strict --deep "$app"

# --- the zip and the disk image ---------------------------------------------------
install -m 644 "$root/docs/MAC.md" "$out/README.txt"
# the page README.txt links to for updates, with what to do when one goes wrong
install -m 644 "$root/docs/DESKTOP-UPDATES.md" "$out/"
# Every page README.txt links to is beside it.
for f in $(grep -o '\][(][A-Za-z0-9_.-]*[.]md' "$out/README.txt" | cut -c3- | sort -u); do
    if [ ! -f "$out/$f" ]; then
        echo "$0: README.txt links $f, which is not in the zip" >&2
        exit 1
    fi
done
install -m 644 "$root/tools/linux/LEGAL-NOTICE.md" "$here/THIRD-PARTY-NOTICES.txt" "$out/"
# RecompLauncher installs the zip and reads this beside the app, never inside it
# (that would break the signature). The disk image, dragged to Applications by
# hand, goes without it.
install -m 644 "$root/recomplauncher.json" "$out/recomplauncher.json"
(cd "$build" && ditto -c -k --norsrc --noextattr --keepParent "$name" "$name.zip")
rm -f "$out/recomplauncher.json"
ln -s /Applications "$out/Applications"
hdiutil create -quiet -volname "$title $version" -srcfolder "$out" -fs HFS+ -format UDZO -ov \
    "$build/$name.dmg"
rm -f "$out/Applications"
echo "$build/$name.zip"
echo "$build/$name.dmg"

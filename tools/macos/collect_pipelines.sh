#!/bin/sh
# Make the list of GPU pipelines the Mac app carries (Contents/Resources/gl-pipelines.txt,
# third_party/librw/src/gl/gl3pipewarm.inc): boot every level of each release's files, look
# and move around, and run the menus to gameplay once, collecting what was drawn.
#
#   collect_pipelines.sh APP GAME-FILES OUT.txt
#
# APP is a built TSSM Dehydrated.app (its own list is ignored), GAME-FILES the folder with
# xbox, gamecube and ps2 folders of your own extracted files. The three releases run at once,
# each with a home folder of its own; the lists are merged into OUT.txt. The list holds the
# port's own shader sources and render states, none of the game's data.
set -eu
if [ "$#" -ne 3 ]; then
    echo "Usage: $0 app game-files out.txt" >&2
    exit 2
fi
files=$(cd "$2" && pwd -P)
out=$3
work=$(mktemp -d)

# A copy of the app without a list, so everything is drawn as if for the first time.
cp -R "$1" "$work/app.app"
rm -f "$work/app.app/Contents/Resources/gl-pipelines.txt"
codesign --force --sign - "$work/app.app" > /dev/null 2>&1
exe="$work/app.app/Contents/MacOS/tssm"

levels() {
    find "$files/$1" -maxdepth 2 -iname '*.hip' | sed -E 's#.*/##; s#\.[hH][iI][pP]$##' |
        tr a-z A-Z | grep -E '^[A-Z][A-Z0-9][0-9][0-9]$' | sort -u
}

run() { # release home boot exit-frame buttons keys
    cfg="$2/Library/Application Support/TSSM Dehydrated/config.ini"
    if [ -n "$3" ]; then
        printf '[game]\nintro_movies = off\nboot = %s\n' "$3" > "$cfg"
    else
        printf '[game]\nintro_movies = off\n' > "$cfg"
    fi
    HOME="$2" TSSM_ASSETS="$files/$1" TSSM_EXIT_AFTER="$4" TSSM_INPUT="$5" TSSM_TEST_KEYS="$6" \
        "$exe" > "$2/run-${3:-menus}.log" 2>&1 || echo "  $1 ${3:-menus}: exit $?"
}

collect() { # release
    home="$work/$1"
    mkdir -p "$home/Library/Application Support/TSSM Dehydrated"
    # The menus, a new game's save, story1 and BB02's opening, gameplay, the pause menu.
    run "$1" "$home" "" 3500 \
        "400:start,700:a,1000:down,1100:a,1350:a,1650:a,1950:a,2150:a,2350:a,2600:x,2800:b,3050:start,3250:start" ""
    # Each level: look round, run, jump, attack, look the other way.
    for level in $(levels "$1"); do
        run "$1" "$home" "$level" 1150 "900:x,1000:b" \
            "300:l/240,560:w/150,640:space/4,740:j/200,960:d/80,1060:space/4"
    done
    echo "  $1 done"
}

for r in xbox gamecube ps2; do
    [ -d "$files/$r" ] && collect "$r" &
done
wait

# Merge, each line once, in a fixed order: recipes and sources first, then pipelines.
cat "$work"/*/Library/Application\ Support/TSSM\ Dehydrated/gl-pipelines.txt |
    LC_ALL=C sort -u > "$work/all.txt"
{
    echo "# TSSM Dehydrated: GPU pipelines built ahead of play on macOS (gl3pipewarm.inc)"
    grep '^S ' "$work/all.txt" || true
    grep '^L ' "$work/all.txt" || true
    grep -v -E '^(S|L) ' "$work/all.txt" || true
} > "$out"
echo "$out: $(grep -c -E '^[0-9a-f]' "$out") pipelines, $(grep -c '^L ' "$out") programs"
rm -rf "$work"

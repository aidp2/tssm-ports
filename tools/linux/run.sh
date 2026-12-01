#!/bin/sh
# Starts TSSM Dehydrated from this folder. Works from a terminal, a desktop
# shortcut, or as a Steam shortcut (Desktop Mode or Game Mode on a Steam Deck).
set -eu
self=$(readlink -f -- "$0" 2>/dev/null || echo "$0")
bundle=$(CDPATH= cd -- "$(dirname -- "$self")" && pwd -P)
if [ -z "${TSSM_CONFIG:-}" ]; then
    config_dir="${XDG_CONFIG_HOME:-$HOME/.config}/tssm"
    mkdir -p -- "$config_dir"
    export TSSM_CONFIG="$config_dir/config.ini"
fi
if [ ! -x "$bundle/tssm" ]; then
    chmod +x -- "$bundle/tssm" 2>/dev/null || true
fi
cd "$bundle"
exec "$bundle/tssm" "$@"

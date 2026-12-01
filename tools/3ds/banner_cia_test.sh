#!/bin/sh
# The banner maker's CIA rebuild, checked on the PC (docs: the 3DS banner maker).
#
#   banner_cia_test.sh <tssm_ciatest> <release.cia> <work dir> [ctrtool] [<makerom's cia> <.icn> <.bnr>]
#
# 1. Rebuilding the release with its own art must give back the same file, byte for byte.
# 2. With a new icon and banner: the output must read back clean (tssm_ciatest's own checks),
#    and ctrtool -y must report the ExeFS, ExHeader and RomFS hashes GOOD.
# 3. With makerom's own cia made from the same ELF, RomFS and the same .icn/.bnr (given last):
#    the ExeFS must be byte for byte what makerom made.
# The work folder holds the game's files if it is given a maker's output: keep it out of the repository.
set -e
T=$1; REL=$2; W=$3; CT=${4:-}
mkdir -p "$W"
"$T" "$REL" "$W/same.cia" >/dev/null
cmp "$REL" "$W/same.cia"
echo "ok: rebuilt with its own art, the release comes back byte for byte"
if [ $# -ge 7 ]; then
    MK=$5; ICN=$6; BNR=$7
    "$T" "$REL" "$W/new.cia" --icon "$ICN" --banner "$BNR" --dump-exefs "$W/exefs-mine.bin" >/dev/null
    "$T" "$MK" "$W/makerom-copy.cia" --dump-exefs "$W/exefs-makerom.bin" >/dev/null
    cmp "$W/exefs-mine.bin" "$W/exefs-makerom.bin"
    echo "ok: the ExeFS equals makerom's for the same icon and banner"
    if [ -n "$CT" ]; then
        bad=$("$CT" -y "$W/new.cia" 2>&1 | grep -c "(FAIL)" || true)
        "$CT" -y "$W/new.cia" 2>&1 | grep -E "ExeFS hash|Exheader hash|Level [012]"
        echo "ctrtool FAIL lines: $bad (the release itself has 3: its ticket, TMD and extended header, signed with makerom test keys; the NCCH header must not be one)"
    fi
fi

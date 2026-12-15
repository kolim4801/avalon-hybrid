#!/bin/sh
set -eu

usage() {
    printf '%s\n' 'Usage: sh tools/export-public-source.sh --out DIR [--ref REF] [--verify]' >&2
    exit 2
}

out=
ref=HEAD
verify=false
while [ "$#" -gt 0 ]; do
    case $1 in
        --out) [ "$#" -ge 2 ] && [ -n "$2" ] || usage; out=$2; shift 2 ;;
        --ref) [ "$#" -ge 2 ] && [ -n "$2" ] || usage; ref=$2; shift 2 ;;
        --verify) verify=true; shift ;;
        *) usage ;;
    esac
done
[ -n "$out" ] || usage

if [ -e "$out" ] || [ -L "$out" ]; then
    [ -d "$out" ] && [ ! -L "$out" ] || { printf 'Output is not a directory: %s\n' "$out" >&2; exit 1; }
    [ -z "$(find "$out" -mindepth 1 -maxdepth 1 -print -quit)" ] || { printf 'Output directory is not empty: %s\n' "$out" >&2; exit 1; }
else
    mkdir -p -- "$out"
fi

repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
archive=$(mktemp "${TMPDIR:-/tmp}/avalon-export.XXXXXXXX")
trap 'rm -f -- "$archive"' EXIT HUP INT TERM
git -C "$repo" archive --format=tar "$ref" > "$archive"
tar -xf "$archive" -C "$out"

if [ "$verify" = true ]; then
    forbidden=$(find "$out" \( -iname '*.pox' -o -iname '*.lvl' -o -iname '*.cnv' -o -iname '*.pak' -o -iname '*.exe' -o -iname '*.dll' -o -iname '*.mp3' -o -iname '*.wav' -o -iname '*.avi' -o -iname '*.bik' \) -print -quit)
    [ -z "$forbidden" ] || { printf 'Forbidden path in export: %s\n' "$forbidden" >&2; exit 1; }
    for required in README.md LICENSE LEGAL.md CREDITS.md THIRD_PARTY.md src/CLEAN_ROOM.md; do
        [ -f "$out/$required" ] || { printf 'Missing required file: %s\n' "$required" >&2; exit 1; }
    done
fi

git -C "$out" init -q -b main
git -C "$out" add -f --all
GIT_AUTHOR_NAME='avalon-hybrid Contributors' \
GIT_AUTHOR_EMAIL='noreply@goodoldgames.dev' \
GIT_COMMITTER_NAME='avalon-hybrid Contributors' \
GIT_COMMITTER_EMAIL='noreply@goodoldgames.dev' \
    git -C "$out" -c core.hooksPath=/dev/null commit -q -m 'Initial public source import (Mega-Avalon v1.0.3)'

#!/bin/bash
# draft_release.sh - a version's downloads as a draft on GitHub's releases page.
#
#   Tools/draft_release.sh TAG FILE...
#
# downloads.yml runs it for a tag such as v1.2.0, whose number has to be the
# game's. The text is that version's part of changelog-en.txt. Only the author
# sees a draft, can change everything in it, and publishes it.
#
# Another run for the same tag exchanges the files of a draft and leaves its
# text alone. A release that is already published it does not touch.
set -eu
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tag="$1"; shift

version="$(sed -n 's/.*p_localVersion = "\([^"]*\)".*/\1/p' "$ROOT/Blocks5/src/main.cpp")"
[ "$tag" = "v$version" ] || { echo "::error::The tag is $tag, but the game says it is $version."; exit 1; }

if draft="$(gh release view "$tag" --json isDraft --jq .isDraft 2>/dev/null)"; then
    if [ "$draft" != true ]; then
        echo "::warning::$tag is published already, so its files stay as they are."
        exit 0
    fi
    gh release upload "$tag" --clobber "$@"
    exit 0
fi

# GitHub breaks a line wherever the text does, so each point goes on one line.
notes="$(mktemp)"
tr -d '\r' < "$ROOT/Blocks5/changelog-en.txt" | awk -v title="Version $version" '
    /^Version /     { inside = ($0 == title); getline; next }
    !inside         { next }
    /^ *- / || /^$/ { if(text != "") print text; if($0 == "") print ""; text = $0; next }
                    { sub(/^ +/, ""); text = text " " $0 }
    END             { if(text != "") print text }' > "$notes"
[ -s "$notes" ] || { echo "::error::changelog-en.txt has nothing about $version."; exit 1; }

gh release create "$tag" --draft --verify-tag --title "Blocks 5 $version" --notes-file "$notes" "$@"

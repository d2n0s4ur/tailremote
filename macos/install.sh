#!/bin/bash
set -eu
cd "$(dirname "$0")"
./build.sh
app="$HOME/Applications/PeerSeat.app"
mkdir -p "$HOME/Applications"
if [[ -e "$app" ]] && [[ "$(defaults read "$app/Contents/Info" CFBundleIdentifier)" != io.github.d2n0s4ur.peerseat ]]; then
    echo "Another app occupies $app." >&2
    exit 1
fi
rsync -a --delete .build/PeerSeat.app/ "$app/"
codesign --verify --deep --strict "$app"

cli_target="$app/Contents/MacOS/PeerSeat"
if [[ -d /opt/homebrew/bin && -w /opt/homebrew/bin ]]; then
    ln -sf "$cli_target" /opt/homebrew/bin/peerseat
    printf 'Installed %s (CLI: /opt/homebrew/bin/peerseat)\n' "$app"
else
    mkdir -p "$HOME/.local/bin"
    ln -sf "$cli_target" "$HOME/.local/bin/peerseat"
    printf 'Installed %s (CLI: %s/.local/bin/peerseat)\n' "$app" "$HOME"
fi

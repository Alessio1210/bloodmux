#!/bin/sh
# Exercise the WSL side of the launcher without Windows or network access.
set -eu
export HOME=$(mktemp -d)
trap 'rm -rf "$HOME"' EXIT
version=$(sed -n 's/^ version: "\([^"]*\)"/\1/p' package.blood)
target="$HOME/.local/share/bloodmux/winget/bloodmux"
sh packaging/install-wsl.sh "$version" < bloodmux
cmp bloodmux "$target"
# A newer :update installation must survive restarting an older launcher.
sh packaging/install-wsl.sh 0.1.0 </dev/null
if sh packaging/install-wsl.sh 99.0.0 </dev/null; then exit 1; fi
cmp bloodmux "$target"
echo "WSL install, downgrade prevention and failed replacement passed"

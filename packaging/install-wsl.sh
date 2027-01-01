set -eu
test "$(uname -m)" = x86_64
dir="$HOME/.local/share/bloodmux/winget"
mkdir -p "$dir"
cd "$dir"
if test -x ./bloodmux; then
    current=$(./bloodmux --version 2>&1 | awk '/^Bloodmux / {print $2}')
    if test -n "$current" && test "$(printf '%s\n' "$current" "$1" | sort -V | tail -1)" = "$current"; then
        cat >/dev/null
        exit 0
    fi
fi
tmp=$(mktemp ./install.XXXXXXXX)
trap 'rm -f "$tmp"' EXIT
cat > "$tmp"
chmod 755 "$tmp"
"$tmp" --version 2>&1 | grep -F "Bloodmux $1 " >/dev/null
mv -fT "$tmp" bloodmux

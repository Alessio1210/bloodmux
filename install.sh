#!/bin/sh
# Install the pinned Linux release without root or changes to shell startup files.
set -eu

fail() { printf '%s\n' "bloodmux: $*" >&2; exit 1; }

install_bloodmux() {
    version=0.2.0
    digest=e0320f88c4be22a02faf41afad596a54c9fe4ee59e0547a716007570c55a4f32
    release="bloodmux-v$version-linux-x86_64"
    url="https://github.com/Alessio1210/bloodmux/releases/download/v$version"
    bin="${HOME:?HOME must be set}/.local/bin"
    [ "$(uname -s)-$(uname -m)" = Linux-x86_64 ] || fail 'Requires x86-64 Linux. On Windows use WSL.'
    for cmd in bash curl tar sha256sum mktemp readlink cmp; do
        command -v "$cmd" >/dev/null || fail "Install $cmd first."
    done
    mkdir -p "$bin"
    # Stage beside the destination so renaming the binary is atomic.
    stage=$(mktemp -d "$bin/.bloodmux.XXXXXXXX")
    trap 'rm -rf -- "$stage"' EXIT
    trap 'exit 1' HUP INT TERM
    curl -fsSL --proto '=https' --proto-redir '=https' --retry 2 \
        "$url/$release.tar.gz" -o "$stage/archive"
    (cd "$stage" && printf '%s  archive\n' "$digest" | sha256sum -c -)
    tar -xzf "$stage/archive" -C "$stage" "$release/bloodmux"
    exe="$stage/$release/bloodmux"
    chmod 755 "$exe"
    "$exe" --version || fail 'Check glibc >= 2.38 and libvterm.so.0 (libvterm0 on Ubuntu, libvterm on Arch).'
    if [ -L "$bin/bloodmux" ] || { [ -e "$bin/bloodmux" ] && ! cmp -s "$exe" "$bin/bloodmux"; }; then
        fail "Existing $bin/bloodmux differs. Move it aside or use its original update method."
    fi
    if [ -L "$bin/bmux" ] || [ -e "$bin/bmux" ]; then
        [ "$(readlink "$bin/bmux")" = bloodmux ] || fail "Refusing to replace $bin/bmux."
    fi
    if [ ! -e "$bin/bloodmux" ]; then mv -T "$exe" "$bin/bloodmux"; fi
    if [ ! -L "$bin/bmux" ]; then ln -s bloodmux "$bin/bmux"; fi
    printf 'Installed Bloodmux %s. Run %s/bmux\n' "$version" "$bin"
    case ":$PATH:" in
        *":$bin:"*) ;;
        *) echo 'To use bmux by name, run export PATH="$HOME/.local/bin:$PATH"' ;;
    esac
}

install_bloodmux

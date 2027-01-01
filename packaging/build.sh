#!/bin/sh
# Run from the repository root after building the release binary.
set -eu
version=$(sed -n 's/^ version: "\([^"]*\)"/\1/p' package.blood)
test -n "$version"
./bloodmux --version 2>&1 | grep -F "Bloodmux $version "
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
name=bloodmux-v$version-linux-x86_64
mkdir -p dist "$stage/$name"
cp -r bloodmux config.example docs README.md LICENSE assets "$stage/$name/"
ln -s bloodmux "$stage/$name/bmux"
tar -C "$stage" -czf "dist/$name.tar.gz" "$name"
cp packaging/launcher_windows.go packaging/install-wsl.sh bloodmux "$stage"
exe=bmux-v$version-windows-x64-wsl.exe
GOOS=windows GOARCH=amd64 CGO_ENABLED=0 go build -trimpath -ldflags "-s -w -X main.version=$version" -o "dist/$exe" "$stage/launcher_windows.go"
cd dist
sha256sum "$name.tar.gz" "$exe" > SHA256SUMS
hash=$(sha256sum "$exe" | cut -d' ' -f1)
cat > Alessio1210.Bloodmux.yaml <<MANIFEST
PackageIdentifier: Alessio1210.Bloodmux
PackageVersion: $version
PackageLocale: en-US
Publisher: Alessio1210
PackageName: Bloodmux
License: MIT
ShortDescription: Terminal multiplexer for coding agents and Neovim. Requires x64 WSL with libvterm.
PackageUrl: https://github.com/Alessio1210/bloodmux
InstallerType: portable
Commands:
  - bmux
Installers:
  - Architecture: x64
    InstallerUrl: https://github.com/Alessio1210/bloodmux/releases/download/v$version/$exe
    InstallerSha256: $hash
ManifestType: singleton
ManifestVersion: 1.9.0
MANIFEST

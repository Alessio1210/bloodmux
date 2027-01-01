# WinGet and WSL

The Windows x64 launcher uses the default WSL distribution. It needs a Linux
x86-64 environment with glibc 2.38 or newer and libvterm.so.0. On Ubuntu
24.04 in WSL, install the runtime with `sudo apt install libvterm0`.
Install Neovim, Git and any agents inside WSL too.

## Install from a release

Once a release includes the launcher and its matching manifest, download
`Alessio1210.Bloodmux.yaml`. From that directory in PowerShell, run

```powershell
winget install --manifest .\Alessio1210.Bloodmux.yaml
bmux
```

Local manifests may require an administrator to enable
`winget settings --enable LocalManifestFiles`. See Microsoft's
[WinGet install options](https://learn.microsoft.com/en-us/windows/package-manager/winget/install).
There is no public WinGet catalog listing yet.

The launcher installs the bundled Linux executable into
`~/.local/share/bloodmux/winget` in WSL. It preserves newer versions
installed via `:update`. Config and projects use Linux paths. For PowerShell
tabs, install PowerShell inside WSL and set `shell = pwsh` in `:config`.
Removing the launcher leaves the Linux files and project data intact.

## Build and validate

On Linux x86-64, run `BLOOD_CPU=generic make package` with Go installed.
The release archive, Windows launcher, WinGet manifest and SHA256SUMS
are in `dist/`. The installer URL points to the corresponding GitHub release.
Before publishing, validate the manifest on Windows with
`winget validate --manifest .\Alessio1210.Bloodmux.yaml` and test the
launcher against a configured WSL distribution. For local install testing,
serve the executable at a test URL and change InstallerUrl in a copy of the
manifest. Keep the SHA-256 intact.

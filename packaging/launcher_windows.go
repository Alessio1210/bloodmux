// WinGet portable bridge. Bloodmux itself runs in the default x64 WSL distro.
package main

import (
	"bytes"
	_ "embed"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
)

//go:embed bloodmux
var binary []byte

//go:embed install-wsl.sh
var install string

var version string

func run(input *bytes.Reader, args ...string) error {
	path := filepath.Join(os.Getenv("SystemRoot"), "System32", "wsl.exe")
	cmd := exec.Command(path, append([]string{"--exec", "/bin/sh", "-c"}, args...)...)
	cmd.Stdin, cmd.Stdout, cmd.Stderr = os.Stdin, os.Stdout, os.Stderr
	if input != nil {
		cmd.Stdin = input
	}
	return cmd.Run()
}

func main() {
	if err := run(bytes.NewReader(binary), install, "bmux", version); err != nil {
		fmt.Fprintln(os.Stderr, "Bloodmux requires a default x86-64 WSL distro with glibc 2.38+ and libvterm.so.0.", err)
		os.Exit(1)
	}
	args := []string{`exec "$HOME/.local/share/bloodmux/winget/bloodmux" "$@"`, "bmux"}
	if err := run(nil, append(args, os.Args[1:]...)...); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

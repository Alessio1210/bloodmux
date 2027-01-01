// Run in a dedicated PTY so the server keeps servicing existing sessions.
// The running server keeps its inode. :upgrade performs the separate handoff.
static void download_update(void) {
  const char script[] =
      "set -eu\n"
      "trap 'status=$?; if [ \"$status\" != 0 ]; then echo Update failed; fi; "
      "echo Press Enter to close; read -r answer || :' EXIT\n"
      "target=$1; current=$2\n"
      "test \"$(uname -m)\" = x86_64 || { echo Unsupported architecture; exit 1; }\n"
      "test -f \"$target\" && test -w \"$target\" || { echo Install in a writable location; exit 1; }\n"
      "dir=$(mktemp -d -- \"$target.update.XXXXXXXX\")\n"
      "(trap 'rm -rf -- \"$dir\"' EXIT; cd \"$dir\"\n"
      "get() { curl -q --proto =https --max-time 120 -fsSL \"https://github.com/Alessio1210/bloodmux/releases/latest/download/$1\" -o \"$1\"; }\n"
      "echo Checking GitHub releases...\n"
      "get SHA256SUMS\n"
      "entry=$(grep -E '^[[:xdigit:]]{64}  bloodmux-v[0-9]+[.][0-9]+[.][0-9]+-linux-x86_64[.]tar[.]gz$' SHA256SUMS)\n"
      "set -- $entry; test $# = 2; file=$2; name=${file%.tar.gz}\n"
      "version=${name#bloodmux-v}; version=${version%-linux-x86_64}\n"
      "if [ \"$(printf '%s\\n' \"$current\" \"$version\" | sort -V | tail -1)\" = \"$current\" ]; then echo Already up to date; exit 0; fi\n"
      "echo Install Bloodmux \"$version\" over \"$target\"? '[y/N]'\n"
      "read -r answer; [ \"$answer\" = y ] || exit 0\n"
      "get \"$file\"\n"
      "printf '%s\\n' \"$entry\" | sha256sum -c -\n"
      "tar -xOzf \"$file\" \"$name/bloodmux\" > new; chmod 755 new\n"
      "./new --version 2>&1 | grep -F \"Bloodmux $version \"\n"
      "mv -fT new \"$target\"\n"
      "echo Installed. Run :upgrade to switch the running server.\n"
      ")\n";
  execl("/bin/sh", "sh", "-c", script, "bloodmux-update", executable,
        "0.2.0", NULL);
  _exit(127);
}

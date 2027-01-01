# Try Bloodmux in a disposable project

Use a Linux x86-64 terminal at least 80 columns wide and 18 rows tall. You need Git, Bash, glibc 2.38+ and libvterm.so.0. On Ubuntu 24.04 the runtime package is `libvterm0`. Use a fresh terminal outside Bloodmux.

## Start a private test session

Download the Linux archive and SHA256SUMS from [v0.2.0](https://github.com/Alessio1210/bloodmux/releases/tag/v0.2.0). In their directory, run the following in Bash. This uses a temporary home. It leaves your normal session and config alone.

```bash
(
  set -e
  grep '  bloodmux-v0.2.0-linux-x86_64.tar.gz$' SHA256SUMS | sha256sum -c -
  demo=$(mktemp -d)
  echo "Temporary demo folder: $demo"
  tar xzf bloodmux-v0.2.0-linux-x86_64.tar.gz -C "$demo"
  export HOME="$demo" PATH="$demo/bloodmux-v0.2.0-linux-x86_64:$PATH"
  unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_STATE_HOME XDG_CACHE_HOME
  mkdir -p "$HOME/.config/bloodmux" "$HOME/demo"
  printf 'agent = cat\nshell = /bin/bash\n' > "$HOME/.config/bloodmux/config"
  cd "$HOME/demo"
  git init -q
  echo hello > hello.txt
  git add hello.txt
  git -c user.name=Tester -c user.email=test@example.invalid commit -qm init
  bmux
)
```

## Try three things

Press **Ctrl+b**, release both keys, then press the next key.

1. **Keep a shell running.** Press **o**, type `~/demo` and press **Enter**. Run `echo $$`. Use **Ctrl+b +** to split and **Ctrl+Left** to move the divider. Press **Ctrl+b h**, reopen **demo**, then focus the left pane with **Ctrl+b Left**. Run `echo $$` again. The process ID should match.
2. **Send a draft.** Press **Ctrl+b :**, type `agent` and press **Enter**. The new tab runs `cat` as a stand-in. Press **Ctrl+b 1** and run `bmux send "Check hello.txt"`. Return with **Ctrl+b 2**. The text should be waiting for Enter. Press **Ctrl+c** to close the stand-in.
3. **Review a change.** In a shell, run `echo world >> hello.txt`. Press **Ctrl+b g**, then **Enter**. Look for a green `+world`. Press **q** twice to return.

Run `exit` in both shells, then **q** on the empty dashboard. The temporary directory stays at the path printed above. Remove just that folder when you are done.

[Where did you get stuck?](https://github.com/Alessio1210/bloodmux/discussions/4) A step number and your terminal name are enough. Please omit private paths and code.

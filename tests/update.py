"""Use a fake GitHub download and isolated executable. Never update the host."""
import hashlib
import os
import shutil
import tarfile

import git_agents as g


def update(home):
    original = g.binary
    installed = home / 'bin/bloodmux'
    shutil.copy(original, installed)
    g.binary = installed
    try:
        stub = home / 'bin/curl'
        stub.write_text('#!/bin/sh\nfor name do :; done\ncp "$HOME/$name" "$name"\n')
        stub.chmod(0o755)
        name = 'bloodmux-v0.3.0-linux-x86_64'
        new = home / 'next'
        new.write_text('#!/bin/sh\necho "Bloodmux 0.3.0 test" >&2\n')
        archive = home / (name + '.tar.gz')
        with tarfile.open(archive, 'w:gz') as tar:
            tar.add(new, name + '/bloodmux')
        checksum = hashlib.sha256(archive.read_bytes()).hexdigest()
        t = g.Terminal(home)
        for digest, answer in [('0'*64, 'y'), (checksum, 'n'), (checksum, 'y')]:
            (home / 'SHA256SUMS').write_text(f'{digest}  {archive.name}\n')
            t.send(':update\r')
            t.expect('Install Bloodmux')
            t.send(answer + '\r')
            t.expect('Press Enter to close')
            t.send('\r')
            t.expect('↑↓ select')
            expected = new if answer == 'y' and digest == checksum else original
            assert installed.read_bytes() == expected.read_bytes()
            assert not list(installed.parent.glob('*.update.*'))
        t.send('q')
        os.waitpid(t.pid, 0)
    finally:
        g.binary = original


g.sandbox(update)
print('Update checksum, cancellation and install passed')

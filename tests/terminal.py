"""Exercise cooked-terminal input with a kernel-console TERM and xterm."""

import errno
import os
from pathlib import Path
import pty
import select
import subprocess
import sys
import time

binary, fixture, directory = sys.argv[1:]
for term in ("linux", "xterm-256color"):
    master, slave = pty.openpty()
    dest = Path(directory) / f"terminal-{term}.txt"
    command = subprocess.Popen(
        [binary],
        stdin=slave,
        stdout=slave,
        stderr=slave,
        env={**os.environ, "TERM": term},
    )
    os.close(slave)
    try:
        os.write(master, f"{fixture}\n1\n{dest}\n".encode())
        messages = bytearray()
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            if not select.select([master], [], [], 0.1)[0]:
                continue
            try:
                data = os.read(master, 8192)
            except OSError as exc:
                if exc.errno == errno.EIO:
                    break
                raise
            if not data:
                break
            messages.extend(data)
        assert command.wait(timeout=2) == 0, messages.decode(errors="replace")
        assert b"Input file" in messages and b"Output file" in messages, messages
        assert "Word café" in dest.read_text()
    finally:
        if command.poll() is None:
            command.kill()
            command.wait()
        os.close(master)

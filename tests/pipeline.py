"""Pipeline edges: a closed consumer and signals during a named conversion."""

import os
from pathlib import Path
import signal
import subprocess
import sys
import time

binary, fixture_dir, directory = sys.argv[1:]
fixtures = Path(fixture_dir)
work = Path(directory)
word = fixtures / "word.docx"


def temps():
    return sorted(p.name for p in work.iterdir() if p.name.startswith(".tam-glot-"))


def closed_consumer():
    """A reader that went away must fail the write promptly, not hang."""
    read_fd, write_fd = os.pipe()
    os.close(read_fd)
    process = subprocess.Popen(
        [binary, str(word)],
        stdout=write_fd,
        stderr=subprocess.PIPE,
    )
    os.close(write_fd)
    _, err = process.communicate(timeout=10)
    assert process.returncode == 1, (process.returncode, err)
    assert b"Broken pipe" in err, err
    assert not temps(), temps()


def interrupted(signo):
    """A signal while waiting for input must be quiet and leave files alone."""
    dest = work / f"signal-{signo}.txt"
    dest.write_text("keep\n")
    read_fd, write_fd = os.pipe()
    process = subprocess.Popen(
        [binary, "-o", str(dest), "-"],
        stdin=read_fd,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
    )
    os.close(read_fd)
    try:
        time.sleep(0.3)
        process.send_signal(signo)
        _, err = process.communicate(timeout=10)
    finally:
        os.close(write_fd)
    assert process.returncode == 128 + signo, (process.returncode, err)
    assert dest.read_text() == "keep\n"
    assert b"Interrupted system call" not in err, err
    assert b"cannot publish" not in err, err
    assert not temps(), temps()


closed_consumer()
interrupted(signal.SIGINT)
interrupted(signal.SIGTERM)

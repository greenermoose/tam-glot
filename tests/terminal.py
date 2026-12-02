"""Exercise the interactive prompt with a kernel-console TERM and xterm."""

import errno
import os
from pathlib import Path
import pty
import select
import signal
import subprocess
import sys
import time

binary, fixture_dir, directory = sys.argv[1:]
fixtures = Path(fixture_dir)
work = Path(directory)
word = fixtures / "word.docx"
pages = fixtures / "pages.pdf"


class Session:
    """One tam-glot prompt attached to a pseudo-terminal."""

    def __init__(self, term, cwd):
        self.master, slave = pty.openpty()
        self.process = subprocess.Popen(
            [binary],
            stdin=slave,
            stdout=slave,
            stderr=slave,
            env={**os.environ, "TERM": term},
            cwd=cwd,
        )
        os.close(slave)
        self.output = bytearray()
        self.closed = False

    def __enter__(self):
        return self

    def __exit__(self, *unused):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()
        os.close(self.master)

    def send(self, text):
        os.write(self.master, text.encode())

    def _read(self, timeout):
        if self.closed:
            return False
        if not select.select([self.master], [], [], timeout)[0]:
            return False
        try:
            data = os.read(self.master, 8192)
        except OSError as exc:
            if exc.errno == errno.EIO:
                self.closed = True
                return False
            raise
        if not data:
            self.closed = True
            return False
        self.output.extend(data)
        return True

    def wait_for(self, needle, timeout=10):
        deadline = time.monotonic() + timeout
        while needle.encode() not in self.output:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            self._read(min(remaining, 0.1))
        assert needle.encode() in self.output, self.text()

    def finish(self, timeout=10):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.closed and self.process.poll() is not None:
                break
            self._read(0.1)
        return self.process.wait(timeout=2)

    def text(self):
        return self.output.decode(errors="replace")


def success(term):
    dest = work / f"terminal-{term}.txt"
    with Session(term, work) as session:
        session.send(f"{word}\n1\n{dest}\n")
        code = session.finish()
    text = session.text()
    assert code == 0, text
    assert "Input file" in text and "Output file" in text, text
    assert "Word café" in dest.read_text()


def correction():
    dest = work / "corrected.txt"
    with Session("xterm-256color", work) as session:
        session.send(f"{work / 'missing.docx'}\n{word}\n9\n1\n{dest}\n")
        code = session.finish()
    text = session.text()
    assert code == 0, text
    assert text.count("Input file:") >= 2, text
    assert text.count("Output format [1]:") >= 2, text
    assert "cannot read" in text, text
    assert "Choose 1-5" in text, text
    assert "Word café" in dest.read_text()


def eof_input():
    with Session("linux", work) as session:
        session.wait_for("Input file: ")
        session.send("\x04")
        code = session.finish()
    assert code == 0, session.text()


def eof_format():
    with Session("linux", work) as session:
        session.send(f"{word}\n")
        session.wait_for("Output format [1]: ")
        session.send("\x04")
        code = session.finish()
    assert code == 0, session.text()


def eof_output():
    with Session("linux", work) as session:
        session.send(f"{word}\n1\n")
        session.wait_for("Output file [")
        session.send("\x04")
        code = session.finish()
    assert code == 0, session.text()


def interrupt_input():
    with Session("linux", work) as session:
        session.wait_for("Input file: ")
        time.sleep(0.15)
        session.process.send_signal(signal.SIGINT)
        code = session.finish()
    assert code == 128 + signal.SIGINT, session.text()
    assert "Interrupted system call" not in session.text(), session.text()


def interrupt_output():
    with Session("xterm-256color", work) as session:
        session.send(f"{word}\n1\n")
        session.wait_for("Output file [")
        time.sleep(0.15)
        session.process.send_signal(signal.SIGINT)
        code = session.finish()
    assert code == 128 + signal.SIGINT, session.text()
    assert "Interrupted system call" not in session.text(), session.text()


def overwrite():
    dest = work / "confirm.txt"
    dest.write_text("original\n")
    replacement = work / "confirm-new.txt"
    with Session("xterm-256color", work) as session:
        session.send(f"{word}\n1\n{dest}\nn\n{replacement}\n")
        code = session.finish()
    text = session.text()
    assert code == 0, text
    assert "Overwrite? [y/N]" in text, text
    assert dest.read_text() == "original\n"
    assert "Word café" in replacement.read_text()

    with Session("xterm-256color", work) as session:
        session.send(f"{word}\n1\n{dest}\ny\n")
        code = session.finish()
    assert code == 0, session.text()
    assert "Word café" in dest.read_text()


def pdf_default():
    source = work / "copy.pdf"
    source.write_bytes(pages.read_bytes())
    dest = work / "copy-out.pdf"
    with Session("xterm-256color", work) as session:
        session.send(f"{source}\n5\n\n")
        code = session.finish()
    text = session.text()
    assert code == 0, text
    assert str(dest) in text, text
    assert dest.exists(), text
    assert source.read_bytes() == pages.read_bytes()


def pdf_terminal():
    source = work / "pdf-source.pdf"
    source.write_bytes(pages.read_bytes())
    dest = work / "pdf-file.pdf"
    with Session("xterm-256color", work) as session:
        session.send(f"{source}\n5\n-\n{dest}\n")
        code = session.finish()
    text = session.text()
    assert code == 0, text
    assert "Choose a file for binary PDF output." in text, text
    assert dest.exists(), text


def paths():
    spaced = work / "space name.docx"
    spaced.write_bytes(word.read_bytes())
    out = work / "space out.txt"
    with Session("linux", work) as session:
        session.send(f"{spaced}\n1\n{out}\n")
        code = session.finish()
    assert code == 0, session.text()
    assert "Word café" in out.read_text()

    relative = work / "relative out.txt"
    with Session("linux", work) as session:
        session.send("space name.docx\n1\nrelative out.txt\n")
        code = session.finish()
    assert code == 0, session.text()
    assert "Word café" in relative.read_text()

    hyphen = work / "-dash.docx"
    hyphen.write_bytes(word.read_bytes())
    with Session("linux", work) as session:
        session.send("-dash.docx\n1\n-dash.txt\n")
        code = session.finish()
    assert code == 0, session.text()
    assert "Word café" in (work / "-dash.txt").read_text()


for term in ("linux", "xterm-256color"):
    success(term)
correction()
eof_input()
eof_format()
eof_output()
interrupt_input()
interrupt_output()
overwrite()
pdf_default()
pdf_terminal()
paths()

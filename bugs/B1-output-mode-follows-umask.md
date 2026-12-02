# B1: Published files ignored the umask

- **Status:** Fix available
- **Severity:** medium
- **Affected versions:** 0.1.0
- **Fixed in:** 0.1.1
- **Reported:** 2026-12-02, by Fred during the 0.1.1 slice
- **Found by:** opencode while probing the 0.1.0 build

## What happens

A named output was always mode 0600. `mkstemp` creates its file as
0600 and nothing changed it afterwards, so a document intended to be
shared was readable only by its author.

## What should happen

The published file gets `0666` masked by the caller's umask, as a
normal `open` with mode 0666 would: 0644 under umask 022 and 0600
under 077.

## Steps to reproduce

    umask 022
    tam-glot word.docx -o word.txt
    stat -c '%a' word.txt        # 0.1.0 prints 600

## Cause

`output_file` used the descriptor from `mkstemp` without calling
`fchmod`.

## Fix and verification

`output_file` reads the umask once with `umask(0)` and restores it,
then applies `0666 & ~umask` with `fchmod` before writing.

`tests/check.sh` checks 0644 under 022, 0600 under 077 and 0664 under
002. Verified in the 0.1.1 build once Fred has accepted it.

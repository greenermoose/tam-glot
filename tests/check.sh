#!/bin/sh
set -eu
glot=$(realpath "$1")
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT HUP INT TERM
fail() { printf '%s\n' "$*" >&2; exit 1; }

fixtures=$here/fixtures
for case in word.docx deck.ppt deck.pptx pages.pdf; do
    for kind in txt md html css pdf; do
        out=$tmp/$case.$kind
        "$glot" "$fixtures/$case" -o "$out" 2>"$tmp/diagnostics" ||
            { cat "$tmp/diagnostics" >&2; fail "$case -> $kind"; }
        test -s "$out"
    done
    awk '/^<style>$/ { inside=1; next } /^<\/style>$/ { inside=0 } inside' \
        "$tmp/$case.html" > "$tmp/inline"
    cmp "$tmp/inline" "$tmp/$case.css"
done
grep -Eq 'Word café' "$tmp/word.docx.txt"
grep -Eq 'First slide content' "$tmp/deck.ppt.txt"
grep -Eq 'Second slide' "$tmp/deck.ppt.txt"
cmp "$tmp/deck.ppt.txt" "$tmp/deck.pptx.txt"
"$glot" -f pptx "$fixtures/deck.pptx" | cmp - "$tmp/deck.pptx.txt"
if "$glot" -f docx "$fixtures/deck.pptx" >"$tmp/empty" 2>"$tmp/err"; then
    fail "PPTX accepted as DOCX"
fi
test ! -s "$tmp/empty"
grep -Eq 'Slides café' "$tmp/pages.pdf.txt"
grep -Fq '<strong>this &amp; that</strong>' "$tmp/word.docx.html"
grep -Fq 'data:image/png;base64,' "$tmp/word.docx.html"
grep -Fq 'top:36.000pt;width:576.000pt;height:72.000pt' "$tmp/deck.ppt.css"
grep -Fq '| Pears | 12 |' "$tmp/word.docx.md"
cmp "$fixtures/pages.pdf" "$tmp/pages.pdf.pdf"
"$glot" --stylesheet word.css -t html "$fixtures/word.docx" >"$tmp/linked" 2>"$tmp/err"
grep -Fq '<link rel="stylesheet" href="word.css">' "$tmp/linked"
if grep -Eq 'javascript:|<style>' "$tmp/linked"; then fail "unsafe or duplicate styling"; fi
"$glot" -t txt <"$fixtures/word.docx" >"$tmp/piped" 2>"$tmp/err"
cmp "$tmp/piped" "$tmp/word.docx.txt"
grep -Eq 'unsafe DOCX link' "$tmp/err"
if "$glot" --strict "$fixtures/word.docx" -o "$tmp/strict.txt" 2>"$tmp/err"; then
    fail "strict conversion was accepted"
else
    test "$?" = 3
fi
test ! -e "$tmp/strict.txt"
printf 'input remains\n' >"$tmp/existing.txt"
if "$glot" "$fixtures/word.docx" -o "$tmp/existing.txt" 2>"$tmp/err"; then
    fail "existing destination was overwritten"
fi
grep -qx 'input remains' "$tmp/existing.txt"
"$glot" --force "$fixtures/word.docx" -o "$tmp/existing.txt" 2>"$tmp/err"
cmp "$tmp/existing.txt" "$tmp/word.docx.txt"
cp "$fixtures/pages.pdf" "$tmp/same.pdf"
ln "$tmp/same.pdf" "$tmp/hard.pdf"
if "$glot" --force "$tmp/same.pdf" -o "$tmp/hard.pdf" 2>"$tmp/err"; then
    fail "aliased input was overwritten"
fi
cmp "$fixtures/pages.pdf" "$tmp/same.pdf"
for file in "$fixtures"/word.docx "$fixtures"/deck.ppt "$fixtures"/deck.pptx "$fixtures"/pages.pdf; do
    dd if="$file" of="$tmp/malformed" bs=48 count=1 status=none
    if "$glot" "$tmp/malformed" >"$tmp/empty" 2>"$tmp/err"; then
        fail "accepted truncated file $file"
    fi
    test ! -s "$tmp/empty"
done

# Paths with spaces, and a leading-hyphen operand after --.
mkdir "$tmp/spaces dir"
"$glot" "$fixtures/word.docx" -o "$tmp/spaces dir/spaced out.txt" 2>"$tmp/err"
grep -Eq 'Word café' "$tmp/spaces dir/spaced out.txt"
cp "$fixtures/word.docx" "$tmp/-dash.docx"
( cd "$tmp" && "$glot" -t txt -- -dash.docx >"$tmp/dash.txt" 2>"$tmp/err" )
grep -Eq 'Word café' "$tmp/dash.txt"

# stdout carries document bytes only; diagnostics stay on stderr.
"$glot" "$fixtures/word.docx" >"$tmp/pure.txt" 2>"$tmp/diagnostics"
cmp "$tmp/pure.txt" "$tmp/word.docx.txt"
grep -q 'unsafe DOCX link' "$tmp/diagnostics"
"$glot" -t pdf "$fixtures/pages.pdf" >"$tmp/pure.pdf" 2>"$tmp/diagnostics"
cmp "$tmp/pure.pdf" "$fixtures/pages.pdf"
test ! -s "$tmp/diagnostics"

# Missing, unreadable and directory inputs.
if "$glot" "$tmp/absent.docx" -o "$tmp/absent.txt" 2>"$tmp/err"; then
    fail "missing input was accepted"
fi
test ! -e "$tmp/absent.txt"
grep -q 'cannot read input' "$tmp/err"
if [ "$(id -u)" != 0 ]; then
    cp "$fixtures/word.docx" "$tmp/unreadable.docx"
    chmod 000 "$tmp/unreadable.docx"
    if "$glot" "$tmp/unreadable.docx" -o "$tmp/unreadable.txt" 2>"$tmp/err"; then
        fail "unreadable input was accepted"
    fi
    chmod 600 "$tmp/unreadable.docx"
    grep -q 'cannot read input' "$tmp/err"
fi
if "$glot" "$fixtures" -o "$tmp/dirinput.txt" 2>"$tmp/err"; then
    fail "directory input was accepted"
fi
grep -q 'Is a directory' "$tmp/err"

# Impossible destinations.
if "$glot" "$fixtures/word.docx" -o "$tmp/missing/dir/out.txt" 2>"$tmp/err"; then
    fail "missing parent was accepted"
fi
grep -q 'cannot publish output' "$tmp/err"
if [ "$(id -u)" != 0 ]; then
    mkdir "$tmp/readonly"
    chmod 500 "$tmp/readonly"
    if "$glot" "$fixtures/word.docx" -o "$tmp/readonly/out.txt" 2>"$tmp/err"; then
        fail "non-writable directory was accepted"
    fi
    chmod 700 "$tmp/readonly"
fi
mkdir "$tmp/destdir"
if "$glot" -t txt "$fixtures/word.docx" -o "$tmp/destdir" 2>"$tmp/err"; then
    fail "directory destination was accepted"
fi
test -d "$tmp/destdir"

# An existing destination survives strict and malformed failures.
printf 'keep strict\n' >"$tmp/strict.txt"
if "$glot" --strict "$fixtures/word.docx" -o "$tmp/strict.txt" 2>"$tmp/err"; then
    fail "strict existing destination was accepted"
else
    test "$?" = 3
fi
grep -qx 'keep strict' "$tmp/strict.txt"
dd if="$fixtures/pages.pdf" of="$tmp/malformed2" bs=48 count=1 status=none
printf 'keep malformed\n' >"$tmp/malformed.txt"
if "$glot" "$tmp/malformed2" -o "$tmp/malformed.txt" 2>"$tmp/err"; then
    fail "malformed existing destination was accepted"
fi
grep -qx 'keep malformed' "$tmp/malformed.txt"

# Symlink, hardlink, ./-spelled and stdin-redirection aliases of the input.
cp "$fixtures/pages.pdf" "$tmp/alias.pdf"
ln -s alias.pdf "$tmp/sym.pdf"
ln "$tmp/alias.pdf" "$tmp/hard2.pdf"
for target in "$tmp/alias.pdf" "$tmp/sym.pdf" "$tmp/hard2.pdf" "$tmp/./alias.pdf"; do
    if "$glot" --force -t pdf "$tmp/alias.pdf" -o "$target" 2>"$tmp/err"; then
        fail "aliased destination $target was accepted"
    fi
    grep -q 'output must differ from the input' "$tmp/err"
done
cmp "$fixtures/pages.pdf" "$tmp/alias.pdf"
test -L "$tmp/sym.pdf"
test -e "$tmp/hard2.pdf"
if "$glot" -t pdf -o "$tmp/alias.pdf" <"$tmp/alias.pdf" 2>"$tmp/err"; then
    fail "stdin-redirection alias was accepted"
fi
cmp "$fixtures/pages.pdf" "$tmp/alias.pdf"

# Published modes follow the caller's umask.
( umask 022; "$glot" "$fixtures/word.docx" -o "$tmp/mode644.txt" 2>"$tmp/err" )
test "$(stat -c '%a' "$tmp/mode644.txt")" = 644
( umask 077; "$glot" "$fixtures/word.docx" -o "$tmp/mode600.txt" 2>"$tmp/err" )
test "$(stat -c '%a' "$tmp/mode600.txt")" = 600
( umask 002; "$glot" "$fixtures/word.docx" -o "$tmp/mode664.txt" 2>"$tmp/err" )
test "$(stat -c '%a' "$tmp/mode664.txt")" = 664

# Concurrent writers to one absent destination: exactly one may win.
i=0
while [ "$i" -lt 8 ]; do
    i=$((i + 1))
    ( if "$glot" "$fixtures/word.docx" -o "$tmp/race.txt" 2>"$tmp/race.err.$i"; then
          echo 0 >"$tmp/race.rc.$i"
      else
          echo $? >"$tmp/race.rc.$i"
      fi ) &
done
wait
winners=0
losers=0
for rc in "$tmp"/race.rc.*; do
    if [ "$(cat "$rc")" = 0 ]; then
        winners=$((winners + 1))
    else
        losers=$((losers + 1))
    fi
done
test "$winners" = 1 || fail "race produced $winners winners"
test "$losers" = 7 || fail "race produced $losers losers"
cmp "$tmp/race.txt" "$tmp/word.docx.txt"
if command -v pdftotext >/dev/null && command -v pdfinfo >/dev/null; then
    pdftotext "$tmp/word.docx.pdf" "$tmp/wordtext"
    pdftotext "$tmp/deck.ppt.pdf" "$tmp/decktext"
    pdftotext "$tmp/deck.pptx.pdf" "$tmp/deckxtext"
    grep -Eq 'Word café' "$tmp/wordtext"
    grep -Eq 'Slides café' "$tmp/decktext"
    grep -Eq 'Positioned text' "$tmp/decktext"
    grep -Eq 'Second slide' "$tmp/deckxtext"
    pdfinfo "$tmp/deck.ppt.pdf" | grep -Eq '^Pages:[[:space:]]+2$'
fi
"${LUAJIT:-luajit}" "$here/pdf-fixtures.lua" "$tmp"
"$glot" "$tmp/xref.pdf" >"$tmp/xref.txt"
printf 'First line\nSecond line\n' >"$tmp/expected"
cmp "$tmp/xref.txt" "$tmp/expected"
"$glot" "$tmp/scan.pdf" -o "$tmp/scan.html"
grep -Fq 'data:image/png;base64,' "$tmp/scan.html"
if "$glot" "$tmp/scan.pdf" >"$tmp/empty" 2>"$tmp/err"; then
    fail "image-only PDF reported text"
fi
test ! -s "$tmp/empty"
grep -q 'no extractable text' "$tmp/err"
left=$(find "$tmp" -name '.tam-glot-*' -print)
[ -z "$left" ] || fail "temporary files left behind: $left"
"${LUAJIT:-luajit}" "$here/terminal.lua" "$glot" "$fixtures" "$tmp"
"${LUAJIT:-luajit}" "$here/pipeline.lua" "$glot" "$fixtures" "$tmp"
printf '%s\n' 'Conversion matrix, CLI and pipeline checks passed'

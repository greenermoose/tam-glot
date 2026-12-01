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
python3 "$here/pdf-fixtures.py" "$tmp"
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
python3 "$here/terminal.py" "$glot" "$fixtures/word.docx" "$tmp"
printf '%s\n' 'Conversion matrix and CLI checks passed'

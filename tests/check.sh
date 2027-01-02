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
"${LUA:-lua}" "$here/pdf-fixtures.lua" "$tmp"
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

# PDF xref representations, incremental save, rotated page, OCR layer, and
# ToUnicode ranges (0.1.5). Poppler compares normalized text when present.
for spec in "classic:Classic line" "hybrid:Hybrid line" \
        "incremental:New text" "rotated:Rotated line" \
        "ocr:Hidden OCR line"; do
    name=${spec%%:*}
    line=${spec#*:}
    "$glot" "$tmp/$name.pdf" >"$tmp/$name.txt" 2>"$tmp/$name.err"
    test ! -s "$tmp/$name.err"
    printf '%s\n' "$line" >"$tmp/$name.expected"
    cmp "$tmp/$name.txt" "$tmp/$name.expected"
    "$glot" "$tmp/$name.pdf" -o "$tmp/$name.copy.pdf" 2>"$tmp/$name.err"
    test ! -s "$tmp/$name.err"
    cmp "$tmp/$name.pdf" "$tmp/$name.copy.pdf"
    if command -v pdftotext >/dev/null; then
        pdftotext "$tmp/$name.pdf" "$tmp/$name.poppler"
        tr -d '\f' <"$tmp/$name.poppler" | awk 'NF' >"$tmp/$name.poppler.lines"
        awk 'NF' "$tmp/$name.txt" >"$tmp/$name.lines"
        cmp "$tmp/$name.lines" "$tmp/$name.poppler.lines"
    fi
done
"$glot" --strict "$tmp/rotated.pdf" >"$tmp/rotated.strict.txt" \
    2>"$tmp/rotated.err"
test ! -s "$tmp/rotated.err"
cmp "$tmp/rotated.strict.txt" "$tmp/rotated.expected"
"$glot" "$tmp/rotated.pdf" -o "$tmp/rotated.html" 2>"$tmp/rotated.err"
test ! -s "$tmp/rotated.err"
grep -Fq 'width:100.000pt;height:200.000pt' "$tmp/rotated.html"
"$glot" "$tmp/ocr.pdf" -o "$tmp/ocr.html" 2>"$tmp/ocr.err"
test ! -s "$tmp/ocr.err"
grep -Fq ' hidden ' "$tmp/ocr.html"
grep -Fq 'Hidden OCR line' "$tmp/ocr.html"
grep -Fq 'data:image/png;base64,' "$tmp/ocr.html"
"$glot" "$tmp/tounicode.pdf" >"$tmp/tounicode.txt" 2>"$tmp/tounicode.err"
test ! -s "$tmp/tounicode.err"
printf 'abc\303\211\303\250\n' >"$tmp/tounicode.expected"
cmp "$tmp/tounicode.txt" "$tmp/tounicode.expected"
if command -v pdftotext >/dev/null; then
    pdftotext "$tmp/tounicode.pdf" "$tmp/tounicode.poppler"
    tr -d '\f' <"$tmp/tounicode.poppler" |
        awk 'NF' >"$tmp/tounicode.poppler.lines"
    awk 'NF' "$tmp/tounicode.txt" >"$tmp/tounicode.lines"
    cmp "$tmp/tounicode.lines" "$tmp/tounicode.poppler.lines"
fi

# DOCX package resolution, Strict/Transitional equivalence, inline order, and inert external media.
"${LUA:-lua}" "$here/docx-fixtures.lua" "$tmp"
for kind in txt md html css pdf; do
    "$glot" "$tmp/equiv-transitional.docx" -o "$tmp/equiv-t.$kind" 2>"$tmp/equiv-t.err"
    test ! -s "$tmp/equiv-t.err"
    "$glot" "$tmp/equiv-strict-relocated.docx" -o "$tmp/equiv-s.$kind" 2>"$tmp/equiv-s.err"
    test ! -s "$tmp/equiv-s.err"
done
for kind in txt md html css; do
    cmp "$tmp/equiv-t.$kind" "$tmp/equiv-s.$kind"
done
if grep -Eq 'DECOY|DELETED TEXT' "$tmp/equiv-s.html"; then
    fail "unreferenced part, foreign namespace, or deleted text leaked into output"
fi
grep -Fq 'Header banner' "$tmp/equiv-s.txt"
grep -Fq 'Cited note' "$tmp/equiv-s.txt"
grep -Fq 'Lead bold italic	after tab' "$tmp/equiv-s.txt"
grep -Fq 'href="https://example.com/guide"' "$tmp/equiv-s.html"
grep -Fq 'href="#sec1"' "$tmp/equiv-s.html"
CHECK_FILE="$tmp/equiv-s.html" "${LUA:-lua}" -e '
local f = assert(io.open(os.getenv("CHECK_FILE"), "rb"))
local html = f:read("*a")
f:close()
local b_img = assert(html:find("Before image", 1, true), "missing Before image")
local img   = assert(html:find("data:image/png;base64,", 1, true), "missing inline image")
local a_img = assert(html:find("After image", 1, true), "missing After image")
assert(b_img < img and img < a_img, "inline image order broken in HTML")
local p0 = assert(html:find("<section class=\"page p0\">", 1, true), "missing page p0")
local p1 = assert(html:find("<section class=\"page p1\">", 1, true), "missing page p1")
local b_brk = assert(html:find("Before break", 1, true), "missing Before break")
local a_brk = assert(html:find("After break", 1, true), "missing After break")
assert(p0 < b_brk and b_brk < p1 and p1 < a_brk, "explicit page break order broken in HTML")
'
if command -v pdftotext >/dev/null && command -v pdfinfo >/dev/null; then
    pdfinfo "$tmp/equiv-s.pdf" | grep -Eq '^Pages:[[:space:]]+2$'
    pdftotext -f 1 -l 1 "$tmp/equiv-s.pdf" "$tmp/equiv-p1.txt"
    pdftotext -f 2 -l 2 "$tmp/equiv-s.pdf" "$tmp/equiv-p2.txt"
    grep -Fq 'Before image' "$tmp/equiv-p1.txt"
    grep -Fq 'After image' "$tmp/equiv-p1.txt"
    grep -Fq 'Before break' "$tmp/equiv-p1.txt"
    if grep -Fq 'After break' "$tmp/equiv-p1.txt"; then
        fail "After break appeared on PDF page 1"
    fi
    grep -Fq 'After break' "$tmp/equiv-p2.txt"
    if grep -Fq 'Before break' "$tmp/equiv-p2.txt"; then
        fail "Before break appeared on PDF page 2"
    fi
    CHECK_FILE="$tmp/equiv-p1.txt" "${LUA:-lua}" -e '
local f = assert(io.open(os.getenv("CHECK_FILE"), "rb"))
local p1 = f:read("*a")
f:close()
local b = assert(p1:find("Before image", 1, true))
local a = assert(p1:find("After image", 1, true))
local brk = assert(p1:find("Before break", 1, true))
assert(b < a and a < brk, "PDF page 1 text order broken")
'
    grep -Fq '/Im0 Do' "$tmp/equiv-s.pdf"
fi
"$glot" "$tmp/inert-external.docx" -o "$tmp/inert.html" 2>"$tmp/inert.err"
test -s "$tmp/inert.err"
grep -Fq 'Keep safe text' "$tmp/inert.html"
grep -Fq 'JS text' "$tmp/inert.html"
grep -Fq 'File text' "$tmp/inert.html"
grep -Fq 'Spoof text' "$tmp/inert.html"
if grep -Eq '<img|<a href|javascript:|file:///|tracker\.png|spoof' "$tmp/inert.html"; then
    fail "external media or unsafe link was not kept inert"
fi
if "$glot" --strict "$tmp/inert-external.docx" -o "$tmp/inert-strict.html" 2>"$tmp/inert-strict.err"; then
    fail "strict mode accepted inert-external.docx"
else
    test "$?" = 3
fi
test ! -e "$tmp/inert-strict.html"

# Slide selection, picture placement, CFB sector sizes, revised persists (0.1.6).
"${LUA:-lua}" "$here/slide-fixtures.lua" "$fixtures" "$tmp"
# PPTX slides follow presentation relationships, not part names or slide IDs.
"$glot" "$tmp/reorder.pptx" >"$tmp/reorder.txt" 2>"$tmp/reorder.err"
test ! -s "$tmp/reorder.err"
head -n 1 "$tmp/reorder.txt" | grep -Fxq 'Second slide'
grep -Fq 'First slide content' "$tmp/reorder.txt"
# Known picture anchors and canvas dimensions in both formats.
"$glot" "$tmp/picture.pptx" -o "$tmp/slidepic.css" 2>"$tmp/slidepic.err"
test ! -s "$tmp/slidepic.err"
grep -Fq '.p0{width:793.750pt;height:446.500pt}' "$tmp/slidepic.css"
grep -Fq '.b0-2{left:144.000pt;top:72.000pt;width:288.000pt;height:144.000pt;}' "$tmp/slidepic.css"
"$glot" "$fixtures/deckpic.ppt" -o "$tmp/deckpic.css" 2>"$tmp/deckpic.err"
test ! -s "$tmp/deckpic.err"
grep -Fq '.p0{width:793.750pt;height:446.500pt}' "$tmp/deckpic.css"
grep -Fq '.b0-4{left:144.000pt;top:72.000pt;width:288.000pt;height:144.000pt;}' "$tmp/deckpic.css"
# CFB repacks at both sector sizes (mini-stream included) match the original.
for sec in 512 4096; do
    "$glot" "$tmp/repack$sec.ppt" >"$tmp/repack$sec.txt" 2>"$tmp/repack$sec.err"
    test ! -s "$tmp/repack$sec.err"
    cmp "$tmp/repack$sec.txt" "$tmp/deck.ppt.txt"
done
# A revised binary PPT shows the newest persisted slide text once.
"$glot" "$tmp/revised.ppt" >"$tmp/revised.txt" 2>"$tmp/revised.err"
test ! -s "$tmp/revised.err"
test "$(grep -c 'Revised slide texts' "$tmp/revised.txt")" = 1
if grep -Fq 'First slide content' "$tmp/revised.txt"; then
    fail "stale slide text survived a revised persist"
fi
# Title and body placeholder text is not duplicated from the outline.
"$glot" "$fixtures/title.ppt" >"$tmp/title.txt" 2>"$tmp/title.err"
test ! -s "$tmp/title.err"
test "$(grep -c 'Deck Title Here' "$tmp/title.txt")" = 1
test "$(grep -c 'Body text here' "$tmp/title.txt")" = 1
# Broken picture references are diagnosed with the slide number.
"$glot" "$tmp/broken.pptx" >"$tmp/broken.txt" 2>"$tmp/broken.err"
grep -Fq 'Office drawing or external image skipped on slide 2' "$tmp/broken.err"
if "$glot" --strict "$tmp/broken.pptx" -o "$tmp/broken-strict.txt" 2>"$tmp/broken-strict.err"; then
    fail "strict mode accepted broken.pptx"
else
    test "$?" = 3
fi
test ! -e "$tmp/broken-strict.txt"
"$glot" "$tmp/nopictures.ppt" >"$tmp/nopictures.txt" 2>"$tmp/nopictures.err"
grep -Fq 'PPT picture is missing or uses an unsupported format on slide 1' "$tmp/nopictures.err"
if "$glot" --strict "$tmp/nopictures.ppt" -o "$tmp/nopictures-strict.txt" 2>"$tmp/nopictures-strict.err"; then
    fail "strict mode accepted nopictures.ppt"
else
    test "$?" = 3
fi
test ! -e "$tmp/nopictures-strict.txt"
if command -v pdftotext >/dev/null && command -v pdfinfo >/dev/null; then
    "$glot" "$tmp/picture.pptx" -o "$tmp/slidepic.pdf" 2>"$tmp/slidepic-pdf.err"
    test ! -s "$tmp/slidepic-pdf.err"
    grep -Fq '/Im0 Do' "$tmp/slidepic.pdf"
    pdfinfo "$tmp/slidepic.pdf" | grep -Eq '^Pages:[[:space:]]+2$'
    pdftotext "$tmp/slidepic.pdf" "$tmp/slidepic-text"
    grep -Fq 'First slide content' "$tmp/slidepic-text"
    grep -Fq 'Second slide' "$tmp/slidepic-text"
    "$glot" "$fixtures/deckpic.ppt" -o "$tmp/deckpic.pdf" 2>"$tmp/deckpic-pdf.err"
    test ! -s "$tmp/deckpic-pdf.err"
    grep -Fq '/Im0 Do' "$tmp/deckpic.pdf"
    pdfinfo "$tmp/deckpic.pdf" | grep -Eq '^Pages:[[:space:]]+2$'
    pdftotext "$tmp/deckpic.pdf" "$tmp/deckpic-text"
    grep -Fq 'First slide content' "$tmp/deckpic-text"
    grep -Fq 'Second slide' "$tmp/deckpic-text"
fi

# Bounded parsing (0.1.7): truncated, cyclic, and over-limit inputs fail
# promptly with nothing on stdout and no completed named output.
"${LUA:-lua}" "$here/bounded-fixtures.lua" "$fixtures" "$tmp"
tmo() {
    if command -v timeout >/dev/null; then timeout 10 "$@"; else "$@"; fi
}
expect_reject() {
    # $1 = message fragment ('' = any), rest = tam-glot arguments
    msg=$1; shift
    if tmo "$glot" "$@" >"$tmp/bounded.out" 2>"$tmp/bounded.err"; then
        fail "bounded case accepted: $*"
    fi
    test ! -s "$tmp/bounded.out" || fail "bounded case wrote to stdout: $*"
    if [ -n "$msg" ]; then
        grep -Fq "$msg" "$tmp/bounded.err" ||
            fail "bounded case message lacked '$msg': $(cat "$tmp/bounded.err")"
    fi
}
expect_reject 'invalid or oversized XML part in Office package' "$tmp/trunc-xml.docx"
expect_reject 'invalid or oversized XML part in Office package' "$tmp/trunc-slide.pptx"
expect_reject 'Office part exceeds the decompression limit' "$tmp/oversized-part.docx"
expect_reject 'Office part exceeds the decompression limit' "$tmp/oversized-slide.pptx"
expect_reject '' "$tmp/cfb-cycle.ppt"
expect_reject '' "$tmp/cfb-outofrange.ppt"
expect_reject '' "$tmp/pdf-selfcycle.pdf"
expect_reject '' "$tmp/pdf-branchcycle.pdf"
expect_reject 'malformed PDF page tree' "$tmp/pdf-branch21.pdf"
# Mid-stream raw truncations of the committed fixtures.
for file in word.docx deck.pptx pages.pdf; do
    size=$(wc -c <"$fixtures/$file")
    head -c $((size * 9 / 10)) "$fixtures/$file" >"$tmp/raw-trunc"
    expect_reject '' "$tmp/raw-trunc"
done
size=$(wc -c <"$fixtures/deck.ppt")
head -c $((size * 9 / 10 / 512 * 512)) "$fixtures/deck.ppt" >"$tmp/raw-trunc"
expect_reject '' "$tmp/raw-trunc"
# An over-limit named conversion preserves an existing destination.
printf 'keep bounded\n' >"$tmp/bounded-keep.txt"
if tmo "$glot" "$tmp/oversized-part.docx" -o "$tmp/bounded-keep.txt" 2>"$tmp/bounded.err"; then
    fail "oversized named conversion was accepted"
fi
grep -qx 'keep bounded' "$tmp/bounded-keep.txt"
grep -Fq 'Office part exceeds the decompression limit' "$tmp/bounded.err"
# Recognized loss: a stroked path converts with a warning, --strict rejects.
"$glot" "$tmp/pdf-loss.pdf" >"$tmp/pdf-loss.txt" 2>"$tmp/pdf-loss.err"
grep -Fq 'Stroke loss' "$tmp/pdf-loss.txt"
grep -Fq 'graphics or filters outside the supported subset' "$tmp/pdf-loss.err"
if "$glot" --strict "$tmp/pdf-loss.pdf" >"$tmp/pdf-loss-strict.out" 2>"$tmp/pdf-loss-strict.err"; then
    fail "strict mode accepted pdf-loss.pdf"
else
    test "$?" = 3
fi
test ! -s "$tmp/pdf-loss-strict.out"
if "$glot" --strict "$tmp/pdf-loss.pdf" -o "$tmp/pdf-loss-strict.txt" 2>"$tmp/pdf-loss-strict.err"; then
    fail "strict named conversion accepted pdf-loss.pdf"
else
    test "$?" = 3
fi
test ! -e "$tmp/pdf-loss-strict.txt"

left=$(find "$tmp" -name '.tam-glot-*' -print)
[ -z "$left" ] || fail "temporary files left behind: $left"

# Shared semantic model (0.2.0): a list inside a table cell, a note
# reference at its inline position, and a decorative fixed rectangle
# outside the logical content sequence.
"${LUA:-lua}" "$here/model-fixtures.lua" "$tmp"
"$glot" "$tmp/model.docx" >"$tmp/model.txt" 2>"$tmp/model.err"
test ! -s "$tmp/model.err"
grep -Fq 'Before note after note' "$tmp/model.txt"
grep -Fq 'Model note text' "$tmp/model.txt"
grep -Fxq 'Cell item one' "$tmp/model.txt"
grep -Fq "$(printf 'Cell item two\tPlain cell')" "$tmp/model.txt"
"$glot" "$tmp/model.docx" -t md >"$tmp/model.md" 2>"$tmp/model.err"
test ! -s "$tmp/model.err"
grep -Fq 'Before note[1] after note' "$tmp/model.md"
grep -Fq '| Cell item one<br>Cell item two | Plain cell |' "$tmp/model.md"
"$glot" "$tmp/model.docx" -o "$tmp/model.html" 2>"$tmp/model.err"
test ! -s "$tmp/model.err"
grep -Fq '<li>Cell item one</li>' "$tmp/model.html"
grep -Fq '<li>Cell item two</li>' "$tmp/model.html"
grep -Fq '<td colspan="1">Plain cell</td>' "$tmp/model.html"
CHECK_FILE="$tmp/model.html" "${LUA:-lua}" -e '
local f = assert(io.open(os.getenv("CHECK_FILE"), "rb"))
local html = f:read("*a")
f:close()
local b_cell = assert(html:find("<td colspan=\"1\"><ol>", 1, true),
    "list cell does not open an ordered list in its cell")
local i1 = assert(html:find("<li>Cell item one</li>", 1, true))
local i2 = assert(html:find("<li>Cell item two</li>", 1, true))
local plain = assert(html:find("<td colspan=\"1\">Plain cell</td>", 1, true))
assert(b_cell < i1 and i1 < i2 and i2 < plain, "list-in-cell order broken")
local before = assert(html:find("Before note", 1, true))
local ref = assert(html:find("<sup id=\"noteref-", 1, true))
local after = assert(html:find(" after note", 1, true))
assert(before < ref and ref < after, "note reference not at its inline position")
local anchor = assert(html:match("href=\"#note%-%d+\""))
local note_id = assert(anchor:match("note%-(%d+)"))
assert(html:find("id=\"note-" .. note_id .. "\"", 1, true),
    "note destination missing for its reference")
assert(html:find("Model note text", 1, true), "cited note text missing")
if html:find("SEPARATOR DECOY", 1, true) then
    error("separator note leaked into output")
end
'
"$glot" "$tmp/decor.pdf" >"$tmp/decor.txt" 2>"$tmp/decor.err"
test ! -s "$tmp/decor.err"
printf 'Decorative page\n' >"$tmp/decor.expected"
cmp "$tmp/decor.txt" "$tmp/decor.expected"
"$glot" "$tmp/decor.pdf" -o "$tmp/decor.html" 2>"$tmp/decor.err"
test ! -s "$tmp/decor.err"
grep -Fq 'aria-hidden="true"' "$tmp/decor.html"
"$glot" "$tmp/decor.pdf" -o "$tmp/decor.copy.pdf" 2>"$tmp/decor.err"
cmp "$tmp/decor.pdf" "$tmp/decor.copy.pdf"

# Word hierarchy (0.2.1): inherited heading outline level, emphasis
# disabled by a derived character style, nested numbering restarting
# at 7 and again after the parent advances, a style-linked list item,
# and a rectangular merge spanning two rows and two columns.
"${LUA:-lua}" "$here/hierarchy-fixtures.lua" "$tmp"
"$glot" "$tmp/hierarchy.docx" >"$tmp/hierarchy.txt" 2>"$tmp/hierarchy.err"
test ! -s "$tmp/hierarchy.err"
grep -Fxq 'Inherited heading' "$tmp/hierarchy.txt"
grep -Fxq 'Loud quiet emphasis' "$tmp/hierarchy.txt"
grep -Fxq '1. Top one' "$tmp/hierarchy.txt"
grep -Fxq '  7. Nested seven' "$tmp/hierarchy.txt"
grep -Fxq '  8. Nested eight' "$tmp/hierarchy.txt"
grep -Fxq '2. Top two' "$tmp/hierarchy.txt"
grep -Fxq '  7. Nested again seven' "$tmp/hierarchy.txt"
grep -Fxq '3. Styled top' "$tmp/hierarchy.txt"
grep -Fq "$(printf 'Merged cell\tRight one')" "$tmp/hierarchy.txt"
grep -Fxq 'Right two' "$tmp/hierarchy.txt"
grep -Fq "$(printf 'Below one\tBelow two\tBelow three')" "$tmp/hierarchy.txt"
test "$(grep -c 'Merged cell' "$tmp/hierarchy.txt")" = 1
CHECK_FILE="$tmp/hierarchy.txt" "${LUA:-lua}" -e '
local f = assert(io.open(os.getenv("CHECK_FILE"), "rb"))
local text = f:read("*a")
f:close()
local order = {"Inherited heading", "Loud quiet emphasis", "Top one",
    "Nested seven", "Nested eight", "Top two", "Nested again seven",
    "Between lists", "Styled top", "Merged cell", "Right one",
    "Right two", "Below one", "Below three"}
local at = 0
for _, s in ipairs(order) do
    local found = assert(text:find(s, at + 1, true), "missing or out of order: " .. s)
    at = found
end
'
"$glot" "$tmp/hierarchy.docx" -t md >"$tmp/hierarchy.md" 2>"$tmp/hierarchy.err"
test ! -s "$tmp/hierarchy.err"
grep -Fq '## **Inherited heading**' "$tmp/hierarchy.md"
grep -Fxq '  7. Nested seven' "$tmp/hierarchy.md"
grep -Fxq '  7. Nested again seven' "$tmp/hierarchy.md"
grep -Fxq '3. Styled top' "$tmp/hierarchy.md"
grep -Fq '<td colspan="2" rowspan="2">Merged cell</td>' "$tmp/hierarchy.md"
if grep -Fq '| Merged cell' "$tmp/hierarchy.md"; then
    fail "spanned table written as a Markdown pipe table"
fi
test "$(grep -c 'Merged cell' "$tmp/hierarchy.md")" = 1
"$glot" "$tmp/hierarchy.docx" -o "$tmp/hierarchy.html" 2>"$tmp/hierarchy.err"
test ! -s "$tmp/hierarchy.err"
grep -Fq '<h2 ' "$tmp/hierarchy.html"
grep -Fq '<strong><em>Loud </em></strong>' "$tmp/hierarchy.html"
grep -Fq '<strong>quiet emphasis</strong>' "$tmp/hierarchy.html"
if grep -Fq '<em>quiet' "$tmp/hierarchy.html"; then
    fail "disabled inherited emphasis leaked into HTML"
fi
test "$(grep -c 'start="7"' "$tmp/hierarchy.html")" = 2
grep -Fq '<ol start="3">' "$tmp/hierarchy.html"
grep -Fq '<td colspan="2" rowspan="2">Merged cell</td>' "$tmp/hierarchy.html"
grep -Fq '<td colspan="1">Right two</td>' "$tmp/hierarchy.html"
test "$(grep -c 'Merged cell' "$tmp/hierarchy.html")" = 1
CHECK_FILE="$tmp/hierarchy.html" "${LUA:-lua}" -e '
local f = assert(io.open(os.getenv("CHECK_FILE"), "rb"))
local html = f:read("*a")
f:close()
assert(html:find("Top one</span><ol start=\"7\">", 1, true),
    "nested list is not inside its parent item")
local order = {"Inherited heading", "Top one", "Nested seven",
    "Nested eight", "Top two", "Nested again seven", "Styled top",
    "Merged cell", "Right two", "Below three"}
local at = 0
for _, s in ipairs(order) do
    local found = assert(html:find(s, at + 1, true), "missing or out of order: " .. s)
    at = found
end
'
"$glot" --strict "$tmp/hierarchy.docx" -o "$tmp/hierarchy.strict.txt" 2>"$tmp/hierarchy.err"
test ! -s "$tmp/hierarchy.err"
test -s "$tmp/hierarchy.strict.txt"
"$glot" "$tmp/hierarchy.docx" -t pdf -o "$tmp/hierarchy.pdf" 2>"$tmp/hierarchy.err"
test ! -s "$tmp/hierarchy.err"
test -s "$tmp/hierarchy.pdf"
"$glot" "$tmp/hierarchy.pdf" -t txt >"$tmp/hierarchy.roundtrip.txt" 2>"$tmp/hierarchy.err"
grep -Fq 'Nested seven' "$tmp/hierarchy.roundtrip.txt"
grep -Fq 'Merged cell' "$tmp/hierarchy.roundtrip.txt"
test "$(grep -c 'Merged cell' "$tmp/hierarchy.roundtrip.txt")" = 1

# Word sections and references (0.2.2): each section carries its own
# headers and footers (the second inherits its header), first/even
# variants and unused parts stay out of the flowing text, a repeated
# footnote resolves to one note, and bookmarks, fields and revisions
# keep the visible default view. The unsafe link is a reported loss.
"${LUA:-lua}" "$here/sections-fixtures.lua" "$tmp"
"$glot" "$tmp/sections.docx" >"$tmp/sections.txt" 2>"$tmp/sections.err"
grep -Fq 'unsafe DOCX link skipped' "$tmp/sections.err"
test "$(grep -c '^Header one$' "$tmp/sections.txt")" = 2
test "$(grep -c '^Footer one$' "$tmp/sections.txt")" = 1
test "$(grep -c '^Footer two$' "$tmp/sections.txt")" = 1
if grep -Fq 'DECOY' "$tmp/sections.txt"; then
    fail "unused, first/even, separator or deleted content leaked into text"
fi
grep -Fq 'Inserted words' "$tmp/sections.txt"
grep -Fq 'Cached field text' "$tmp/sections.txt"
if grep -Fq 'PAGE' "$tmp/sections.txt"; then
    fail "field instruction leaked into text"
fi
CHECK_FILE="$tmp/sections.txt" "${LUA:-lua}" -e '
local f = assert(io.open(os.getenv("CHECK_FILE"), "rb"))
local txt = f:read("*a")
f:close()
local order = {"Header one", "Section one body", "Section one last para",
    "Footer one", "Header one", "Section two body",
    "Section two last para", "Footer two", "Repeated note text",
    "End note text"}
local at = 0
for _, s in ipairs(order) do
    local found = assert(txt:find(s, at + 1, true), "missing or out of order: " .. s)
    at = found
end
'
"$glot" "$tmp/sections.docx" -t md >"$tmp/sections.md" 2>"$tmp/sections.err"
grep -Fq 'Section one body[1] and again[2]' "$tmp/sections.md"
grep -Eq '\[ Jump to target\]\(<#bm-[0-9]+>\)' "$tmp/sections.md"
grep -Fq '[ External link](<https://example.com/sections>)' "$tmp/sections.md"
grep -Fq 'Unsafe link text' "$tmp/sections.md"
if grep -Fq 'javascript:' "$tmp/sections.md"; then
    fail "unsafe link target leaked into Markdown"
fi
"$glot" "$tmp/sections.docx" -o "$tmp/sections.html" 2>"$tmp/sections.err"
grep -Fq 'href="https://example.com/sections"' "$tmp/sections.html"
CHECK_FILE="$tmp/sections.html" "${LUA:-lua}" -e '
local f = assert(io.open(os.getenv("CHECK_FILE"), "rb"))
local html = f:read("*a")
f:close()
if html:find("DECOY", 1, true) then error("decoy content leaked into HTML") end
local seen = {}
for id in html:gmatch(" id=\"([^\"]+)\"") do
    if seen[id] then error("duplicate HTML id: " .. id) end
    seen[id] = true
end
local bm = assert(html:match("href=\"#bm%-(%d+)\""), "internal link does not target a bookmark id")
assert(seen["bm-" .. bm], "bookmark target missing for its link")
for note in html:gmatch("href=\"#note-(%d+)\"") do
    assert(seen["note-" .. note], "note destination missing for its reference")
end
local order = {"Header one", "Section one body", "Section one last para",
    "Footer one", "Header one", "Section two body",
    "Section two last para", "Footer two", "Repeated note text",
    "End note text"}
local at = 0
for _, s in ipairs(order) do
    local found = assert(html:find(s, at + 1, true), "missing or out of order: " .. s)
    at = found
end
'
if "$glot" --strict "$tmp/sections.docx" >"$tmp/sections-strict.out" 2>"$tmp/sections-strict.err"; then
    fail "strict mode accepted the unsafe-link sections fixture"
else
    test "$?" = 3
fi
test ! -s "$tmp/sections-strict.out"
"$glot" "$tmp/sections.docx" -t pdf -o "$tmp/sections.pdf" 2>"$tmp/sections.err"
"$glot" "$tmp/sections.pdf" -t txt >"$tmp/sections-roundtrip.txt" 2>"$tmp/sections.err"
test "$(grep -c '^Header one$' "$tmp/sections-roundtrip.txt")" = 2
grep -Fq 'Footer two' "$tmp/sections-roundtrip.txt"
grep -Fq 'Repeated note text' "$tmp/sections-roundtrip.txt"
test "$(grep -c 'Repeated note text' "$tmp/sections-roundtrip.txt")" = 1

"${LUA:-lua}" "$here/terminal.lua" "$glot" "$fixtures" "$tmp"
"${LUA:-lua}" "$here/pipeline.lua" "$glot" "$fixtures" "$tmp"
printf '%s\n' 'Conversion matrix, CLI and pipeline checks passed'

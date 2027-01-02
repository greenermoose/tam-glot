# Conversion

The CLI bounds input to 256 MiB, reads it fully, and selects a reader
from the signature and the Office package relationship. It builds an
ordered model of pages, blocks and run spans. Since 0.2.0 the model is
a tree: Word content sits in SECTION containers (a section spanning a
page break continues as a new SECTION carrying the same stable id),
consecutive list paragraphs form LIST containers of ITEM blocks, nested
under the preceding item, and table rows hold explicit CELL children
whose own blocks carry the cell content. Every block, note destination and safe link target gets a
stable document-local id; a footnote or endnote reference is a
zero-length run at its inline position naming its note's id, and the
cited note's first block carries that id for writers to link to.
A fixed page keeps its dimensions and each object's coordinates in
points and its paint order; filled rectangles and other decorative
fixed objects are marked decorative and stay outside the logical
content sequence. Word uses flowing blocks and carries page
boundaries and dimensions. Writers consume the same model, including
safe link targets and raster assets: text, Markdown and HTML follow
the logical sequence, fixed pages follow paint order.

Output is staged before publication. A named destination is written to
a temporary sibling in the same directory with the mode allowed by the
caller's umask. It is published with an atomic no-replace link by
default; a forced replacement uses a rename. A destination that is the
input itself, including a hardlink, symlink or differently spelled
path, is refused. The temporary sibling is removed after every attempt,
so a failed, strict-rejected or interrupted conversion leaves an
existing file unchanged. Standard output receives staged bytes only
after conversion and strict-mode checks have succeeded, and diagnostics
stay on standard error.

The prompt validates each answer before moving on: an unreadable input,
an unknown output format, a missing parent directory, a directory
destination and an input alias are explained and asked again. An
existing destination is confirmed with `Overwrite? [y/N]`. End-of-input
cancels with status 0. An interrupt sets a flag observed by the read
and write loops, exits with 128 plus the signal number and reports no
error.

## Limits and malformed input

Input is bounded at 256 MiB. Decoded data across a conversion is bounded
at 512 MiB in total; a single Office part may expand to at most 256 MiB,
and an XML part is parsed only up to 32 MiB. A document holds at most
10,000 pages and 100,000 blocks per page. The semantic tree is bounded
too: nesting depth at most 64, at most 100,000 children per container,
and at most 16 million model nodes in a document. PDF streams, ZIP entries, and
the binary PPT compound file are read under these bounds, and reference
walks terminate on cycles: sector chains, persist chains, and the PDF
page tree (whose node visits are also limited relative to the cross-
reference size).

Malformed input — a truncated ZIP or XML part, an invalid compound-file
sector chain, a cyclic reference, or data over a limit — fails with exit
1 and a diagnostic on standard error. Nothing reaches standard output,
no named destination is created, and an existing destination is left
unchanged. Recognized content that converts only partially instead
produces output with a warning per omission on standard error; under
`--strict` that same conversion is rejected with exit 3 and writes
neither a file nor standard output.

## Current fidelity

- DOCX resolves the main part and relationships by Strict or
  Transitional OOXML namespace and part identity, including relocated
  parts and relative package targets. It retains paragraph and run
  styling, `xml:space="preserve"` whitespace, tabs, line breaks,
  explicit page breaks, inline picture order, nested lists with
  resolved numbering (style ancestry for outline levels and paragraph
  numbering, level starts and restarts including explicit start
  overrides, lists inside table cells), table cells as explicit CELL
  blocks with column spans and row spans for rectangular vertical
  merges, embedded PNG/JPEG,
  and referenced header, footer and note text. A note reference is
  anchored inline (a superscript link in HTML, `[n]` in Markdown) to
  its note; safe links carry a stable document-local anchor id in
  HTML. Unreferenced parts, external media, and unsafe links
  are kept inert. Section flow and floating text remain approximate.
  A vertical merge that does not form a rectangle against the table
  grid is reported as a loss. Headers and footers bind to their own
  section: default, first-page and even-page references resolve per
  section with linked-to-previous inheritance, the flowing writers
  show the default part (the first-page part under titlePg), and
  the remaining roles are recorded on the section for P03
  pagination. Referenced notes are collected after the body;
  separator and continuation notes and unreferenced notes do not
  appear. Bookmark targets carry stable ids that internal links
  resolve to, fields keep only their visible cached text, and
  inserted content is kept while deleted content is dropped.
- PPT follows the current edit and persist directories and draws simple
  positioned shapes and PNG/JPEG pictures. Text may come from the
  shape or an outline reference. Master styles, rich run styling,
  live media and advanced drawings need broader coverage.
- PPTX follows the ordered slide relationships and reads slide size,
  text boxes, titles, simple lists and rectangles, raster images and
  notes. It resolves some placeholder geometry through layout and
  master parts. Theme styling, master artwork, rotated or free-form
  geometry, and chart rendering have partial or no coverage.
- PDF uses cross-references and object streams, page resource
  inheritance, Unicode font maps, basic graphics and supported raster
  XObjects. Text extraction sorts positioned lines geometrically.
  Filled rectangles are marked decorative (hidden from assistive
  technology in HTML, absent from text extraction) while remaining in
  paint order. Tagged reading order, general graphics, actual source
  fonts for HTML, and OCR remain outside this build. PDF identity
  conversion copies bytes, so it carries the original PDF's contents
  and actions.
- The PDF writer embeds bundled font faces, creates Unicode maps,
  reflows Word text and draws fixed pages. It writes safe web link
  annotations and fixed-page speaker notes. Layout and font matching
  depend on the features available in the model.

The --strict switch controls reported omissions. It cannot certify
visual equivalence. Format-native features can remain outside the
reader's current subset.

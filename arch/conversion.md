# Conversion

The CLI bounds input to 256 MiB, reads it fully, and selects a reader
from the signature and the Office package relationship. It builds an
ordered model of pages, blocks and run spans. A fixed page keeps its
dimensions and each object's coordinates in points. Word uses flowing
blocks and carries page boundaries and dimensions. Writers consume the
same model, including safe link targets and raster assets.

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

## Current fidelity

- DOCX resolves the main part and relationships by Strict or
  Transitional OOXML namespace and part identity, including relocated
  parts and relative package targets. It retains paragraph and run
  styling, `xml:space="preserve"` whitespace, tabs, line breaks,
  explicit page breaks, inline picture order, simple lists, table text
  and column spans, embedded PNG/JPEG, and referenced header, footer
  and note text. Unreferenced parts, external media, and unsafe links
  are kept inert. Section flow, vertical merges, and floating text
  remain approximate. Headers, footers and referenced notes are
  collected around the body.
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
  Tagged reading order, general graphics, actual source fonts for
  HTML, and OCR remain outside this build. PDF identity conversion
  copies bytes, so it carries the original PDF's contents and actions.
- The PDF writer embeds bundled font faces, creates Unicode maps,
  reflows Word text and draws fixed pages. It writes safe web link
  annotations and fixed-page speaker notes. Layout and font matching
  depend on the features available in the model.

The --strict switch controls reported omissions. It cannot certify
visual equivalence. Format-native features can remain outside the
reader's current subset.

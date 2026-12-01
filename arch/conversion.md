# Conversion

The CLI bounds input to 256 MiB, reads it fully, and selects a reader
from the signature and the Office package relationship. It builds an
ordered model of pages, blocks and run spans. A fixed page keeps its
dimensions and each object's coordinates in points. Word uses flowing
blocks and carries page boundaries and dimensions. Writers consume the
same model, including safe link targets and raster assets.

Output is staged before publication. The destination is created with an
atomic no-replace link by default. A forced replacement uses a rename
in the same directory. Standard output receives staged bytes only
after conversion and strict-mode checks have succeeded.

## Current fidelity

- DOCX resolves the main part, style ancestry and package references.
  It retains paragraph and run styling, simple lists, table text and
  column spans, embedded PNG/JPEG, and related header, footer and note
  text. Section flow, vertical merges, floating text, and inline image
  placement are approximate. Headers, footers and note definitions are
  collected in document order around the body.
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

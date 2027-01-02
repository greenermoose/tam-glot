# P02 Document structure

Status — In progress. 0.2.0 (W14) built the shared semantic model,
0.2.1 (W15) preserved Word hierarchy, numbering and tables, and
0.2.2 (W16) bound section content and references; 0.2.3 through
0.2.5 remain planned. P01's automated work is complete;
its physical VT acceptance still waits for Fred.

## Goal

Carry enough semantic structure from the readers to retain lists, tables,
notes, references, and reading order across the supported outputs. Keep a
logical sequence for extraction and an independent paint order for fixed
pages. The current terminal interface and format matrix carry forward.

## Versions and acceptance

### 0.2.0 — Build the shared semantic model

- Extend the internal model with sections, nested blocks, explicit
  list and table nodes, and inline note, image and link anchors. Give
  notes and destinations stable document-local identifiers. Let fixed
  objects retain geometry and z-order while referencing the same
  content.
- Migrate the current readers and writers through equivalent structures.
  Each note, asset, and style has one owner and is released with the
  document. Keep parser limits and writer staging in effect.
- **Accept when** baseline text matches after documented normalization,
  all 20 routes still pass, and model fixtures show a list inside a
  cell and a note reference at its inline position. Mark decorative
  fixed objects outside the logical content sequence.
- **Automated evidence recorded in W14.** `tests/model-fixtures.lua`
  and `tests/check.sh` cover a DOCX with a two-item ordered list
  inside a table cell (real LIST/CELL structure in HTML and Markdown)
  and a footnote reference between runs (inline `[1]` in Markdown, a
  superscript link to the note's stable id in HTML), plus a PDF whose
  filled rectangle is marked decorative (absent from text, aria-hidden
  in HTML, PDF identity byte-identical). All 20 routes on the
  committed fixtures are byte-identical to the captured 0.1.7
  baseline; `make test`, `make LUA=/usr/bin/lua test`, and
  `make sanitize` passed. Model bounds: depth 64, 100,000 children
  per container, 16 million nodes.

### 0.2.1 — Preserve Word hierarchy, numbering and tables

- Resolve paragraph and character style ancestry, heading outline
  levels, and numbering definitions plus explicit restart values.
  Store each list item's level, starting number and marker. Resolve
  horizontal spans and vertical continuations against the table grid.
- Serialize nested HTML lists with ordered starts and tables with
  semantic spans. Markdown uses nested lists and simple tables.
  Use an HTML table for spans that pipe tables cannot express. Text
  carries item labels and cell content in row order.
- **Accept when** a fixture contains a custom inherited heading,
  disabled inherited emphasis, a nested list with a restart at 7,
  and one rectangular merge spanning rows and columns. Verify exact
  text order and that merged-cell content appears once.
- **Automated evidence recorded in W15.** `tests/hierarchy-fixtures.lua`
  and `tests/check.sh` cover a heading whose outline level comes from
  a basedOn style, a character style chain that switches inherited
  italic off, a two-level decimal list whose level 1 starts at 7 by
  startOverride and restarts at 7 after the parent level advances, a
  style-linked list item continuing the count, and a 2x2 rectangular
  merge. Exact text order holds in text, Markdown, HTML and a
  generated-PDF round trip; merged-cell content appears once in each.
  A non-rectangular merge reports a loss and is rejected by strict
  mode. `make test`, `make LUA=/usr/bin/lua test`, and `make sanitize`
  passed, and all 20 routes on the committed fixtures are
  byte-identical to the captured 0.2.0 baseline. Numbering bounds:
  levels 0-8, table grid at most 512 columns.

### 0.2.2 — Bind Word section content and references

- Assign the default, first-page and even-page header/footer references
  to each section, including inherited references. Record applicability
  in the model for P03 pagination.
- Resolve footnotes and endnotes at their anchors. Keep visible cached
  field text and use it for display. Preserve bookmark targets and safe
  external links. Exclude deleted content and retain inserted content
  in the default document view.
- **Accept when** a two-section document attaches each header to the
  intended section, unused headers and separator notes disappear, and
  repeated references resolve to one note. HTML links resolve to
  unique IDs. Markdown and text preserve the reference order and
  label notes. A field fixture retains its visible text.
- **Automated evidence recorded in W16.** `tests/sections-fixtures.lua`
  and `tests/check.sh` cover a two-section document whose sections
  carry distinct headers and footers (the second inherits its
  header, shown once per section), first/even header variants and
  an unused header part (absent from flowing output), separator,
  continuation and unreferenced notes (absent), a footnote
  referenced twice resolving to one note with unique HTML ids
  (`noteref-<note>-<ordinal>`, one `note-<id>` destination), an
  endnote, a bookmark whose internal link resolves to its `bm-<id>`
  target, a safe external link, an unsafe link reported as a loss
  and rejected by strict mode, a complex field keeping only its
  cached text, and inserted kept / deleted dropped runs. Exact
  section order holds in text, Markdown, HTML and a generated-PDF
  round trip. `make test`, `make LUA=/usr/bin/lua test`, and
  `make sanitize` passed, and the committed-fixture comparisons
  are unchanged. Applicability bounds: roles default/first/even,
  linked-to-previous inheritance, first-page part shown only under
  titlePg; other roles are recorded on the SECTION/HEADER/FOOTER
  model for P03 pagination.

### 0.2.3 — Preserve PowerPoint slide meaning and speaker notes

- Capture titles, ordered and bulleted text, and text box boundaries
  using DrawingML paragraph properties in PPTX and the active outline,
  style and drawing records in legacy PPT. Preserve slide order
  and safe links. Attach speaker notes by slide identity.
- Render notes after the matching slide in text, Markdown and HTML,
  and as PDF text annotations on that same page. Preserve list text
  and sequence even when exact bullet shape is unavailable.
- **Accept when** genuine PPT and PPTX fixtures each have two slides,
  titles, nested bullets, a safe link and a note on only one slide.
  Verify titles, hierarchy, link destinations and the page with the
  note annotation. Notes from a reordered slide travel with it.

### 0.2.4 — Extract PDF logical reading order

- Follow the PDF structure tree for supported marked-content
  associations and apply ActualText where a marked span replaces the
  glyph text. Keep original drawing placement for HTML.
- For untagged pages, group runs into lines and blocks before ordering.
  Detect separated columns using whitespace between overlapping
  vertical bands. Use stable top-to-bottom and left-to-right ordering
  within the supported horizontal-text cases. Treat decorative or
  invisible marks according to their logical role.
- **Accept when** a tagged fixture places glyphs in a different order
  from its structure tree, a replacement expands a ligature, and a
  two-column fixture gives the expected paragraph sequence. A broken
  or incomplete tag tree falls back deterministically and reports the
  loss. HTML still follows the visual coordinates.

### 0.2.5 — Compare structure across writers

- Build a fixture matrix keyed by semantic features. Compare normalized
  extraction with the expected plain text, then assert HTML semantics,
  Markdown hierarchy, and generated PDF text and links independently.
- Document simplifications by target. Keep CSS output paired with the
  same HTML classes. Fix duplicated or missing text and anchors found
  by the cross-writer checks before closing the phase.
- **Accept when** each of the four inputs has one representative
  fixture in the matrix and deliberate losses match the documented
  behavior and strict-mode outcome. Review a Word document, a slide
  deck and a PDF through the prompt or CLI on the closing build.

## Dependencies and risks

Requires P01 and a stable shared model. Add no required dependencies.
Keep bounds on style ancestry, reference resolution, model depth and
numbering. Revision and field fixtures should record which visible view
was used as the reference. For ambiguous untagged PDFs, use documented
ordering rules and avoid turning a guess into a semantic heading or
table.

## Open points

Compare actual documents for ambiguity before broadening column or
heading heuristics. P03 uses P02 section settings and logical content
for visual layout. Interactive or animated presentation content stays
outside these phase milestones.

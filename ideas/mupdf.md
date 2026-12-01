# MuPDF

C document renderer with structured text APIs, AGPL or commercial.

- **Adopt (P01)** — Collect text positions and decoded text independently so output can use either page geometry or reading order.
- **Design choice** — Keep the implementation native and use external renderers during development only.

Reviewed upstream documentation or source at the link below.

[Upstream reference](https://mupdf.readthedocs.io/en/latest/reference/common/stext-options.html)

## Extraction model

MuPDF’s structured text device can retain images, spans, character
bounds and whitespace. Its options distinguish preserving a ligature
from expanding it, and distinguish accurate glyph bounds from bounds
derived from font metrics. It can also apply ActualText replacements or
expose the CID or GID as a fallback when Unicode mapping fails. Those
options expose decisions that would be lost if the first reader step
simply concatenated the strings passed to PDF text-show operators.

A page’s drawing order comes from its content streams. Reading order
can come from tags, grouping by position, or both. Position should be
kept in page coordinates after composing the graphics matrix, text
matrix and page rotation. Inline processing also needs to preserve
invisible OCR text as searchable text without painting it over scans.

## Decisions for tam-glot

- **Adopt** separate Unicode, geometry and visibility. Use ToUnicode
  as the primary mapping for fonts that provide it.
- **Consider** ActualText, tagged reading order and column detection
  together. A tagged two-column case should keep logical paragraph
  order even if the draw order is interleaved.
- **Consider** per-glyph quads once rotated text and real font metrics
  are supported consistently.
- **Test** a CID font mapping multiple Unicode characters from one
  glyph, a rotated page, and a scan with a hidden OCR layer. HTML
  should keep the page appearance and maintain selectable text.

[Structured text extraction options](https://mupdf.readthedocs.io/en/latest/reference/common/stext-options.html)

# pdf2htmlEX

C++ PDF-to-HTML converter, GPLv3+.

- **Adopt (P01)** — Use selectable HTML text on a fixed page and make self-contained HTML the default.
- **Design choice** — Use CSS for positioning and keep output free of scripts and dynamic page loads.

Reviewed upstream documentation or source at the link below.

[Upstream reference](https://github.com/pdf2htmlEX/pdf2htmlEX)

## Fixed layout in HTML

The project’s renderer lays out text at page coordinates and uses
font conversion so text remains selectable while matching the PDF
more closely. Non-text content can be represented as a background
layer. Its packaging options allow an all-in-one document or separate
assets, including stylesheets. Fixed positioning makes line wrapping
in a browser more predictable, but the visible layer and the DOM
reading order still need separate checks.

Full font extraction introduces complications around embedded
subsets, font licensing, encodings, and glyph names. CSS classes for
numeric positions and local raster assets are a practical first step
for tam-glot. Consolidating repeated styles lowers output size without
changing the reader.

## Decisions for tam-glot

- **Adopt** page-sized CSS containers, positioned selectable text,
  print breaks, and generated stylesheet parity with inline CSS.
- **Consider** a separate graphics layer when transformed vector paths
  and clipping are represented. Preserve text as text.
- **Reject** JavaScript for page navigation or deferred loading in the
  default document. All output assets should be local and explicit.
- **Test** at two browser zoom levels and in print layout, with
  known overlapping objects and a page of selectable text. CSS-only
  output should match the styles embedded in standalone HTML.

[HTML renderer implementation](https://github.com/pdf2htmlEX/pdf2htmlEX/tree/master/pdf2htmlEX/src/HTMLRenderer)

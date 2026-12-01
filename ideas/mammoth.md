# Mammoth

JavaScript DOCX to semantic HTML converter, BSD 2-Clause.

- **Adopt (P01)** — Map Word heading styles to HTML headings, report conversion warnings and support embedded images.
- **Design choice** — Retain supported visual properties and never load external resources from relationships.

Reviewed upstream documentation or source at the link below.

[Upstream reference](https://github.com/mwilliamson/mammoth.js)

## Work done by the reader and writer

The DOCX body reader resolves separate Word elements into an internal
document tree. The HTML writer maps Word style names to HTML paths.
The path rules can reuse existing containers across paragraphs, which
matters when several paragraphs belong to a single list or aside.
Mammoth reports conversion messages alongside its HTML. Its image
handler can embed assets or let a caller choose how to publish them.
It treats source-directed external file access as disabled by default.

Mammoth’s semantic preference is useful for headings and custom style
names. It can intentionally omit details like table borders and font
size. A style name can convey document role, while direct overrides
carry the source’s intended appearance. Keep those fields independent.

## Decisions for tam-glot

- **Adopt** semantic heading detection from style and outline level.
  Preserve explicit run styling through CSS when converting to HTML.
- **Adopt** bounded image loading through package relationships and
  embed approved raster assets as data URLs. Treat hyperlink targets
  as data and escape them independently from text.
- **Consider** user-supplied style maps once there is evidence that
  common custom templates need them.
- **Test** a custom Word style inheriting from a heading, three runs
  with different emphasis in one paragraph, and a relationship naming
  an external image. The document should retain its hierarchy and
  readable labels. It should never fetch the image.

[Body reader](https://github.com/mwilliamson/mammoth.js/blob/master/lib/docx/body-reader.js)
[HTML writer](https://github.com/mwilliamson/mammoth.js/blob/master/lib/document-to-html.js)

# docx2txt

Python DOCX extractor for text and images, MIT.

- **Adopt (P01)** — Treat headers and footers as content, and use simple UTF-8 text output for pipelines.
- **Design choice** — Read package relationships to locate the main document and related parts.

Reviewed upstream documentation or source at the link below.

[Upstream reference](https://github.com/ankushshah89/python-docx2txt/blob/master/docx2txt/docx2txt.py)

## Source-level findings

The extractor walks each XML part in document order, handling text,
tabs, line breaks and paragraph separators. The ZIP entry names
determine which headers and footers are visited, and the main body comes
between those groups. That produces useful plain text even though the
result has no page geometry. An optional image directory receives
members by basename, which can flatten distinct package paths onto the
same filename.

This is a small baseline for judging extraction completeness. It also
shows the cost of reading every matching filename in an archive. Word
may retain unused parts, and headers for multiple sections may appear in
a different order from the filenames. Selecting relationships and
section references better reflects what the user saw.

## Decisions for tam-glot

- **Adopt** the explicit mapping of OOXML text and break elements to
  UTF-8, tabs and newlines.
- **Consider** a physical-layout plain-text mode once indentation,
  columns and tab stops are captured. Keep paragraph order predictable
  for the default extraction.
- **Reject** writing ZIP entries to disk by their package names.
  Resolve images in memory and reject relationships that leave the
  package.
- **Test** a paragraph with whitespace-sensitive runs, several line
  breaks, a header and footer, and media parts with duplicate
  basenames in different package directories.

[Extraction implementation](https://github.com/ankushshah89/python-docx2txt/blob/master/docx2txt/docx2txt.py)

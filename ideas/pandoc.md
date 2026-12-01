# Pandoc

Haskell document converter, GPL version 2 or later.

- **Adopt (P01)** — Use a shared document model, explicit input and output formats, standard streams and output inference.
- **Design choice** — Pandoc prioritizes structure over formatting details. Carry page geometry and styling in tam-glot’s model, and write PDF directly.

Reviewed upstream documentation or source at the link below.

[Upstream reference](https://pandoc.org/MANUAL.html)

## Model and losses

Pandoc’s typed model distinguishes blocks from inlines. A paragraph can
contain emphasis, links, line breaks and images without splitting the
paragraph into independently laid-out blocks. Tables have separate
headers, bodies and cells. Cells retain row and column span, even when a
writer cannot represent both. This allows readers to preserve structural
information before a writer makes a target-specific decision.

Pandoc’s DOCX reader maps recognized Word styles to document roles. The
styles extension can carry custom style names into the model. Its
manual explains that a shared representation can lose source-specific
formatting even if both ends can express it. PDF uses an intermediate
format and a separate PDF engine. That split is helpful for validating
the reader independently, while its dependency model differs from this
project’s.

## Decisions for tam-glot

- **Adopt** inline style spans within an ordered block model. Give pages
  and slides a coordinate space so the same item can have a reading
  position and a visual position.
- **Adopt** explicit format overrides and stdout as a clean data stream.
  Keep discovery and loss warnings outside that stream.
- **Consider** a stable analysis-only dump for diagnosing reader/writer
  disagreements after document structures settle.
- **Test** a table with a spanning cell and an image inside a
  paragraph. HTML should preserve the semantic structures it supports.
  Markdown can use a simpler representation and report the difference.
  Verify stdin and a file with a misleading suffix produce the same
  output bytes.

[Document model source](https://github.com/jgm/pandoc-types/blob/master/src/Text/Pandoc/Definition.hs)
[DOCX reader source](https://github.com/jgm/pandoc/blob/main/src/Text/Pandoc/Readers/Docx.hs)

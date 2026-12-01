# Conversion design and its sources

Start here. The project notes give the upstream evidence, tradeoffs,
and examples that would distinguish a faithful conversion from text
extraction. [P01](../plans/P01-conversion.md) records the first build.

## What the sources changed

| Topic | Evidence | Choice and verification |
| --- | --- | --- |
| Pipeline interface | [Pandoc](pandoc.md) shows format overrides and standard streams can coexist with extension inference. | Autodetect the input by content. Deliver bytes on stdout and loss diagnostics on stderr. Compare redirected stdin with a named input. |
| Ordered document model | [Pandoc](pandoc.md) separates inline content from blocks. [python-docx](python-docx.md) exposes ordered paragraphs, tables, runs, and links. | Keep run spans in a block. Carry both document order and source coordinates. Add a mixed-style paragraph and a merged-cell fixture. |
| Word semantics | [Mammoth](mammoth.md) maps heading styles and groups related blocks. [docx2txt](docx2txt.md) extracts headers and footers around the body. | Read Word relationships and resolve styles. Preserve readable text and safe embedded images. Test unreferenced ZIP parts, multiple section headers, and nested lists. |
| Legacy slide identity | [catppt](catppt.md) provides a text baseline. Microsoft's binary format describes slide references and current edit records. | Read the active edit and resolve slide references before visiting drawing objects. Check that a referenced title appears once and a deleted slide stays absent. |
| PDF text and position | [MuPDF](mupdf.md) exposes structured text with glyph, span, and image geometry. | Decode text with ToUnicode and retain page coordinates. Test CID fonts, inline image loss, rotated pages and scan visibility. |
| Fixed layout HTML | [pdf2htmlEX](pdf2htmlex.md) couples positioned text with page backgrounds and independent packaging. | Emit selectable positioned text and raster assets. Verify that standalone and linked CSS match. |
| Visual reference | [LibreOffice](libreoffice.md) provides separate filters for legacy PPT, DOCX and PDF export. | Export layout baselines with an isolated profile. Compare page counts, dimensions and object positions with independent tools. |

## Where fidelity work pays off next

1. **Document structure.** Resolve inherited list levels and section
   references, model row spans, and retain drawing anchors inside
   paragraphs. Improved structure benefits every writer.
2. **Page and slide geometry.** Compare shape anchors, transforms and
   rotation to an independent rendering before expanding shape types.
   Keep extracted text searchable.
3. **Fonts and reading order.** Add font widths, script shaping and
   tagged PDF ordering on fixtures that actually depend on them. A
   visually placed text run and a readable paragraph are distinct
   requirements.
4. **PowerPoint inputs.** PPTX shares the package reader with DOCX.
   Verify it separately from legacy PPT, which uses binary streams.

The project borrows these design ideas. Bundled parser and font code
has its own provenance in [UPSTREAM.md](../UPSTREAM.md).

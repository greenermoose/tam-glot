# LibreOffice

C++ office suite, MPL 2.0 core, with headless Writer and Impress filters.

- **Adopt (P01)** — Use independent DOCX and legacy PPT imports and PDF export as development references.
- **Design choice** — Avoid a helper process or an installed office suite in the conversion path.

Reviewed upstream documentation or source at the link below.

[Upstream reference](https://help.libreoffice.org/latest/en-US/text/shared/guide/convertfilters.html)

## How the conversion is done

The command-line filter table separates input types and output filters.
A legacy PowerPoint file uses the Impress PowerPoint 97 import path.
PDF export is a separate filter with options for page range, image
compression, link handling, bookmarks and tagging. Writer and Impress
therefore serve as independent checks of both import and layout. A test
that calls the same import code as the converter would miss systematic
errors in page sizing, text placement and shape order.

An isolated user installation matters for repeatable reference runs.
An existing office session can otherwise accept the command through its
profile. Keep each input format and output filter explicit, place the
output in a temporary directory and verify the artifact independently.

## Decisions for tam-glot

- **Adopt** an independent baseline for DOCX pages and legacy PPT
  slides. Compare media boxes, source text, visible object order, and
  the coordinates of selected anchors before attempting pixel diffs.
- **Consider** golden snapshots rendered by a pinned office version as
  the layout model gains page masters and font metrics. Include
  line-breaking and theme-dependent cases to expose diverging defaults.
- **Reject** requiring an office profile or subprocess for conversion.
  The pipeline should also run where Impress and Writer are absent.
- **Test** separate slides with text boxes at known coordinates, plus a
  Word file containing an explicit page break and a floating picture.
  A correct slide count alone cannot prove placement or z-order.

[Headless invocation and profile options](https://help.libreoffice.org/latest/en-US/text/shared/guide/start_parameters.html)
[PDF filter parameters](https://help.libreoffice.org/latest/en-US/text/shared/guide/pdf_params.html)

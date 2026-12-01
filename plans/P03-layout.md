# P03 Visual layout

Status — Planned for 0.3.0 through 0.3.5, after P02.

## Goal

Bring common Word pages, slide decks, and born-digital PDFs closer to
the source appearance. HTML/CSS and generated PDF keep text selectable
and use the same page measurements where the source supplies them.
Extraction continues to use the logical order from P02.

## Versions and acceptance

### 0.3.0 — Share the page and drawing model

- Use point-sized page boxes, a top-left content coordinate system,
  affine transforms, an ordered paint list, and bounded clip scopes.
  Normalize each source into that model and give the PDF writer its
  coordinate conversion at the output boundary.
- Give HTML/CSS and PDF writers measurable box, path, image and text
  placement. Apply nested transforms and clips in paint order. Keep
  text and raster assets distinct. Generate inline and external CSS
  from the same rules.
- **Accept when** a model fixture with an overlapping shape, image,
  nested rotation and clip gives the same page size, transformed
  anchor coordinates and layering in both writers. Check anchors
  within 1 pt and page dimensions within 0.1 pt. Text remains
  selectable and keeps its logical order.

### 0.3.1 — Paginate flowing Word content

- Resolve page size, orientation, and margins per section. Honor
  explicit page breaks in paragraphs and section transitions. Handle
  continuous sections that share compatible page settings. Diagnose
  continuous layout the current engine cannot reproduce.
- Use measured line widths and paragraph spacing. Apply keep-with-next
  for headings and repeat marked table headers across page breaks.
  Keep rows together when they fit on a page. Place eligible headers
  and footers on their own pages and scale inline images to available
  width while retaining their proportions.
- **Accept when** a reference document with a portrait-to-landscape
  break, mid-paragraph break, repeated table header, and inline image
  has the expected page count, orientations, and boundary text in
  generated PDF. Check margins and image size within 1 pt on fixtures
  using the same fonts. Check HTML print breaks and keep screen
  content readable at a narrow viewport.

### 0.3.2 — Reproduce common slide layout

- For PPTX, resolve theme colors and placeholder geometry using slide,
  layout and master parts, with explicit slide settings taking
  precedence. For PPT, use the active master and color scheme
  records. Paint inherited artwork beneath slide content where the
  source requests it.
- Apply nested group transforms, rotation, and picture crops. Render
  rectangles, ellipses, lines, and simple paths with solid fills and
  strokes. Use the shared geometry for both writers. Mark omitted
  effects, custom shapes outside the supported subset, and live media.
- **Accept when** independent PPT and PPTX references each include two
  master styles, an override, a rotated group, a cropped picture,
  and an overlapping shape. Compare three object anchors per deck
  within 1 pt. Confirm the expected background, crop and draw order.
  One slide yields one PDF page, with the same slide order in HTML.

### 0.3.3 — Reconstruct PDF appearance in HTML

- Compose page crop and rotation with content and form transforms.
  Map supported line and cubic path drawing, solid fills and strokes,
  clip scopes, and constant fill or stroke alpha into fixed HTML
  pages. Apply the same transform to selectable text and image bounds.
- Read advances from simple and CID font widths where available. Keep
  OCR-layer text selectable with its original visibility. Carry safe
  URI and internal page links into HTML. Preserve identity conversion
  by copying validated PDF bytes.
- **Accept when** a rotated and cropped reference page, a clipped
  vector example, and a scanned page with OCR text match the expected
  extent, paint order and text visibility. Check five visible anchors
  within 1 pt on the fixed fixtures and verify link destinations.
  Report unsupported shading, blend modes and image filters.

### 0.3.4 — Improve font selection and text metrics

- Record family, weight, style and source size separately. For visual
  output, prefer a redistributable matching font already shipped for
  the milestone, then use a documented substitute. Use glyph advances
  for line breaking, and apply supported pair kerning and combining
  mark placement. Preserve original Unicode through HTML text and PDF
  ToUnicode mappings, including when a visible glyph is substituted.
- Document the regular, bold, italic and bold italic face choices.
  Run without querying host fonts. Record font provenance and surface
  a warning when a requested family or glyph cannot be represented.
- **Accept when** same-face Latin fixtures keep their expected line
  wraps and supported accented text, Greek and Cyrillic round-trip as
  Unicode. Use a font probe containing combining marks and kerning
  pairs. Compare the measured advance within 1 pt on each short line
  against a reference using the same face, style and size.

### 0.3.5 — Close the visual fidelity phase

- Keep reference files covering section pagination, slide inheritance
  and shapes, PDF fixed pages, and bundled fonts. Record how each
  reference was produced, with viewer or renderer version and font
  selection where those affect the result. Keep numeric expectations
  alongside the fixtures.
- Run all 20 routes and the structural tests from P02. For visual
  acceptance, compare page count and dimensions, named anchors and
  visible text. Inspect representative HTML at normal and narrow
  widths and open generated PDFs independently. Record any remaining
  differences that the supported subset allows.
- **Accept when** the P03 numeric checks pass, visual inspection finds
  no unexplained difference on the chosen fixtures, and Fred has
  tried the closing build. Include a physical VT conversion and a
  pipeline converting a mixed set of documents by explicit format.

## Dependencies and risks

Requires P02. Keep the executable within the approved C17, libtam and
bundled-component constraint. Independent renderers and font tools are
development references. Ordinary tests should use numeric and structural
assertions that work offline. In visual review, compare the same fonts
and page size, and record font substitution before attributing a line
wrap difference to the layout algorithm.

Bound drawing depth, path segments, image dimensions and page work.
Validate geometry before either writer emits it. Keep unsupported
features explicit so a close visual match on one sample cannot be read
as a claim about a whole format.

## Open points

Full bidirectional and complex-script shaping, OCR, exact Word layout
parity, advanced graphics and interactive Office features require
later scope. Use real examples from the fidelity review to decide
which of those to plan next.

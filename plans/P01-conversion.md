# P01 First conversion matrix

Status — In progress on 0.1.7. The automated baseline, reliability slice,
rebuild optimization (0.1.2), DOCX package/inline repair (0.1.3), the
prompt guide (0.1.4, W10), PDF reading repair (0.1.5, W11), slide
selection and picture placement (0.1.6, W12), and bounded parsing
(0.1.7, W13) passed.
Physical kernel VT acceptance of 0.1.0 and 0.1.1 is pending. The PDF
slice was renumbered from 0.1.4 to 0.1.5 because 0.1.4 shipped with W10;
slide repair and phase close moved up one version with it.

## Goal

Make the existing DOCX, PDF, PPT, and PPTX to text, Markdown, HTML, CSS,
and PDF routes reliable on representative files. Keep the terminal prompt
and command-line options working from the same conversion path. Close the
phase with a known baseline for PH02's document structure work.

## Versions and acceptance

### 0.1.0 — Establish the baseline

- Provide format detection by content, explicit input and output selection,
  stdin and stdout, the terminal prompt, and staged output publication.
- **Automated evidence recorded in W1.** All 20 routes passed. PTYs with
  `TERM=linux` and `TERM=xterm-256color` completed the prompt. Poppler
  opened generated PDFs and extracted text. Scratch install, dependency
  inspection and the tam-idol checker passed.
- **Remaining acceptance.** On a physical Linux console, use the
  no-argument prompt to export a fixture under a name with a space,
  then open the result as UTF-8 text in the console. Record the result.

### 0.1.1 — Make terminal and pipeline failures predictable

- Re-prompt on invalid interactive format or path entries. EOF cancels
  cleanly. Interrupts clean up staged output when they can be handled.
  Exercise an output path with spaces and one beginning with a hyphen.
- Keep requested document bytes on stdout. Define outcomes for a closed
  consumer, unreadable input, a failed write, duplicate destinations,
  and input/output aliases through symlinks and hardlinks. Keep the
  existing exit meanings and separate signal exits from conversion errors.
- **Automated evidence recorded in W3.** The 20 routes still pass, the
  PTYs cover success, correction, EOF and interruption, eight writers to
  one absent destination produced one winner, a failed, strict-rejected
  or interrupted named conversion preserved the file and left no
  `.tam-glot-*` sibling, and a closed consumer returned 1 promptly.
  `make sanitize` and the scratch install passed. B1 fixed the old 0600
  output mode.
- **Accept when** PTYs cover success, correction, EOF and interruption.
  Two writers targeting one absent destination without `--force` produce
  exactly one winner. A failed or interrupted named conversion preserves
  an existing file's contents and leaves no temporary sibling. A pipe
  closed by its consumer returns promptly.

### 0.1.2 — Shorten version rebuilds

- Recompile only `src/main.o` when `VERSION` changes.
- **Automated evidence recorded in W8.** `make all`, `make test`, and
  `make sanitize` passed.

### 0.1.3 — Repair Word package and inline content handling

- Resolve the main part and its relationships by namespace and part
  identity. Handle valid Strict and Transitional namespace spellings,
  relocated parts, and relative targets within the package.
- Preserve the sequence of text, tabs, line breaks, emphasis, links and
  inline pictures. Repair explicit breaks inside paragraphs. Keep
  prohibited external media and unsafe link destinations inert.
- **Automated evidence recorded in W9.** `tests/docx-fixtures.lua` and
  `tests/check.sh` verify Transitional vs. Strict namespace and
  relocated-part equivalence (byte-identical TXT, MD, HTML, CSS),
  exclusion of unreferenced main/header/footnote parts and foreign
  namespaces, exact inline picture and explicit page break order in HTML
  and generated PDF, `xml:space="preserve"` whitespace handling, and
  inert external media/unsafe links (including `--strict` exit 3).
  `make test`, `make sanitize`, and `make LUA=/usr/bin/lua test` passed.
- **Accept when** two equivalent packages using different prefixes and
  locations produce the same semantic output. A fixture with text on
  both sides of a picture and of an explicit page break preserves that
  order in HTML and the generated PDF. An unreferenced part contributes
  no content.

### 0.1.4 — Explain the prompt (shared guide, NB40)

- The no-argument prompt explains itself on `?`, Ctrl+G and Enter.
- **Automated evidence recorded in W10.** `make test` passed.

### 0.1.5 — Repair PDF reading on everyday files

- Verify classic and streamed cross-references, object streams and a
  revised incremental save. Correct content stream array handling and
  validate inherited page resources, crop boxes, and page rotation.
- Check simple encodings, ToUnicode ranges, and character spacing on
  born-digital pages. Preserve invisible OCR text in extraction and
  keep it visually hidden in HTML. Report pages with unsupported
  content streams and image filters.
- **Automated evidence recorded in W11.** `tests/pdf-fixtures.lua` and
  `tests/check.sh` cover a classic xref table, a hybrid file whose
  content object is listed only in its `/XRefStm` stream, an
  incremental save whose replacement text wins, a `/Rotate 90` page
  (accepted by `--strict`, geometry swapped in HTML), an image-only
  page, an OCR layer (`Tr 3` text extracted as text and kept under
  the `hidden` class in HTML), and ToUnicode `bfrange` destinations
  in both incrementing and array form. Normalized text matches
  Poppler's `pdftotext` where present, and PDF-to-PDF copy is
  byte-identical on every fixture. One defect was fixed: ordinary
  text on a quarter-turned page was reported as unsupported sideways
  text. `make test`, `make sanitize`, and `make LUA=/usr/bin/lua test`
  passed.
- **Accept when** tests cover both cross-reference representations,
  incremental replacement, one rotated page, and image-only and
  OCR-layer pages. Compare exact page order and normalized text with
  an independent reader. PDF identity output is byte-identical on
  accepted inputs. Text output for a scan with no text fails cleanly.

### 0.1.6 — Repair slide selection and picture placement

- In binary PPT, follow active persist and outline references without
  duplicating title text. Cover both CFB sector sizes used by the
  reader and the mini-stream path. In PPTX, follow presentation
  relationships independently of file names and numeric slide IDs.
- Match the known anchors and dimensions of a raster picture in HTML
  and PDF. Diagnose missing picture relationships and broken references
  with the relevant slide number.
- **Automated evidence recorded in W12.** `tests/slide-fixtures.lua` and
  `tests/check.sh` cover a PPTX with renamed/reordered parts following
  relationship order, known-anchor pictures in both formats (CSS
  `144x72pt` offset, `288x144pt` size on the `793.750x446.500pt` canvas;
  generated PDFs embed the image and keep two pages), CFB repacks at
  512- and 4096-byte sectors with mini-stream streams reproducing
  `deck.ppt` text exactly, a revised binary PPT (appended slide record
  remapped by a new persist directory and UserEditAtom) showing the
  new text once with no stale or duplicated title text, and broken
  picture references diagnosed by slide number with `--strict` exit 3.
  One defect was fixed: picture-loss diagnostics in both readers named
  no slide. `make test`, `make LUA=/usr/bin/lua test`, and
  `make sanitize` passed.
- **Accept when** a revised binary PPT, a PPTX with reordered part names,
  and a pair of independent picture fixtures all preserve the expected
  visible slide count and text order. Compare three known anchors and
  both canvas dimensions in each format, within 1 pt in simple fixtures.

### 0.1.7 — Close the reliability phase

- Extend failure tests to truncated ZIP/XML, invalid compound-file
  sector chains, cyclic references, and input or decoded data that
  reaches a configured limit. Document limits and distinguish malformed
  input from recognized content that was only partially converted.
- Make strict-mode outcomes consistent across supported readers. Report
  recognized omissions on stderr. A strict rejection writes neither a
  completed output file nor a document to stdout.
- **Automated evidence recorded in W13.** `tests/bounded-fixtures.lua`
  and `tests/check.sh` cover truncated XML in a valid ZIP and
  mid-stream raw truncations of all four formats, CFB FAT cycle and
  out-of-range chains, direct and branching PDF page-tree cycles, and
  a deflated part claiming 300 MiB uncompressed (limit message, no
  output, existing destination preserved). The stroked-path PDF
  converts with a loss warning and `--strict` rejects it with exit 3
  and no stdout or file. Fixed: PDF page-tree total-visit bound and
  DOCX-only wording in shared Office diagnostics. `make test`,
  `make LUA=/usr/bin/lua test`, and `make sanitize` passed; clean
  rebuild is offline (ldd: libc only); scratch install/uninstall and
  one binary-output pipeline (PPTX to PDF, 2 pages in pdfinfo) passed.
- **Accept when** the full matrix, sanitizer suite, and bounded failure
  cases pass. Verify a clean offline build, executable dependencies,
  and install and uninstall under a scratch prefix. Confirm one physical
  VT conversion and one binary-output pipeline on the closing build.
  (Automated checks pass; the physical VT conversion on the closing
  build still waits for Fred.)

## Dependencies and risks

Use the current bundled sources, C17 and libtam. LibreOffice and Poppler
are independent development references. Keep the base fixtures runnable
without either. Record an expected result and what produced it for each
new golden fixture. Test partial writes against a scratch destination
and test input limits with small parameterized cases where possible.

## Open points

Physical VT acceptance for 0.1.0 is still pending. Sections, nested
structures and logical PDF reading belong to P02. General rendering
and font matching belong to P03.

# tam-glot roadmap

tam-glot converts documents in a Linux kernel VT, a terminal emulator,
or a pipeline, preserving source content and layout where the target allows.

- **Current version:** 0.2.2 on `dev`.
- **Progress:** Zero of three phases are complete. The 20-route fixture
  matrix, PTY checks, 0.1.1 reliability work, the 0.1.3 DOCX package
  and inline content repair, the 0.1.4 prompt guide (W10), the
  0.1.5 PDF reading repair (W11), the 0.1.6 slide selection and
  picture placement repair (W12), and the 0.1.7 bounded-parsing
  phase close (W13) pass. Physical VT trials of 0.1.0 and 0.1.1 are
  pending, as is the closing-build VT conversion. 0.2.1 resolved
  DOCX heading and list inheritance, numbering restarts, and merged
  table cells (W15), and 0.2.2 bound Word headers and footers to
  their sections and resolved notes, bookmarks, links, fields and
  revisions at their anchors (W16). 0.1.2 shortened
  rebuilds (W8) and 0.1.4 took the prompt guide, so the planned rows
  were renumbered twice. PH01 automated work is complete. PH02
  opened at 0.2.0 (W14, the shared semantic model) while Fred's VT
  trial remains a separate residual; PH01 stays In progress on it.
- **Versioning:** The minor number identifies the phase. The patch
  number tracks the ordered milestones and fixes within it.

## Phase summary

| Phase | Versions | Goal | Plan | Status |
| --- | --- | --- | --- | --- |
| PH01 | 0.1.0–0.1.7 | Verify the first matrix and fix losses in the existing format and CLI contract | [P01](plans/P01-conversion.md) | In progress |
| PH02 | 0.2.0–0.2.5 | Make section, table, list, slide, and PDF reading structure available to the writers | [P02](plans/P02-fidelity.md) | In progress |
| PH03 | 0.3.0–0.3.5 | Improve pagination, drawing placement, and typography with measured visual comparisons | [P03](plans/P03-layout.md) | Planned |

## Phases and milestones

### Phase PH01: First conversion matrix (0.1.x) — [P01](plans/P01-conversion.md)

| Version | Milestone | Status |
| --- | --- | --- |
| 0.1.0 | Build the C17 CLI, VT prompt, four readers, and five outputs. Verify the 20 routes and try the physical console. | In progress |
| 0.1.1 | Make prompt cancellation, retries, pipe failures, and output conflicts predictable. Verify that failed conversion leaves named destinations intact. | In progress |
| 0.1.2 | Shorten rebuilds after version bumps by recompiling only the versioned object (W8). | Done |
| 0.1.3 | Repair DOCX inline text and package resolution. Cover namespace variants, whitespace, mixed runs, and embedded image order (W9). | Done |
| 0.1.4 | Explain the prompt on `?` or Ctrl+G (shared guide, NB40). | Done |
| 0.1.5 | Repair PDF page traversal, stream decoding, and text extraction on everyday PDFs. Verify hidden text and image-only pages. | Done |
| 0.1.6 | Repair PPT and PPTX slide identity, outline references, and raster asset placement. Check both formats independently. | Done |
| 0.1.7 | Verify bounded parsing and consistent loss reporting across the matrix. Confirm offline builds, install, and cleanup. | Done (VT trial pending) |

### Phase PH02: Document structure (0.2.x) — [P02](plans/P02-fidelity.md)

| Version | Milestone | Status |
| --- | --- | --- |
| 0.2.0 | Introduce ordered semantic content with explicit sections, nested lists, cells, and references alongside fixed-page objects. | Done (W14) |
| 0.2.1 | Resolve DOCX heading and list inheritance, nesting, and restarts. Preserve merged table cells and text order. | Done (W15) |
| 0.2.2 | Attach Word headers and footers to sections and bind footnotes, endnotes, bookmarks, and links to their references. | Done (W16) |
| 0.2.3 | Resolve slide titles, list levels, notes, and safe links through the distinct PPT and PPTX reader paths. | Planned |
| 0.2.4 | Extract logical PDF text using tags and ActualText when available, with a tested fallback for untagged and multicolumn pages. | Planned |
| 0.2.5 | Verify structure across all writers with shared expected text and feature-specific assertions. Clarify which target formats simplify each feature. | Planned |

### Phase PH03: Visual layout (0.3.x) — [P03](plans/P03-layout.md)

| Version | Milestone | Status |
| --- | --- | --- |
| 0.3.0 | Establish shared page geometry, drawing transforms, clipping, and paint order. Prove agreement between HTML/CSS and generated PDF. | Planned |
| 0.3.1 | Paginate Word sections with margins, breaks, headers, footers, table headers, and inline image sizing. | Planned |
| 0.3.2 | Render slide layout and master layers, theme colors, rotated groups, simple paths, and cropped pictures in PPT and PPTX. | Planned |
| 0.3.3 | Reconstruct supported PDF graphics and text placement in HTML, including crop and rotation, clipping, and transparency. | Planned |
| 0.3.4 | Improve font selection, spacing, kerning, and Unicode extraction with deterministic font assets and explicit fallback reporting. | Planned |
| 0.3.5 | Run the full fidelity comparison against independent references and verify a mixed set of documents in the VT prompt and a pipeline. | Planned |

## How a milestone is done

Its phase plan defines the expected output and checks. Run the full
regression suite and the milestone-specific checks, record the evidence
in `work/`, and have Fred try the build. Update `VERSION` for code
changes and update the phase plan and roadmap status in the same change.

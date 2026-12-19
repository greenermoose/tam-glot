# Linux file-conversion programs for tam-glot — research report

**Date:** 2026-12-19  
**Component:** **tam-glot**, Tamlinux's file-conversion component  
**Centre of gravity (Fred, 2026-12-19):** faithful conversion for **editing and archiving**, not text-first terminal reading.  
**Companion spreadsheet:** `linux-file-conversion-programs-2026-12-19.csv` (same folder)

> Nothing in this catalog was run-tested on Fred's Arch machines. Performance and fidelity claims are the projects' own unless stated otherwise; no fidelity percentages are claimed, because none were benchmarked here. This is a sampled long tail, not a census.

## Executive summary

1. **Faithful editing/archiving conversion on Linux today means, in practice, blessing a layout engine you do not embed.** LibreOffice/`soffice` is the open fidelity ceiling for Word/Excel/PowerPoint/Visio/Publisher/legacy formats; ONLYOFFICE is the OOXML-native contrast (AGPL + §7 terms); Collabora is the sandboxed-service form of LibreOffice. Everything else is either structure-faithful (Pandoc AST, Mammoth style maps, Document Liberation librevenge callbacks), data-faithful (ssconvert, calamine, Excelize, openpyxl semantics), render-faithful (PDF via LibreOffice/Ghostscript/MuPDF), or text-only rescue (antiword, catdoc, docx2txt). tam-glot's first job is to **label which rung produced an output** and report loss, not to pretend the rungs are one thing.
2. **The 2026-12-01 framing still holds, verified fresh:** LibreOffice = layout fidelity, Pandoc = structure, Mammoth = clean semantic HTML (deliberate visual loss), docx2txt/python-docx = text/object-model. For tam-glot's editing/archiving centre, that ordering inverts in importance: layout/editable first, structure second, text as preview/search fallback.
3. **Legacy binary Office is a parser-family problem, not a format-by-format problem.** Apache POI (OLE2/POIFS under HWPF/HSSF/HSLF, OpenXML4J under XWPF/XSSF/XSLF) and the Document Liberation libraries (libwpd, libwps, libetonyek, libvisio, libmspub → librevenge → libodfgen/writerperfect) are the two reusable seams. Reimplementing OLE2/OOXML parsing in tam-glot would repeat their decades of hostile-file lessons (calamine RUSTSEC DoS fixes, catdoc CVEs, pypdf resource-exhaustion advisories).
4. **PDF is the best-served archival format and the clearest licence minefield.** qpdf and pdfcpu (Apache-2.0), Tesseract (Apache-2.0), PDF.js/PDFBox (Apache-2.0) are clean foundations; Poppler is GPL when linked; MuPDF/PyMuPDF/Ghostscript/iText/cpdf are AGPL-or-commercial. Subprocess vs linking vs bundling vs network service must not be conflated.
5. **Universal extractors split into three different jobs** — deterministic extraction (Tika, MarkItDown, Xberg), document understanding (Docling, Marker/Surya, MinerU, Unstructured), and format-to-format orchestration (ConvertX, VERT, Stirling-PDF, cloud services). ML weights carry separate, often restricted licences (Surya/Marker OpenRAIL-M, Nougat CC-BY-NC) and gigabyte footprints; they are optional backends, never a base install for old laptops.
6. **Attachments are hostile input.** The credible patterns converge: container-aware detection before opening (libmagic + Tika's lesson), plain-language macro triage (oletools/XLMMacroDeobfuscator), parse in a disposable no-network resource-limited process (bubblewrap, tika-server, Dangerzone/Qubes pixel-rebuild), never auto-open, visible provenance. Dangerzone's rasterise-and-rebuild is the safe-*reading* path; it deliberately destroys editability, so it complements — never replaces — faithful conversion.
7. **Real gaps remain:** OneNote `.one` has no mature Linux converter found (watch item only); Apple Pages/Numbers/Keynote fidelity via libetonyek is partial for newer iWork; Publisher/Visio/Project/Access are delegate-or-skip formats. tam-glot should say “recognised, no safe faithful converter” rather than fail silently or emit empty text.

## Scope and Fred's answers

All three scope questions are settled (2026-12-19):

- **Name:** tam-glot.
- **Centre of gravity:** faithful conversion for editing and archiving — round-trip editability, styles, tables, formulas, tracked changes/comments, embedded objects, fonts, PDF/A-style archival output, metadata/provenance preservation, and loss reporting. Text extraction is a secondary/fallback rung for search and preview.
- **Programs:** no must-not-miss or ruled-out list — “do good research on your own.” Media/image/audio/video converters therefore stay **adjacent/boundary, counted separately**, included only where they teach tam-glot a lesson. That default is retained and noted here for correction.

**Main scope:** Linux-usable programs/libraries converting or extracting document/office/proprietary attachment formats: headless office suites, Word/RTF, Excel/spreadsheet, PowerPoint, Visio/Publisher/Outlook/OneNote/Access/Project/Works/WordPerfect/Lotus-era formats, PDF conversion/extraction/repair/OCR, universal extraction/document understanding, format detection, safe-attachment handling, and historical/influential converters.

**Adjacent/boundary (separate count):** media/archive/ebook converters, cloud-only services, tabular/AI-framework/search layers, and GUI/authoring tools with no conversion seam, kept only for transferable lessons.

Tamlinux context honoured throughout: Arch rootstock, Wayland (not X11), Ta/tam-atom, tam-pane, tam-last; Lua 5.5 written 5.4-compatible (LuaJIT/Luau-tied tools flagged); no Hyprland/paru assumptions.

## Method and count reconciliation

Five parallel category research passes (office/Word; spreadsheet/presentation/proprietary; PDF; universal extraction; detection/safety/historical/boundary) were reconciled and deduplicated by the coordinator: LibreOffice, Calligra, Apache POI, NPOI, catdoc, antiword, wv, Document Liberation libraries, Stirling-PDF, Dangerzone, ExifTool, mat2, Tika, Surya, Marker, pdf2htmlEX, StarOffice, KOffice and AbiWord each appear **once** in the CSV, in their primary category, with cross-format reach noted in the row.

Developer/language/repo/licence/status were checked against primary sources (official repo/site/docs) where possible. Repo URLs are copied from research results, never guessed from a name; where no public repo was found the CSV says so and notes where researchers looked. **Partial verification** in the CSV means at least one field (often exact version, maintainer, licence sub-clause, or full format matrix) rests on secondary/package sources — it does not mean the program's existence is in doubt.

Script-verified counts (Python `csv` count over the delivered CSV, run 2026-12-19):

| Category | Rows |
|---|---:|
| General/headless office | 12 |
| Word/RTF | 20 |
| Spreadsheet | 16 |
| Presentation | 5 |
| Other proprietary formats | 13 |
| PDF | 28 |
| Universal extraction | 20 |
| Format detection | 7 |
| Safe-attachment/security | 11 |
| Historical/dead/influential | 11 |
| **Main subtotal** | **143** |
| Adjacent/boundary | 29 |
| **Total** | **172** |

Checks: 143 + 29 = 172; no duplicate names; no empty fields. **129 rows carry partial-verification flags; 31 rows have no public repo found** (mostly proprietary, historical, or registry/service entries). Long tail sampled, not a census.

## The fidelity ladder (primary lens)

tam-glot should name these rungs in UI, logs, and file provenance. Moving down the ladder loses editability; moving up costs footprint and parser risk.

| Rung | Meaning | Typical producers | Right for |
|---|---|---|---|
| **Editable-faithful** | Converted file can be edited and round-tripped with styles, tables, formulas, comments/tracked changes, embedded objects substantially intact; losses reported | LibreOffice (ODF↔OOXML), ONLYOFFICE (OOXML-native), python-docx/openpyxl/python-pptx object models (no rendering/field recalculation), Jackcess (Access write) | Editing a received attachment; archiving an editable rendition alongside the original |
| **Render-faithful** | Pages look right; editing is not the point | LibreOffice→PDF, Ghostscript pdfwrite/PDF/A, MuPDF, Aspose/Spire (proprietary ceiling), pdf2htmlEX (historical HTML) | Archival rendition (PDF/A), printing, sending a fixed copy |
| **Structure-faithful** | Headings/lists/tables/reading order preserved; visual styling simplified or dropped by design | Pandoc AST, Mammoth style maps, Docling/MinerU/Marker structured output, pptx2md heading reconstruction, GROBID TEI | Republishing, notes, accessible HTML/Markdown, search with structure |
| **Data-faithful** | Cell values/formulas/types preserved; presentation secondary | ssconvert (recalculates), calamine/fastexcel, Excelize, csvkit, mdbtools, DuckDB excel (boundary) | Spreadsheet/database attachments → CSV/SQLite/Parquet for analysis |
| **Text/searchable** | Plain text, or OCR text layer over a scan | antiword, catdoc, docx2txt, xlsx2csv, pdftotext, OCRmyPDF/Tesseract, Tika/MarkItDown/Xberg extraction | Preview in tam-last, indexing, triage — **fallback, not the goal** |
| **Metadata only** | Facts about the file, no content conversion | file/libmagic, Siegfried/DROID/PRONOM, ExifTool, oleid | Identification, provenance, archival inventory, deciding what to do next |
| **Safe-pixel** | Rasterise and rebuild; structure/text deliberately destroyed | Dangerzone, Qubes qvm-convert-pdf, pdf-redact-tools (historical) | Reading an untrusted attachment when safety beats editability |

**Known/documented losses vs unmeasured:** Mammoth's visual loss, python-docx/openpyxl's lack of rendering/formula evaluation, ExcelJS streaming's style-off default, SheetJS CE/Pro feature split, msgconvert's admitted incompleteness, MPXJ's inability to write native MPP, and Dangerzone's structure loss are documented by the projects. Round-trip fidelity of LibreOffice/ONLYOFFICE/Calligra on any specific attachment class (tracked changes, SmartArt, pivot caches, embedded OLE, font substitution) is **unmeasured here** — tam-glot needs its own round-trip test corpus before claiming it, and a loss report per conversion (what was dropped: macros, external links, embedded objects, comments, revisions, fonts) rather than a fidelity percentage.

## Format-coverage matrix for email attachments

Approach key: **E** editable-faithful, **R** render-faithful, **S** structure, **D** data, **T** text only, **M** metadata/identification, **—** none found in this research. “Best open route” is a research summary, not an adoption decision.

| Format | Best open route found | Rung | Notes |
|---|---|---|---|
| .doc (Word 97-2003) | LibreOffice; POI HWPF (limited); AbiWord/wv; antiword/catdoc rescue | E/R, T | Binary OLE2; macro triage via oletools before opening |
| .docx/.docm | LibreOffice / ONLYOFFICE; python-docx round-trip; Pandoc/Mammoth structure | E/R/S | .docm macros: never execute; strip/report |
| .rtf | LibreOffice/AbiWord; UnRTF/Ted; oletools RTF analysis | E/S/T | RTF is a classic exploit carrier; parse sandboxed |
| .odt/.ods/.odp | LibreOffice/Calligra native; Pandoc (odt) | E/R | Archival editable target candidates |
| .xls | LibreOffice; ssconvert (recalc); POI HSSF; xlrd (read) | E/D | XLM macros possible; check XLMMacroDeobfuscator lesson |
| .xlsx/.xlsm/.xlsb | LibreOffice; ssconvert; calamine/Excelize/openpyxl; pyxlsb (xlsb, limited) | E/D | Cached values vs formulas must be surfaced; .xlsm/.xlsb macro risk |
| .csv/.tsv | csvkit, Miller (boundary), ssconvert | D | Dialect/encoding sniffing; formula-injection on export is a safety issue |
| .ppt | LibreOffice; POI HSLF; catppt text | E/R/T | Legacy binary; animations/transitions loss unmeasured |
| .pptx | LibreOffice/ONLYOFFICE; python-pptx; pptx2md | E/R/S | SmartArt/charts fidelity unmeasured |
| .pdf | qpdf/pdfcpu structure; Poppler/MuPDF render/extract; Ghostscript/OCRmyPDF PDF/A; PDFBox Preflight validate | R/S/T + archival | Best archival tooling; licence split is the constraint |
| .msg | extract-msg (GPL-3.0), msgconvert (Perl), POI HSMF | S/T + attachments | Embedded .msg recursion; compressed RTF body |
| .pst/.ost | libpst/readpst → mbox/eml; libpff forensic fallback (alpha) | S/D | Work on copies; damaged PSTs may need libpff |
| .mdb/.accdb | mdbtools → CSV/SQL (read-only); Jackcess/UCanAccess write/SQL (JVM) | D/E | Read-only is fine for conversion; write needs JVM |
| .vsd/.vsdx | LibreOffice via libvisio; POI HDGF/XDGF | E/R/S | Delegate; do not reimplement |
| .pub | LibreOffice via libmspub; POI HPBF | R/S | Otherwise unreadable on Linux |
| .one (OneNote) | **None mature found**; onenote_parser watch item (unverified) | —/M | Say recognised-but-no-safe-converter; do not emit empty output |
| .mpp (Project) | MPXJ → MSPDI/MPX/XER (no native MPP write) | S/D | JVM helper or clear skip |
| .wpd (WordPerfect) | libwpd/writerperfect → ODF; LibreOffice | E/S | Sustainable-Practice-era files |
| .wps/.wks (Works) | libwps/writerperfect; ssconvert (wks) | E/D/S | Legacy rescue |
| .pages/.numbers/.key | libetonyek via LibreOffice/writerperfect (newer iWork partial) | E/S (partial) | Mac-intake relevance; fidelity weak spot, flag it |
| Lotus/Quattro/AmiPro-era | ssconvert (Lotus/Quattro), LibreOffice filters, SheetJS format list | D/E (partial) | Long tail; verify per format before promising |
| Archives .zip/.7z/.rar | libarchive/bsdtar, 7-Zip (boundary) | Container | List-first (lsar lesson); entry/size/ratio/traversal limits; unRAR restriction |
| Images/media | ImageMagick/GraphicsMagick/FFmpeg/SoX/HandBrake (boundary) | R/transcode | Delegate; show stream-copy vs re-encode; policy/sandbox |
| .epub/.mobi | Calibre ebook-convert (boundary), MuPDF, Pandoc | S/E | EPUBCheck validation lesson for archival QA |

## Category notes

### General/headless office (12)
LibreOffice is the engine; unoserver/JODConverter are the daemon patterns (persistent listener/process pool beats spawning `soffice` per file; unauthenticated listener ports are the known hazard); unoconv is deprecated. Collabora adds per-document jails and WOPI. ONLYOFFICE's OOXML-native model is the fidelity contrast case — and its AGPL+§7 terms plus NPOI's binary fee and EPPlus's Polyform switch are the licence traps to record per version. writerperfect/libodfgen show the Document Liberation shape: many parsers, one librevenge IR, ODF/EPUB writers.

### Word/RTF (20)
Editable-faithful: LibreOffice, python-docx round-trip (unknown parts preserved), docx4j schema model, docxtpl template-in-document. Structure: Pandoc, Mammoth (style-map DSL, warnings channel, explicit non-sanitisation). Rescue/text: antiword, catdoc, wv (XML-configured output), docx2txt, UnRTF (config backends), Ted (RTF-native, X11-era). WordGrinder is the Tamlinux-spirit editor but its Lua 5.1/LuaBitOp/Luau heritage conflicts with Fred's 5.4-compatible rule; Pandoc's embedded Lua version needs checking against that rule before relying on filters. Aspose.Words/Spire.Doc/Syncfusion DocIO mark the proprietary fidelity ceiling — benchmark, not bundle.

### Spreadsheet (16)
ssconvert is the model native CLI: discoverable importer/exporter registry, explicit exporter IDs, recalculation. The recurring fidelity decisions tam-glot must expose: **cached values vs formulas** (openpyxl `data_only`), **styles on/off defaults** (ExcelJS streaming), **sheet selection**, **merged cells**, **date systems**. calamine (Rust) and Excelize (Go) are the single-binary helper candidates; fastexcel shows parse-once columnar Arrow. SheetJS has the broadest format list and the worst distribution/licence friction. csvkit is the CLI-UX model; pyexcel/tablib show plugin-facade and Set/Book abstractions. xlrd's deliberate narrowing to .xls is honest-scope done right.

### Presentation (5)
python-pptx (object model, no rendering, coasting maintenance) + pptx2md (fuzzy heading reconstruction — hierarchy is the hard part) cover structure; LibreOffice/ONLYOFFICE cover faithful rendering; Aspose.Slides/Spire.Presentation are proprietary benchmarks with trial caps. Legacy .ppt goes through LibreOffice/POI HSLF/catppt.

### Other proprietary formats (13)
Delegate, don't reimplement: libvisio, libmspub, libwps, libetonyek (Document Liberation), MPXJ (Project), Jackcess/UCanAccess (Access write/SQL), libpst/readpst + libpff (Outlook archives), extract-msg/msgconvert (.msg; GPL vs Perl-licence bundling difference matters), mdbtools (Access read). OneNote is the honest gap.

### PDF (28)
Structure/repair/archival: qpdf (QDF inspection mode, content-preserving), pdfcpu (single Go binary), pikepdf (qpdf object API), Ghostscript + OCRmyPDF + PDFBox Preflight for PDF/A production and validation, img2pdf lossless scan wrapping, unpaper+Tesseract scan pipeline. Extraction: Poppler utilities, MuPDF structured text, pdfminer.six/pdfplumber (visual-debug overlays — show *why*), Camelot quality metrics, Tabula region-select preview. ML OCR (Surya/Marker/EasyOCR/PaddleOCR/GROBID) is optional-profile material with weight-licence checks. PDF Arranger is the visible-pages UX reference. Stirling-PDF catalogues user-facing operations; its open-core licence split and Java/web weight keep it a reference, not a component.

### Universal extraction (20)
Tika is the long-tail reference (detection + recursive embedded extraction + forked isolation) at JVM cost; tika-server/Solr/Elasticsearch show the isolation/limits evolution. MarkItDown is the small registry to copy (Markdown rung only). Docling's typed document tree + lossless JSON is the best structured IR; Unstructured's typed elements and Haystack's component contract are plugin-design references. Xberg (Rust, C FFI) is the strongest native candidate to study; Kreuzberg's version-sensitive licence and Extractous's dormant GraalVM-Tika are the cautionary tales. Marker routing — cheap deterministic first, ML only for bad pages — is the old-hardware principle. ExifTool/mat2 belong in every conversion: visible metadata inventory, cleaned copy never in place, honest “some metadata may remain.”

### Format detection (7)
libmagic is the baseline; Siegfried/DROID/PRONOM add preservation-grade version identification and persistent IDs for archiving; TrID contributes ranked-candidates-with-confidence UX (licence unsuitable); Magika adds ML second opinion (cost/explainability unproven on old hardware); python-magic is the thin-binding pattern for a future Lua binding. Tika's container-aware lesson — a .docx is a zip, an .xls is OLE2, declared type is a hint not an override — belongs in tam-glot's detector even if Tika itself is never shipped.

### Safe-attachment/security (11)
Dangerzone/Qubes (pixel-rebuild), oletools/ViperMonkey/XLMMacroDeobfuscator/olefile (triage and emulation, not execution), ClamAV (scanning ≠ sanitising), bubblewrap (best-fit sandbox: unprivileged, policy-neutral, explicit mounts), Firejail (mine profiles, avoid SUID default), gVisor (stronger boundary, optional tier), pdf-redact-tools (true redaction removes underlying data). See Security below.

### Historical/dead/influential (11)
StarOffice→OpenOffice.org→LibreOffice lineage; KOffice filter/frame model; MacLinkPlus transparent open-time translation as UX north star; ClarisWorks one-file-many-modules trap; Lotus/WordPerfect/Applix suite-war filters; pdf2htmlEX faithful-HTML + font-legality disclosure; pdfsandwich composable OCR pipeline; Nougat image-only maths with non-commercial weights.

### Adjacent/boundary (29)
ConvertX's format-graph discovery and VERT's local-first WASM UX; cloud services (CloudConvert/ConvertAPI/Zamzar/Online-Convert) as breadth/API comparators whose upload model tam-glot exists to replace; ImageMagick delegate+policy complexity, FFmpeg stream-copy vs transcode, HandBrake presets-with-visible-settings, Calibre input→IR→output pipeline, libarchive streaming + caller-set limits, 7-Zip breadth + unRAR restriction, unar list-first, EPUBCheck validate-before/after. AI/search layers (LlamaIndex/LangChain/txtai/Lucene) teach dispatch contracts and ecosystem-churn avoidance, not conversion.

## Archiving angle

For tam-glot's centre of gravity, a conversion should produce a **bundle**, not just a file:

- **Original preserved byte-for-byte** with checksum, format identification (MIME + PRONOM ID where available), and source provenance (sender/message, date received — via the email program, not invented by tam-glot).
- **Editable rendition** in an open format (ODF for office documents is the obvious candidate; the choice is Fred's) plus, where useful, a **render rendition** (PDF/A) and a **structure/text rendition** for search.
- **Conversion log**: tool + version, rung, options, warnings, and an explicit **loss report** (macros stripped, external links, embedded objects, tracked changes/comments, fonts substituted, formulas vs cached values, metadata removed/kept).
- **Validation**: re-open/validate the rendition (PDF/A Preflight-style checks, EPUBCheck lesson, ODF validation), verify checksums, and fail loud on empty/silent extraction — an empty text file is a failed conversion, not a success.
- **Migration readiness**: signature-based identification (Siegfried/DROID lesson) so a future tam-glot can inventory an archive and re-convert before formats rot.

## Security: attachments are hostile input

- **Never auto-open, never execute macros.** DOCM/XLSM/PPTM/XLSB and legacy DOC/XLS/PPT can carry VBA and Excel-4.0 XLM macros; RTF and PDF are exploit carriers; OOXML can carry external links/relationships (XXE-style and remote-template risks), embedded OLE objects, and zip-bomb containers. Conversion must strip or quarantine active content and say so in the loss report.
- **Detect before parsing:** extension is a claim; libmagic/container inspection (zip vs OLE2 vs PDF) decides the parser. Mismatch between declared and detected type is itself a visible warning.
- **Triage in plain language:** oletools-style panel — “macros present / auto-run / shell or network calls / external links / embedded objects” — before the user chooses faithful-convert, safe-pixel, or discard.
- **Parse disposable:** bubblewrap-style sandbox (no network, empty home, selective binds, seccomp, CPU/memory/time/output-size quotas) for every parser, including “trusted” ones; parser CVEs (catdoc, calamine, pypdf) are a when, not an if. A resident conversion daemon must authenticate its socket — the unoserver unauthenticated-port hazard is the anti-pattern.
- **Archive limits are tam-glot's job:** entry count, total uncompressed size, compression ratio, nesting depth, path traversal — libarchive/7-Zip provide mechanisms, not a canonical policy. No researched standard limit set was found; this is a design decision for Fred.
- **Metadata is both provenance and leak:** preserve it in the archival bundle; strip it (mat2/ExifTool, cleaned copy, show-before-clean) on share/export. State limits plainly: metadata cleaning is not content anonymisation, scanning is not sanitising, pixel-rebuild loses text/structure, and no converter makes a hostile file “safe” in all senses.

## Dependency and footprint honesty for old hardware

Headline package size is not footprint; the full dependency path is. Classes, as estimates from architecture (not measurements):

- **Small native C/C++/Go/Rust tools** (libmagic, qpdf, pdfcpu, ssconvert/Gnumeric, mdbtools, libpst, Tesseract, bubblewrap, calamine/Excelize helpers, Xberg core without models): the only class that belongs in a base Tamlinux install, and even then as separate subprocesses with visible costs.
- **Python stacks** (MarkItDown, pdfminer.six, openpyxl, extract-msg, mat2): modest alone, sprawling in aggregate (textract/Unstructured dependency trees, Poppler/Tesseract native deps). Optional profiles with per-backend visibility.
- **JVM stacks** (Tika, POI, PDFBox, docx4j, Jackcess, MPXJ, Stirling-PDF, DROID): startup/RAM and a resident-service temptation; start on demand, sandbox, never at login by default. Extractous's GraalVM-native Tika shows the escape hatch and its build complexity.
- **ML/document-understanding** (Docling VLM, Marker/Surya ~1.4 GB weights before inference stack, MinerU, PaddleOCR/EasyOCR PyTorch): newer-machine optional backends; weight licences checked separately from code.
- **Full suites/services** (LibreOffice, Collabora, ONLYOFFICE, ConvertX/Docker): fidelity or breadth ceilings to bless as external/optional, not embed. LibreOffice headless also needs profile-dir isolation and font packages — fonts are part of fidelity and part of footprint.

No benchmarks were run; any “fast/light” wording in the CSV is architectural or the project's own claim.

## Lessons / proposals for tam-glot (proposals only — no decision recorded)

1. **Converter registry with rungs:** each backend declares input formats (by detected type, not extension), output formats, rung (editable/render/structure/data/text/metadata/safe-pixel), licence, footprint class, and known losses. UI shows the rung and backend before converting — visible applied tags, in Tamlinux terms. ConvertX's format graph and ssconvert's `--list-importers/exporters` are the discovery models.
2. **Bless, don't embed, the fidelity ceiling:** LibreOffice as an optional external backend via a unoserver-style persistent listener (authenticated, sandboxed, profile-isolated), with Pandoc/Mammoth/Document-Liberation/ssconvert/qpdf-class tools for structure/data/PDF rungs. Ship-vs-bless is Fred's call (open question).
3. **One IR seam, many parsers/writers:** librevenge callbacks, Pandoc AST+filters, DoclingDocument, and Calibre's input→OEB→output all point the same way. A small tam-glot IR for structure/text renditions, with Lua 5.5/5.4-compatible filter scripts (local helpers, return one table; flag LuaJIT/Luau-tied backends like WordGrinder as conflicting).
4. **Loss reporting as a first-class output:** every conversion emits a human-readable log (tool/version/rung/options/warnings/dropped features) stored with the archival bundle. Silent empty extraction, silent style loss (ExcelJS lesson), and silent formula-to-value flattening are bugs.
5. **Pipeline composition:** tam-glot as composable CLI verbs (detect → triage → convert → validate → log) usable from tam-clam, previewable in tam-last, and invoked by the email program on attachments without auto-opening. stdout/file contracts explicit; sheet/section selection visible (csvkit/pptx2md lessons).
6. **Cache renditions with provenance:** converted outputs cached by original checksum + backend/version/options, so re-opening an attachment is instant and auditable; cache invalidation when a backend updates.
7. **Cheap path first:** deterministic parsers before OCR/ML (Marker routing); embedded text before rasterising; structure before pixels — pixels only when safety or scan quality demands it.
8. **Licence as a registry field, checked per version:** code vs model weights vs wrapped tools recorded separately (Stirling-PDF, Marker/Surya, SheetJS, NPOI, EPPlus, Kreuzberg lessons). AGPL/GPL subprocess boundaries documented, not assumed.
9. **Fail-loud gaps:** recognised-but-no-converter (OneNote), partial fidelity (newer iWork, Publisher/Visio), and alpha tools (libpff) get explicit user-visible messages with the original preserved.

## Open questions for Fred

1. **Archival target formats:** ODF for editable renditions and PDF/A for render renditions — adopt, or prefer OOXML-preserving round-trip as the archival editable form?
2. **Ship vs bless:** bundle a small native core (detection, PDF structure, spreadsheet data, legacy rescue) and bless LibreOffice/Pandoc/Tika-class backends as optional installs — or ship more and accept footprint?
3. **Loss-report strictness:** warn-and-continue, or block conversion when macros/external links/embedded objects/tracked changes would be dropped?
4. **Sandbox model:** bubblewrap per conversion as default, with Dangerzone-style pixel-rebuild as the untrusted-reading path — acceptable container/weight trade on old hardware?
5. **Archive limits policy:** entry-count/size/ratio/nesting limits for zip-family attachments (no researched standard found).
6. **ML backends:** any Docling/Marker-class optional profile, given weight licences and gigabyte footprints, or deterministic-only?
7. **Round-trip test corpus:** which attachment classes matter most to prove editable-faithful claims (tracked changes, formulas/pivots, SmartArt, embedded OLE, fonts)?

## Sources

Primary sources are the project repositories/sites named in the CSV `source_repo_url` column (LibreOffice, Pandoc, Mammoth, python-docx, Apache POI/Tika/PDFBox/Solr/Lucene, ONLYOFFICE, Calligra, AbiWord, ssconvert/Gnumeric, calamine, Excelize, SheetJS, mdbtools, MPXJ, libpst, extract-msg, Poppler, MuPDF, qpdf, Ghostscript, OCRmyPDF, Tesseract, Docling, MarkItDown, Unstructured, Xberg/Kreuzberg, Marker/Surya, MinerU, ConvertX, Dangerzone, oletools, bubblewrap, Siegfried, DROID, Magika, ExifTool, mat2, ImageMagick, FFmpeg, Calibre, libarchive, 7-Zip, and others as rowed). Secondary/package sources (distro metadata, aggregators, vendor comparison pages) were used where flagged partial in the CSV. Research checked 2026-12-19; versions/dates in the CSV come from those sources and will age.

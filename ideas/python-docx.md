# python-docx

Python library for reading and editing WordprocessingML packages, MIT.

- **Adopt (P01)** — Keep paragraphs and tables in document order, and model paragraph styles and runs separately.
- **Design choice** — Use native C readers and the ECMA-376 format definitions for package handling.

Reviewed upstream documentation or source at the link below.

[Upstream reference](https://python-docx.readthedocs.io/en/latest/api/document.html)

## Structural API observations

Document.iter_inner_content walks paragraphs and tables in body order.
Paragraph.iter_inner_content yields runs and hyperlinks in their order.
That is a stronger extraction model than separately collecting all
paragraphs and all tables. Omitted or flattened entries should be
looked for at API boundaries. For example, the convenience cell list
approximates a rectangular table, and merged cells can appear in
several grid slots. An extraction tool should distinguish a cell from
the grid locations it covers.

The library exposes formatting at several levels and uses inherited
values where a property is unspecified. For tam-glot, a boolean
property has three meaningful states while parsing, since direct
formatting can explicitly turn a style off.

## Decisions for tam-glot

- **Adopt** ordered traversal for body blocks and visible inline
  elements. Resolve style inheritance before applying direct overrides.
- **Adopt** treating row/column spans as structure. Track vertical
  continuations separately from cell text to avoid repeating content.
- **Consider** an explicit final-view rule for tracked insertions,
  deletions and moved text. Fixtures should include each, with the
  visible Word view recorded as the baseline.
- **Test** one hyperlink embedded between two ordinary runs, a bold
  style with a run that turns bold off, and rows with a missing leading
  cell and a vertical merge.

[Document source](https://python-docx.readthedocs.io/en/latest/_modules/docx/document.html)
[Paragraph source](https://python-docx.readthedocs.io/en/latest/_modules/docx/text/paragraph.html)
[Word table model](https://python-docx.readthedocs.io/en/latest/user/tables.html)

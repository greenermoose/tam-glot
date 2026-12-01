# catppt

C command from the catdoc project for extracting PowerPoint text, GPL.

- **Adopt (P01)** — Use extracted text as an independent check for legacy PPT fixtures.
- **Design choice** — Use the active edit chain, slide references, and drawing records to preserve slide order and positions.

Reviewed upstream documentation or source at the link below.

[Upstream reference](https://www.wagner.pp.ru/~vitus/software/catdoc/)

## Extraction versus presentation structure

catppt’s stated contract is extracting PowerPoint text for stdout.
It is useful as a reference for byte and Unicode text, especially when
validating old decks independently of a graphical application.
Extraction alone cannot establish that two text fragments were on the
same slide or that either was visible in the current version of an
incrementally edited presentation.

Microsoft’s format describes a Current User stream, an edit chain and
a persist directory. Use the newest definition for a persist ID.
Follow slide order from the slide list and use drawing shapes for
placement. The outline text referenced by a drawing is another view
of the same text. Emitting both produces duplicates.

## Decisions for tam-glot

- **Adopt** a stdout baseline for text visible in a real legacy deck.
- **Reject** scanning byte patterns for strings without resolving the
  storage and record hierarchy. Record payloads can contain arbitrary
  bytes that resemble text record headers.
- **Consider** comparison against POI HSLF for note mapping and text
  style runs as the drawing model grows.
- **Test** a title referenced by a shape, a direct text box and a
  changed/removed slide from an incremental save. The title should
  appear once and the removed slide should stay absent. Keep a small
  deck that exercises the CFB mini-stream alongside a large one that
  uses normal sectors.

[PowerPoint processing order](https://learn.microsoft.com/en-us/openspecs/office_file_formats/ms-ppt/1fc22d56-28f9-4818-bd45-67c2bf721ccf)
[Slide records and text atoms](https://learn.microsoft.com/en-us/openspecs/office_file_formats/ms-ppt/cb3376a8-6bd6-4c62-b579-081eef2195b5)

# P01 Initial conversion matrix

Status: In progress.

Deliver the terminal prompt and CLI with DOCX, PDF, binary PPT, and PPTX
readers, plus UTF-8 text, Markdown, HTML, CSS, and PDF writers. Keep
the compiled executable independent of office suites and PDF engines.
Use pinned bundled codecs for compression, XML and raster images.

Phase checks cover all 20 conversions, physical console and PTY
use, independent PDF opening and text extraction, strict loss handling,
malformed input, file overwrite protection, and a scratch install.
Reference tools are optional and run only during development.

See [architecture](../arch/conversion.md) for the current feature
boundary and [research synthesis](../ideas/synthesis.md) for evidence.

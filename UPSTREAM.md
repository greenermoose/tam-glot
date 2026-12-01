# Code taken from other projects

This file lists every piece of code tam-glot takes from another project.
An idea taken without its code goes in `ideas/`, not here.

## miniz

- **Project:** [miniz](https://github.com/richgel999/miniz)
- **License:** MIT
- **Source:** 3.1.0, commit `174573d60290f447c13a2b1b3405de2b96e27d6c`
- **Here:** `vendor/miniz/` sources, headers and license
- **Changes:** upstream files unchanged. Local miniz_export.h supplies
  an empty static export marker. Build flags disable zlib aliases.
- **Taken:** 2026-12-01

## yxml

- **Project:** [yxml](https://dev.yorhel.nl/yxml)
- **License:** MIT
- **Source:** `yxml.c`, `yxml.h` and `COPYING` at
  `66507906673bc6159d5d620414479954c9c21c24`
- **Here:** `vendor/yxml/`
- **Changes:** upstream files unchanged.
- **Taken:** 2026-12-01

## stb_image

- **Project:** [stb](https://github.com/nothings/stb)
- **License:** MIT option
- **Source:** `stb_image.h` and `LICENSE` at
  `6b5799bae8a1fe3792691ef4b72ae26434c3e799`
- **Here:** `vendor/stb/`
- **Changes:** upstream source unchanged. Enable only PNG and JPEG.
- **Taken:** 2026-12-01

## DejaVu Sans

- **Project:** [DejaVu fonts](https://dejavu-fonts.github.io/)
- **License:** Bitstream Vera and Arev notices, with DejaVu additions in
  the public domain.
- **Source:** [Arch ttf-dejavu 2.37+18+g9b5d1b2f-7](https://archive.archlinux.org/packages/t/ttf-dejavu/ttf-dejavu-2.37%2B18%2Bg9b5d1b2f-7-any.pkg.tar.zst),
  SHA-256 `fd775a752f1273e952b641c8ece782330ae363db2d36775d51b2112d9c64d985`
- **Here:** `vendor/fonts/` regular, bold, oblique and bold oblique
  faces and their license.
- **Changes:** font files unchanged. Embedded in generated PDFs.
- **Taken:** 2026-12-01

## How to record a piece

One section per piece, newest last:

    ## <what it is>

    - **Project:** name and URL
    - **License:** the project's license
    - **Source:** file path in the project, and the commit it came from
    - **Here:** the file or files it now lives in
    - **Changes:** how it was rewritten or reshaped, and why
    - **Taken:** YYYY-MM-DD

Add the project's copyright notice to `COPYRIGHT` in the same commit.
When upstream fixes a bug in code we took, check whether our copy has
the same bug, and record what we did in `bugs/`.

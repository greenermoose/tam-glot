.section .rodata
.global font_regular, font_regular_end, font_bold, font_bold_end
.global font_italic, font_italic_end, font_both, font_both_end
font_regular:
.incbin "vendor/fonts/DejaVuSans.ttf"
font_regular_end:
font_bold:
.incbin "vendor/fonts/DejaVuSans-Bold.ttf"
font_bold_end:
font_italic:
.incbin "vendor/fonts/DejaVuSans-Oblique.ttf"
font_italic_end:
font_both:
.incbin "vendor/fonts/DejaVuSans-BoldOblique.ttf"
font_both_end:
.section .note.GNU-stack,""

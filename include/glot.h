#ifndef GLOT_H
#define GLOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define GLOT_LIMIT ((size_t) 256 * 1024 * 1024)
#define GLOT_EXPANDED (2 * GLOT_LIMIT)

typedef struct {
    unsigned char *data;
    size_t len, cap;
} Buffer;

typedef enum { DOCX, PDF, PPT, PPTX, TEXT, MARKDOWN, HTML, CSS, UNKNOWN } Format;
typedef enum { PARAGRAPH, HEADING, ITEM, TABLE_ROW, NOTE, PICTURE, RECT } Kind;
enum { BOLD = 1, ITALIC = 2, UNDERLINE = 4 };

typedef struct {
    size_t start, end;
    unsigned style, color;
    double size;
    bool has_color;
    char *link;
} Run;

typedef struct {
    Kind kind;
    Buffer text;
    Run *runs;
    size_t runs_len, runs_cap;
    unsigned *colspans;
    size_t cells, cells_cap;
    unsigned style, level, color;
    double x, y, w, h, size;
    bool positioned, numbered, has_color, hidden;
    const char *mime;
    Buffer image;
} Block;

typedef struct {
    double width, height;
    Block *blocks;
    size_t len, cap;
    unsigned background;
    bool fixed, geometric, has_background;
} Page;

typedef struct {
    Page *pages;
    size_t len, cap;
    unsigned warnings;
    bool fatal;
    char error[256];
} Document;

bool append(Buffer *b, const void *bytes, size_t len);
bool puts_buf(Buffer *b, const char *s);
bool scalar(Buffer *b, uint32_t cp);
bool grow(void **data, size_t *cap, size_t count, size_t stride);
uint16_t le16(const unsigned char *p);
uint32_t le32(const unsigned char *p);
bool utf16(Buffer *out, const unsigned char *s, size_t len, bool little);
bool latin(Buffer *out, const unsigned char *s, size_t len);
Page *page_add(Document *d, double width, double height, bool fixed);
Block *block_add(Document *d, Page *p, Kind kind);
bool failure(Document *d, const char *message);
void loss(Document *d, const char *message);
void doc_free(Document *d);
bool read_office(Document *d, const Buffer *in, Format required);
bool read_ppt(Document *d, const Buffer *in);
bool read_pdf(Document *d, const Buffer *in, bool copy_only);
bool render(Document *d, Format type, FILE *out, const char *stylesheet);
bool render_pdf(Document *d, FILE *out);
unsigned char *decode_image(const Buffer *data, int *width, int *height);
bool safe_link(const char *s);
bool decompress(Buffer *out, const unsigned char *in, size_t size,
                size_t max, bool zlib);
#endif

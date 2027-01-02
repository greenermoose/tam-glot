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
typedef enum { PARAGRAPH, HEADING, ITEM, TABLE_ROW, NOTE, PICTURE, RECT,
               SECTION, LIST, CELL, HEADER, FOOTER } Kind;
enum { SECTION_ROLE_DEFAULT = 0, SECTION_ROLE_FIRST = 1, SECTION_ROLE_EVEN = 2 };
enum { BOLD = 1, ITALIC = 2, UNDERLINE = 4 };
enum { LIST_BULLET = 0, LIST_DECIMAL = 1, LIST_LOWER_LETTER = 2,
       LIST_UPPER_LETTER = 3, LIST_LOWER_ROMAN = 4, LIST_UPPER_ROMAN = 5 };

#define GLOT_MAX_DEPTH 64
#define GLOT_MAX_CHILDREN 100000
#define GLOT_MAX_NODES 16000000

typedef struct {
    size_t start, end;
    unsigned style, color;
    double size;
    bool has_color;
    char *link;
    unsigned link_id; /* stable document-local destination id, 0 when unlinked */
    unsigned note_id; /* stable anchor id on a zero-length note-reference run */
    unsigned note_ref; /* 1-based display ordinal of that reference */
    unsigned bookmark_id; /* stable target id on a zero-length bookmark run */
} Run;

typedef struct Block Block;
struct Block {
    Kind kind;
    Buffer text;
    Run *runs;
    size_t runs_len, runs_cap;
    Block *children;
    size_t children_len, children_cap;
    unsigned depth;
    unsigned id;       /* stable document-local id, assigned at creation */
    unsigned note_id;  /* on a referenced NOTE's first block: its anchor id */
    unsigned colspan;  /* on a CELL */
    unsigned rowspan;  /* on an origin CELL: rows spanned (1 = unmerged) */
    bool covered;      /* on a CELL: continuation of a merge from above */
    unsigned number;   /* on an ITEM: resolved list number (0 = bullet) */
    unsigned num_fmt;  /* LIST_* marker format of an ITEM */
    unsigned list_ref; /* on an ITEM: id of its containing LIST, 0 if none */
    unsigned style, level, color;
    double x, y, w, h, size;
    bool positioned, numbered, has_color, hidden;
    bool decorative;   /* fixed object outside the logical content sequence */
    unsigned role;     /* on a HEADER/FOOTER: SECTION_ROLE_* applicability */
    bool title_page;   /* on a SECTION: first-page header/footer applies */
    bool even_headers; /* on a SECTION: even-page header/footer applies */
    int z;             /* paint order among positioned siblings */
    const char *mime;
    Buffer image;
};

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
    unsigned next_id;
    size_t nodes;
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
Block *child_add(Document *d, Block *parent, Kind kind);
bool block_flat_text(const Block *b, Buffer *out);
bool block_number_label(const Block *b, Buffer *out);
size_t block_leaf_count(const Block *blocks, size_t len);
void block_collect_leaves(const Block *blocks, size_t len,
                          const Block **out, size_t *used);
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

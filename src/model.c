#include "glot.h"
#include <tam_uni.h>
#include <tam_pager.h>

#include <limits.h>
#include <stdlib.h>
#include <string.h>

bool grow(void **data, size_t *cap, size_t count, size_t stride)
{
    if (count <= *cap)
        return true;
    size_t limit = GLOT_EXPANDED / stride;
    if (count > limit)
        return false;
    size_t next = *cap ? *cap : 16;
    while (next < count)
        next = next > limit / 2 ? limit : next * 2;
    void *p = realloc(*data, next * stride);
    if (!p)
        return false;
    *data = p;
    *cap = next;
    return true;
}

bool append(Buffer *b, const void *bytes, size_t len)
{
    if (len >= GLOT_EXPANDED || b->len >= GLOT_EXPANDED - len ||
        !grow((void **)&b->data, &b->cap, b->len + len + 1, 1))
        return false;
    if (len)
        memcpy(b->data + b->len, bytes, len);
    b->len += len;
    b->data[b->len] = 0;
    return true;
}

bool puts_buf(Buffer *b, const char *s)
{
    return append(b, s, strlen(s));
}

bool scalar(Buffer *b, uint32_t cp)
{
    if ((cp < 32 && cp != '\n' && cp != '\t') ||
        (cp >= 127 && cp <= 159))
        cp = cp == 13 ? '\n' : 0xfffd;
    char s[4];
    size_t len = tam_utf8_encode(cp, s);
    return append(b, s, len);
}

uint16_t le16(const unsigned char *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

uint32_t le32(const unsigned char *p)
{
    return le16(p) | ((uint32_t)le16(p + 2) << 16);
}

static uint16_t unit(const unsigned char *p, bool little)
{
    return little ? le16(p) : (uint16_t)(p[1] | ((uint16_t)p[0] << 8));
}

bool utf16(Buffer *out, const unsigned char *s, size_t len, bool little)
{
    if (len % 2)
        return false;
    for (size_t i = 0; i < len; i += 2) {
        uint32_t cp = unit(s + i, little);
        if (cp >= 0xd800 && cp <= 0xdbff && i + 3 < len) {
            uint32_t low = unit(s + i + 2, little);
            if (low >= 0xdc00 && low <= 0xdfff) {
                cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
                i += 2;
            }
        }
        if (!scalar(out, cp))
            return false;
    }
    return true;
}

bool latin(Buffer *out, const unsigned char *s, size_t len)
{
    static const uint16_t windows[] = {
        0x20ac,0xfffd,0x201a,0x192,0x201e,0x2026,0x2020,0x2021,
        0x2c6,0x2030,0x160,0x2039,0x152,0xfffd,0x17d,0xfffd,
        0xfffd,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,
        0x2dc,0x2122,0x161,0x203a,0x153,0xfffd,0x17e,0x178
    };
    for (size_t i = 0; i < len; ++i) {
        unsigned c = s[i];
        if (!scalar(out, c >= 128 && c < 160 ? windows[c - 128] : c))
            return false;
    }
    return true;
}

Page *page_add(Document *d, double width, double height, bool fixed)
{
    if (d->len == 10000 ||
        !grow((void **)&d->pages, &d->cap, d->len + 1, sizeof(*d->pages))) {
        failure(d, "too many pages or out of memory");
        return NULL;
    }
    Page *p = &d->pages[d->len++];
    *p = (Page){.width = width, .height = height, .fixed = fixed};
    return p;
}

static bool node_reserve(Document *d)
{
    if (d->nodes >= GLOT_MAX_NODES || d->next_id == UINT_MAX) {
        failure(d, "too many document elements or out of memory");
        return false;
    }
    ++d->nodes;
    return true;
}

Block *block_add(Document *d, Page *p, Kind kind)
{
    if (p->len == 100000 || !node_reserve(d) ||
        !grow((void **)&p->blocks, &p->cap, p->len + 1, sizeof(*p->blocks))) {
        failure(d, "too many document elements or out of memory");
        return NULL;
    }
    Block *b = &p->blocks[p->len++];
    *b = (Block){.kind = kind, .id = ++d->next_id};
    return b;
}

Block *child_add(Document *d, Block *parent, Kind kind)
{
    if (!parent || parent->depth >= GLOT_MAX_DEPTH ||
        parent->children_len >= GLOT_MAX_CHILDREN || !node_reserve(d) ||
        !grow((void **)&parent->children, &parent->children_cap,
              parent->children_len + 1, sizeof(*parent->children))) {
        failure(d, "document structure too deep or too large");
        return NULL;
    }
    Block *b = &parent->children[parent->children_len++];
    *b = (Block){.kind = kind, .id = ++d->next_id, .depth = parent->depth + 1};
    return b;
}

bool block_flat_text(const Block *b, Buffer *out)
{
    if (b->text.len && !append(out, b->text.data, b->text.len))
        return false;
    for (size_t i = 0; i < b->children_len; ++i) {
        const Block *c = &b->children[i];
        if (c->kind == TABLE_ROW)
            continue;
        Buffer child = {0};
        if (!block_flat_text(c, &child)) {
            free(child.data);
            return false;
        }
        if (child.len) {
            if (out->len && !puts_buf(out, "\n")) {
                free(child.data);
                return false;
            }
            if (!append(out, child.data, child.len)) {
                free(child.data);
                return false;
            }
        }
        free(child.data);
    }
    return true;
}

static bool container_kind(Kind kind)
{
    return kind == SECTION || kind == LIST || kind == HEADER || kind == FOOTER;
}

size_t block_leaf_count(const Block *blocks, size_t len)
{
    size_t count = 0;
    for (size_t i = 0; i < len; ++i) {
        const Block *b = &blocks[i];
        /* A hidden HEADER/FOOTER records the first/even applicability for
           pagination (P03) without entering the flowing sequence. */
        if ((b->kind == HEADER || b->kind == FOOTER) && b->hidden)
            continue;
        if (container_kind(b->kind) && b->children_len)
            count += block_leaf_count(b->children, b->children_len);
        else if (b->kind == ITEM && b->children_len)
            count += 1 + block_leaf_count(b->children, b->children_len);
        else
            count += 1;
    }
    return count;
}

void block_collect_leaves(const Block *blocks, size_t len,
                          const Block **out, size_t *used)
{
    for (size_t i = 0; i < len; ++i) {
        const Block *b = &blocks[i];
        if ((b->kind == HEADER || b->kind == FOOTER) && b->hidden)
            continue;
        if (container_kind(b->kind) && b->children_len)
            block_collect_leaves(b->children, b->children_len, out, used);
        else {
            out[(*used)++] = b;
            if (b->kind == ITEM && b->children_len)
                block_collect_leaves(b->children, b->children_len, out, used);
        }
    }
}

bool block_number_label(const Block *b, Buffer *out)
{
    if (!b->numbered)
        return puts_buf(out, "-");
    unsigned value = b->number ? b->number : 1;
    char tmp[32];
    switch (b->num_fmt) {
    case LIST_LOWER_LETTER:
    case LIST_UPPER_LETTER: {
        char rev[16];
        size_t n = 0;
        unsigned v = value;
        do {
            unsigned digit = (v - 1) % 26;
            rev[n++] = (char)((b->num_fmt == LIST_LOWER_LETTER ? 'a' : 'A') + digit);
            v = (v - 1) / 26;
        } while (v && n < sizeof rev);
        for (size_t i = 0; i < n; ++i)
            tmp[i] = rev[n - 1 - i];
        tmp[n] = 0;
        return puts_buf(out, tmp);
    }
    case LIST_LOWER_ROMAN:
    case LIST_UPPER_ROMAN: {
        static const struct { unsigned v; const char *s; } table[] = {
            {1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"},
            {100, "c"}, {90, "xc"}, {50, "l"}, {40, "xl"},
            {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"}};
        unsigned v = value;
        size_t at = 0;
        for (size_t i = 0; i < sizeof table / sizeof *table; ++i)
            while (v >= table[i].v) {
                const char *s = table[i].s;
                while (*s && at < sizeof tmp - 1) {
                    char c = *s++;
                    tmp[at++] = b->num_fmt == LIST_UPPER_ROMAN
                                    ? (char)(c - 'a' + 'A') : c;
                }
                v -= table[i].v;
            }
        tmp[at] = 0;
        return puts_buf(out, tmp);
    }
    default:
        snprintf(tmp, sizeof tmp, "%u", value);
        return puts_buf(out, tmp);
    }
}

bool failure(Document *d, const char *message)
{
    if (!d->fatal)
        snprintf(d->error, sizeof(d->error), "%s", message);
    d->fatal = true;
    return false;
}

void loss(Document *d, const char *message)
{
    if (++d->warnings <= 24)
        fprintf(stderr, "tam-glot: warning: %s\n", message);
    else if (d->warnings == 25)
        fputs("tam-glot: warning: further warnings omitted\n", stderr);
}

static void block_free(Block *blocks, size_t len)
{
    for (size_t j = 0; j < len; ++j) {
        Block *b = &blocks[j];
        free(b->text.data);
        for (size_t k = 0; k < b->runs_len; ++k)
            free(b->runs[k].link);
        free(b->runs);
        free(b->image.data);
        block_free(b->children, b->children_len);
        free(b->children);
    }
}

void doc_free(Document *d)
{
    for (size_t i = 0; i < d->len; ++i) {
        Page *p = &d->pages[i];
        block_free(p->blocks, p->len);
        free(p->blocks);
    }
    free(d->pages);
}

bool safe_link(const char *s)
{
    if (!s || !tam_osc8_url_safe(s, 4096))
        return false;
    return tam_uri_classify(s) == TAM_URI_EXTERNAL ||
           tam_uri_classify(s) == TAM_URI_ANCHOR;
}

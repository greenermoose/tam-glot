#include "glot.h"
#include <miniz.h>
#include <yxml.h>
#include <tam_uni.h>

#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct Attr {
    struct Attr *next;
    char *name;
    Buffer value;
} Attr;

typedef struct Node {
    struct Node *next, *child, *tail;
    Attr *attrs;
    char *name;
    Buffer text;
} Node;

static void tree_free(Node *n)
{
    while (n) {
        Node *next = n->next;
        tree_free(n->child);
        for (Attr *a = n->attrs; a;) {
            Attr *after = a->next;
            free(a->name);
            free(a->value.data);
            free(a);
            a = after;
        }
        free(n->text.data);
        free(n->name);
        free(n);
        n = next;
    }
}

static const char *local(const char *name)
{
    const char *colon = strchr(name, ':');
    return colon ? colon + 1 : name;
}

static bool is(const Node *n, const char *name)
{
    return n && !strcmp(local(n->name), name);
}

static Node *child(const Node *n, const char *name)
{
    for (Node *p = n ? n->child : NULL; p; p = p->next)
        if (is(p, name))
            return p;
    return NULL;
}

static const char *attr(const Node *n, const char *name)
{
    for (Attr *a = n ? n->attrs : NULL; a; a = a->next)
        if (!strcmp(local(a->name), name))
            return a->value.data ? (const char *)a->value.data : "";
    return NULL;
}

static const char *val(const Node *n)
{
    return attr(n, "val");
}

static const char *text(const Node *n)
{
    return n && n->text.data ? (const char *)n->text.data : "";
}

static Node *parse_xml(Buffer bytes)
{
    Node *root = NULL, *parents[128];
    size_t depth = 0;
    Attr *pending = NULL;
    yxml_t x;
    char stack[16384];
    if (!bytes.len || !tam_utf8_valid((char *)bytes.data, bytes.len) ||
        strstr((const char *)bytes.data, "<!DOCTYPE"))
        return NULL;
    yxml_init(&x, stack, sizeof stack);
    for (size_t i = 0; i < bytes.len; ++i) {
        yxml_ret_t r = yxml_parse(&x, bytes.data[i]);
        if (r < 0)
            goto invalid;
        if (r == YXML_ELEMSTART) {
            if (depth == sizeof parents / sizeof *parents)
                goto invalid;
            Node *n = calloc(1, sizeof *n);
            if (!n)
                goto invalid;
            n->name = strdup(x.elem);
            if (!n->name) {
                free(n);
                goto invalid;
            }
            if (depth) {
                Node *parent = parents[depth - 1];
                if (parent->tail)
                    parent->tail->next = n;
                else
                    parent->child = n;
                parent->tail = n;
            } else if (!root) {
                root = n;
            } else {
                tree_free(n);
                goto invalid;
            }
            parents[depth++] = n;
        } else if (r == YXML_ELEMEND) {
            --depth;
        } else if (r == YXML_ATTRSTART) {
            Attr *a = calloc(1, sizeof *a);
            if (!a)
                goto invalid;
            a->name = strdup(x.attr);
            a->next = parents[depth - 1]->attrs;
            parents[depth - 1]->attrs = pending = a;
            if (!a->name)
                goto invalid;
        } else if (r == YXML_ATTRVAL) {
            if (!puts_buf(&pending->value, x.data))
                goto invalid;
        } else if (r == YXML_CONTENT && depth) {
            if (!puts_buf(&parents[depth - 1]->text, x.data))
                goto invalid;
        }
    }
    if (yxml_eof(&x) == YXML_OK && !depth)
        return root;
invalid:
    tree_free(root);
    return NULL;
}

typedef struct {
    Document *doc;
    Page *page;
    mz_zip_archive zip;
    size_t extracted;
    Node *styles, *rels, *numbering;
    char part[512];
} Word;

static bool entry(Word *w, const char *name, Buffer *data)
{
    int index = mz_zip_reader_locate_file(&w->zip, name, NULL, MZ_ZIP_FLAG_CASE_SENSITIVE);
    if (index < 0)
        return false;
    mz_zip_archive_file_stat stat;
    if (!mz_zip_reader_file_stat(&w->zip, (mz_uint)index, &stat) ||
        stat.m_uncomp_size > GLOT_LIMIT ||
        stat.m_uncomp_size > GLOT_EXPANDED - w->extracted)
        return failure(w->doc, "DOCX part exceeds the decompression limit");
    size_t n = (size_t)stat.m_uncomp_size;
    if (!grow((void **)&data->data, &data->cap, n + 1, 1))
        return failure(w->doc, "out of memory");
    if (!mz_zip_reader_extract_to_mem(&w->zip, (mz_uint)index, data->data, n, 0))
        return failure(w->doc, "malformed or encrypted DOCX part");
    data->data[n] = 0;
    data->len = n;
    w->extracted += n;
    return true;
}

static Node *xml(Word *w, const char *name)
{
    Buffer b = {0};
    Node *out = NULL;
    if (entry(w, name, &b)) {
        if (b.len <= 32 * 1024 * 1024)
            out = parse_xml(b);
        if (!out)
            failure(w->doc, "invalid or oversized XML part in DOCX");
    }
    free(b.data);
    return out;
}

static Node *rel(Node *rels, const char *id, const char *type)
{
    for (Node *n = rels ? rels->child : NULL; n; n = n->next) {
        const char *value = attr(n, id ? "Id" : "Type");
        const char *slash = value && type ? strrchr(value, '/') : NULL;
        if ((id && value && !strcmp(id, value)) ||
            (slash && !strcmp(type, slash + 1)))
            return n;
    }
    return NULL;
}

static bool part_path(char path[512], const char *base, const Node *relationship)
{
    const char *s = attr(relationship, "Target");
    const char *mode = attr(relationship, "TargetMode");
    if (!s || !*s || (mode && !strcmp(mode, "External")) || strchr(s, '\\') ||
        strchr(s, ':') || strchr(s, '?') || strchr(s, '#'))
        return false;
    if (*s == '/') {
        ++s;
        base = "";
    }
    const char *slash = strrchr(base, '/');
    size_t len = slash ? (size_t)(slash - base) + 1 : 0;
    memcpy(path, base, len);
    path[len] = 0;
    while (*s) {
        const char *end = strchr(s, '/');
        size_t n = end ? (size_t)(end - s) : strlen(s);
        if (!n || (n == 1 && *s == '.')) {
            /* Current package directory. */
        } else if (n == 2 && !strncmp(s, "..", 2)) {
            if (!len)
                return false;
            --len;
            while (len && path[len - 1] != '/')
                --len;
        } else {
            if (len + n + 2 >= 512)
                return false;
            memcpy(path + len, s, n);
            len += n;
            if (end)
                path[len++] = '/';
        }
        path[len] = 0;
        if (!end)
            break;
        s = end + 1;
    }
    return len && path[len - 1] != '/';
}

static Node *related(Word *w, const char *type)
{
    char path[512];
    return part_path(path, w->part, rel(w->rels, NULL, type)) ? xml(w, path) : NULL;
}

static Node *style(Node *styles, const char *id)
{
    for (Node *n = styles ? styles->child : NULL; n; n = n->next) {
        const char *named = attr(n, "styleId");
        if (id && named && !strcmp(id, named))
            return n;
    }
    return NULL;
}

static bool on(Node *n)
{
    const char *s = val(n);
    return !s || (strcmp(s, "0") && strcmp(s, "false") &&
                  strcmp(s, "none") && strcmp(s, "off"));
}

static void run_style(Block *b, Node *p)
{
    const char *names[] = {"b", "i", "u"};
    for (unsigned i = 0; i < 3; ++i) {
        Node *flag = child(p, names[i]);
        if (flag)
            b->style = on(flag) ? b->style | (1u << i) : b->style & ~(1u << i);
    }
    const char *size = val(child(p, "sz"));
    if (size) {
        long n = strtol(size, NULL, 10);
        if (n > 0 && n < 500)
            b->size = (double)n / 2;
    }
    const char *color = val(child(p, "color"));
    if (color && strlen(color) == 6 && strspn(color, "0123456789abcdefABCDEF") == 6) {
        b->color = (unsigned)strtoul(color, NULL, 16);
        b->has_color = true;
    }
}

static void inherited(Word *w, Block *b, Node *s, unsigned depth)
{
    if (!s || depth == 32)
        return;
    inherited(w, b, style(w->styles, val(child(s, "basedOn"))), depth + 1);
    run_style(b, child(s, "rPr"));
}

static Node *descendant(Node *n, const char *name)
{
    for (; n; n = n->next) {
        if (is(n, name))
            return n;
        Node *p = descendant(n->child, name);
        if (p)
            return p;
    }
    return NULL;
}

static bool image(Word *w, Node *n)
{
    const char *id = attr(descendant(n->child, "blip"), "embed");
    char path[512];
    if (!id || !part_path(path, w->part, rel(w->rels, id, NULL))) {
        loss(w->doc, "Office drawing or external image skipped");
        return true;
    }
    Buffer data = {0};
    if (!entry(w, path, &data)) {
        free(data.data);
        loss(w->doc, "Office image part missing");
        return !w->doc->fatal;
    }
    const char *mime = data.len >= 8 && !memcmp(data.data, "\211PNG\r\n\032\n", 8) ?
                       "image/png" : data.len >= 3 && !memcmp(data.data, "\377\330\377", 3) ?
                       "image/jpeg" : NULL;
    if (!mime) {
        free(data.data);
        loss(w->doc, "Office image format is unsupported");
        return true;
    }
    Block *b = block_add(w->doc, w->page, PICTURE);
    if (!b) {
        free(data.data);
        return false;
    }
    b->image = data;
    b->mime = mime;
    Node *props = descendant(n->child, "docPr");
    Node *extent = descendant(n->child, "extent");
    const char *cx = attr(extent, "cx"), *cy = attr(extent, "cy");
    if (cx && cy) {
        b->w = strtol(cx, NULL, 10) / 12700.0;
        b->h = strtol(cy, NULL, 10) / 12700.0;
    }
    const char *alt = attr(props, "descr");
    return !alt || puts_buf(&b->text, alt);
}

static bool flatten(Buffer *b, Node *n)
{
    for (; n; n = n->next) {
        if (is(n, "t")) {
            const char *s = text(n);
            size_t left = strlen(s);
            while (left) {
                uint32_t cp;
                size_t len = tam_utf8_decode(s, left, &cp);
                if (!scalar(b, cp))
                    return false;
                s += len;
                left -= len;
            }
        } else if (is(n, "tab") || is(n, "br") || is(n, "cr")) {
            if (!puts_buf(b, is(n, "tab") ? "\t" : "\n"))
                return false;
        } else if (!is(n, "del") && !is(n, "instrText") && !flatten(b, n->child)) {
            return false;
        }
    }
    return true;
}

static bool numbered(Word *w, Node *properties, unsigned level)
{
    const char *id = val(child(properties, "numId"));
    const char *abstract = NULL;
    for (Node *n = w->numbering ? w->numbering->child : NULL; n; n = n->next) {
        const char *key = attr(n, "numId");
        if (is(n, "num") && key && id && !strcmp(key, id))
            abstract = val(child(n, "abstractNumId"));
    }
    for (Node *n = w->numbering ? w->numbering->child : NULL; n; n = n->next) {
        const char *key = attr(n, "abstractNumId");
        if (!is(n, "abstractNum") || !key || !abstract || strcmp(key, abstract))
            continue;
        for (Node *l = n->child; l; l = l->next) {
            const char *index = attr(l, "ilvl");
            if (is(l, "lvl") && index && strtoul(index, NULL, 10) == level) {
                const char *f = val(child(l, "numFmt"));
                return f && strcmp(f, "bullet") && strcmp(f, "none");
            }
        }
    }
    return false;
}

static bool inlines(Word *w, Block *b, Node *n, const char *target)
{
    for (; n; n = n->next) {
        if (is(n, "r")) {
            size_t start = b->text.len;
            if (!flatten(&b->text, n->child))
                return false;
            if (start == b->text.len)
                continue;
            if (b->runs_len >= 100000 ||
                !grow((void **)&b->runs, &b->runs_cap, b->runs_len + 1, sizeof(Run)))
                return false;
            Block style_values = {.style = b->style, .size = b->size,
                                  .color = b->color, .has_color = b->has_color};
            Node *p = child(n, "rPr");
            inherited(w, &style_values, style(w->styles, val(child(p, "rStyle"))), 0);
            run_style(&style_values, p);
            Run *r = &b->runs[b->runs_len++];
            *r = (Run){.start = start, .end = b->text.len,
                       .style = style_values.style, .size = style_values.size,
                       .color = style_values.color, .has_color = style_values.has_color};
            if (target && !(r->link = strdup(target)))
                return false;
        } else if (is(n, "hyperlink")) {
            const char *id = attr(n, "id");
            const char *href = id ? attr(rel(w->rels, id, NULL), "Target") : NULL;
            const char *anchor = attr(n, "anchor");
            Buffer ref = {0};
            if (!href && anchor) {
                if (!puts_buf(&ref, "#") || !puts_buf(&ref, anchor)) {
                    free(ref.data);
                    return false;
                }
                href = (char *)ref.data;
            }
            if (href && !safe_link(href)) {
                loss(w->doc, "unsafe DOCX link skipped");
                href = NULL;
            }
            bool ok = inlines(w, b, n->child, href);
            free(ref.data);
            if (!ok)
                return false;
        } else if (is(n, "ins") || is(n, "sdt") || is(n, "sdtContent") ||
                   is(n, "fldSimple") || is(n, "smartTag")) {
            if (!inlines(w, b, n->child, target))
                return false;
        }
    }
    return true;
}

static bool paragraph(Word *w, Node *n, Kind kind)
{
    Block *b = block_add(w->doc, w->page, kind);
    if (!b)
        return false;
    Node *p = child(n, "pPr"), *num = child(p, "numPr");
    const char *id = val(child(p, "pStyle"));
    Node *s = style(w->styles, id);
    inherited(w, b, s, 0);
    run_style(b, child(p, "rPr"));
    const char *outline = val(child(p, "outlineLvl"));
    if (!outline)
        outline = val(child(child(s, "pPr"), "outlineLvl"));
    if (kind == PARAGRAPH && (outline || (id && !strncasecmp(id, "Heading", 7)))) {
        b->kind = HEADING;
        long value = outline ? strtol(outline, NULL, 10) : strtol(id + 7, NULL, 10);
        if (outline && value >= 0 && value < 6)
            ++value;
        b->level = value >= 1 && value <= 6 ? (unsigned)value : 1;
    } else if (kind == PARAGRAPH && num) {
        b->kind = ITEM;
        const char *l = val(child(num, "ilvl"));
        b->level = l ? (unsigned)strtoul(l, NULL, 10) : 0;
        b->numbered = numbered(w, num, b->level);
    }
    if (!inlines(w, b, n->child, NULL))
        return false;
    for (Node *r = n->child; r; r = r->next)
        if (is(r, "r")) {
            for (Node *v = r->child; v; v = v->next) {
                if (is(v, "drawing") && !image(w, v))
                    return false;
                if (is(v, "object") || is(v, "pict"))
                    loss(w->doc, "DOCX embedded object skipped");
            }
        }
    Node *br = descendant(n->child, "br");
    const char *type = attr(br, "type");
    if ((type && !strcmp(type, "page")) || child(p, "sectPr")) {
        w->page = page_add(w->doc, w->page->width, w->page->height, false);
        if (!w->page)
            return false;
    }
    return true;
}

static bool blocks(Word *w, Node *parent, Kind kind)
{
    for (Node *n = parent ? parent->child : NULL; n; n = n->next) {
        if (is(n, "p")) {
            if (!paragraph(w, n, kind))
                return false;
        } else if (is(n, "tbl")) {
            for (Node *r = n->child; r; r = r->next) {
                if (!is(r, "tr"))
                    continue;
                Block *b = block_add(w->doc, w->page, TABLE_ROW);
                if (!b)
                    return false;
                bool first = true;
                for (Node *c = r->child; c; c = c->next) {
                    if (!is(c, "tc"))
                        continue;
                    if ((!first && !puts_buf(&b->text, "\t")) ||
                        !flatten(&b->text, c->child))
                        return false;
                    first = false;
                    Node *p = child(c, "tcPr");
                    if (!grow((void **)&b->colspans, &b->cells_cap,
                              b->cells + 1, sizeof(*b->colspans)))
                        return false;
                    const char *span = val(child(p, "gridSpan"));
                    unsigned long count = span ? strtoul(span, NULL, 10) : 1;
                    b->colspans[b->cells++] = count > 0 && count <= 512 ? (unsigned)count : 1;
                    if (child(p, "vMerge"))
                        loss(w->doc, "DOCX vertically merged cell represented as a plain cell");
                }
            }
        } else if (is(n, "sdt") || is(n, "sdtContent") || is(n, "footnote") ||
                   is(n, "endnote")) {
            if (!blocks(w, n, kind))
                return false;
        } else if (is(n, "altChunk")) {
            loss(w->doc, "DOCX alternate content skipped");
        }
    }
    return true;
}

static bool headers(Word *w, const char *type)
{
    for (Node *r = w->rels ? w->rels->child : NULL; r; r = r->next) {
        const char *value = attr(r, "Type");
        const char *end = value ? strrchr(value, '/') : NULL;
        char path[512];
        if (!end || strcmp(end + 1, type) || !part_path(path, w->part, r))
            continue;
        Node *root = xml(w, path);
        bool ok = root && blocks(w, root, PARAGRAPH);
        tree_free(root);
        if (!ok)
            return false;
    }
    return true;
}

typedef struct { double x, y, w, h; bool set; } Area;
typedef struct { double x, y, sx, sy; } Transform;

static double metric(const Node *n, const char *name)
{
    const char *s = attr(n, name);
    return s ? strtol(s, NULL, 10) / 12700.0 : 0;
}

static Node *transformation(Node *shape)
{
    if (is(shape, "graphicFrame"))
        return child(shape, "xfrm");
    return child(child(shape, is(shape, "grpSp") ? "grpSpPr" : "spPr"), "xfrm");
}

static Area area(Node *xfrm, Transform map)
{
    Node *off = child(xfrm, "off"), *ext = child(xfrm, "ext");
    Area a = {
        .x = map.x + metric(off, "x") * map.sx,
        .y = map.y + metric(off, "y") * map.sy,
        .w = metric(ext, "cx") * map.sx,
        .h = metric(ext, "cy") * map.sy,
        .set = off && ext
    };
    return a;
}

static Node *placeholder(Node *shape)
{
    for (Node *n = shape ? shape->child : NULL; n; n = n->next) {
        Node *ph = child(child(n, "nvPr"), "ph");
        if (ph)
            return ph;
    }
    return NULL;
}

static const char *value_or(const char *s, const char *fallback)
{
    return s ? s : fallback;
}

static Area placeholder_area(Node *tree, Node *ph)
{
    if (!ph)
        return (Area){0};
    const char *type = value_or(attr(ph, "type"), "obj");
    const char *idx = value_or(attr(ph, "idx"), "0");
    for (Node *shape = tree ? tree->child : NULL; shape; shape = shape->next) {
        Node *other = placeholder(shape);
        if (!other)
            continue;
        const char *t = value_or(attr(other, "type"), "obj");
        const char *i = value_or(attr(other, "idx"), "0");
        if ((!strcmp(t, type) && !strcmp(i, idx)) ||
            (strcmp(idx, "0") && !strcmp(i, idx))) {
            Area found=area(transformation(shape), (Transform){0,0,1,1});
            if (found.set)
                return found;
        }
    }
    return (Area){0};
}

static bool drawing_color(Node *properties, unsigned *color)
{
    const char *value = val(child(child(properties, "solidFill"), "srgbClr"));
    if (!value || strlen(value) != 6 || strspn(value, "0123456789ABCDEFabcdef") != 6)
        return false;
    *color = (unsigned)strtoul(value, NULL, 16);
    return true;
}

static bool slide_background(Node *root, unsigned *color)
{
    Node *bg=child(child(root,"cSld"),"bg");
    return drawing_color(child(bg,"bgPr"),color);
}

static double font_size(Node *n, double fallback)
{
    const char *s = attr(n, "sz");
    long points = s ? strtol(s, NULL, 10) : 0;
    return points >= 100 && points <= 40000 ? points/100.0 : fallback;
}

static bool presentation_run(Word *w, Block *b, Node *run, Node *defaults)
{
    Node *p = child(run,"rPr"), *t = child(run,"t");
    size_t start = b->text.len;
    if (is(run,"br")) {
        if (!puts_buf(&b->text,"\n"))
            return false;
    } else {
        const char *s = text(t);
        size_t left = strlen(s);
        while (left) {
            uint32_t cp;
            size_t n=tam_utf8_decode(s,left,&cp);
            if (!scalar(&b->text,cp))
                return false;
            s+=n;
            left-=n;
        }
    }
    if (start==b->text.len)
        return true;
    if (!grow((void **)&b->runs,&b->runs_cap,b->runs_len+1,sizeof(Run)))
        return false;
    Run *r=&b->runs[b->runs_len++];
    *r=(Run){.start=start,.end=b->text.len,.size=font_size(p,b->size)};
    const char *flags[]={"b","i","u"};
    for (unsigned k=0;k<3;++k) {
        const char *v=value_or(attr(p,flags[k]),attr(defaults,flags[k]));
        if (v && strcmp(v,"0") && strcmp(v,"false") && strcmp(v,"none"))
            r->style|=1u<<k;
    }
    r->has_color=drawing_color(p,&r->color) || drawing_color(defaults,&r->color);
    const char *id=attr(child(p,"hlinkClick"),"id");
    const char *href=id ? attr(rel(w->rels,id,NULL),"Target") : NULL;
    if (safe_link(href)) {
        if (!(r->link=strdup(href))) return false;
    } else if (href) loss(w->doc,"unsafe PPTX link skipped");
    return true;
}

static bool slide_text(Word *w, Node *body, Area a, Kind kind)
{
    double y=a.y+2;
    for (Node *n=body ? body->child : NULL;n;n=n->next) {
        if (!is(n,"p"))
            continue;
        Node *properties=child(n,"pPr"), *defaults=child(properties,"defRPr");
        Block *b=block_add(w->doc,w->page,kind);
        if (!b) return false;
        b->positioned=a.set && kind!=NOTE;
        b->x=a.x+4;
        b->y=y;
        b->w=a.w>8 ? a.w-8 : a.w;
        b->size=font_size(defaults,kind==HEADING ? 28 : 18);
        b->level=kind==HEADING ? 1 : 0;
        if (kind==PARAGRAPH && (child(properties,"buChar") || child(properties,"buAutoNum"))) {
            b->kind=ITEM;
            b->numbered=child(properties,"buAutoNum")!=NULL;
        }
        for (Node *r=n->child;r;r=r->next)
            if ((is(r,"r") || is(r,"fld") || is(r,"br")) &&
                !presentation_run(w,b,r,defaults))
                return false;
        double line_size=b->size;
        for (size_t i=0;i<b->runs_len;++i)
            if (b->runs[i].size>line_size)
                line_size=b->runs[i].size;
        y+=line_size*1.24+1;
    }
    return true;
}

static bool slide_table(Word *w, Node *shape, Area a)
{
    Node *table=descendant(shape->child,"tbl");
    if (!table)
        return true;
    double y=a.y;
    for (Node *r=table->child;r;r=r->next) {
        if (!is(r,"tr"))
            continue;
        Block *b=block_add(w->doc,w->page,TABLE_ROW);
        if (!b) return false;
        b->x=a.x; b->y=y; b->w=a.w;
        b->positioned=a.set;
        y+=metric(r,"h");
        for (Node *c=r->child;c;c=c->next) {
            if (!is(c,"tc"))
                continue;
            if (b->cells && !puts_buf(&b->text,"\t"))
                return false;
            if (!flatten(&b->text,c->child) ||
                !grow((void **)&b->colspans,&b->cells_cap,b->cells+1,sizeof(unsigned)))
                return false;
            const char *cols=attr(c,"gridSpan");
            long n=cols ? strtol(cols,NULL,10) : 1;
            b->colspans[b->cells++]=n>0 && n<=512 ? (unsigned)n : 1;
        }
    }
    return true;
}

static bool shapes(Word *w,Node *tree,Node *layout,Node *master,
                   Transform map,unsigned depth,bool notes)
{
    if (depth>32)
        return false;
    for (Node *n=tree ? tree->child : NULL;n;n=n->next) {
        if (is(n,"nvGrpSpPr") || is(n,"grpSpPr")) continue;
        Node *xfrm=transformation(n), *ph=placeholder(n);
        const char *role=value_or(attr(ph,"type"),"obj");
        if (notes && strcmp(role,"body"))
            continue;
        Area a=area(xfrm,map);
        if (!a.set) a=placeholder_area(layout,ph);
        if (!a.set) a=placeholder_area(master,ph);
        if (!a.set) {
            a.x=36;
            a.y=36+w->page->len*25;
            a.w=w->page->width-72;
            a.set=true;
        }
        if (attr(xfrm,"rot"))
            loss(w->doc,"PPTX shape rotation approximated by its unrotated box");
        if (is(n,"grpSp")) {
            Node *off=child(xfrm,"chOff"), *ext=child(xfrm,"chExt");
            double cx=metric(ext,"cx"),cy=metric(ext,"cy");
            Transform next=map;
            if (cx>0 && cy>0 && a.w>0 && a.h>0) {
                next.sx=a.w/cx; next.sy=a.h/cy;
                next.x=a.x-metric(off,"x")*next.sx;
                next.y=a.y-metric(off,"y")*next.sy;
            }
            if (!shapes(w,n,layout,master,next,depth+1,notes)) return false;
        } else if (is(n,"pic")) {
            size_t prior=w->page->len;
            if (!image(w,n)) return false;
            if (w->page->len>prior) {
                Block *b=&w->page->blocks[prior];
                b->x=a.x; b->y=a.y; b->w=a.w; b->h=a.h; b->positioned=true;
                const char *alt=attr(descendant(n->child,"cNvPr"),"descr");
                if (alt && !puts_buf(&b->text,alt)) return false;
            }
        } else if (is(n,"sp")) {
            Node *props=child(n,"spPr");
            unsigned color;
            const char *preset=attr(child(props,"prstGeom"),"prst");
            if (!notes && drawing_color(props,&color) && (!preset || !strcmp(preset,"rect"))) {
                Block *b=block_add(w->doc,w->page,RECT);
                if (!b) return false;
                b->x=a.x; b->y=a.y; b->w=a.w; b->h=a.h;
                b->has_color=b->positioned=true; b->color=color;
            } else if (!notes && (child(props,"custGeom") ||
                       (preset && strcmp(preset,"rect")))) {
                loss(w->doc,"unsupported PPTX shape geometry");
            }
            Kind kind=notes ? NOTE : (!strcmp(role,"title") || !strcmp(role,"ctrTitle")) ?
                                      HEADING : PARAGRAPH;
            if (!slide_text(w,child(n,"txBody"),a,kind)) return false;
        } else if (is(n,"graphicFrame")) {
            if (!descendant(n->child,"tbl")) {
                loss(w->doc,"PPTX chart or embedded object skipped");
                continue;
            }
            if (!slide_table(w,n,a)) return false;
        } else if (is(n,"AlternateContent") || is(n,"cxnSp")) {
            loss(w->doc,"PPTX alternate content or connector skipped");
        }
    }
    return true;
}

static Node *part_rels(Word *w, const char *path)
{
    char name[1024];
    const char *slash=strrchr(path,'/');
    int size=slash ? (int)(slash-path+1) : 0;
    snprintf(name,sizeof name,"%.*s_rels/%s.rels",size,path,path+size);
    return xml(w,name);
}

static Node *shape_tree(Node *root)
{
    return child(child(root,"cSld"),"spTree");
}

static bool one_slide(Word *w,const char *path,double width,double height)
{
    Word slide=*w;
    strcpy(slide.part,path);
    slide.rels=part_rels(&slide,path);
    Node *body=xml(&slide,path),*layout=NULL,*master=NULL,*layout_rels=NULL,*notes=NULL;
    bool ok=is(body,"sld") && shape_tree(body);
    if (!ok)
        goto done;
    char layout_path[512], master_path[512];
    if (part_path(layout_path,path,rel(slide.rels,NULL,"slideLayout"))) {
        layout=xml(&slide,layout_path);
        layout_rels=part_rels(&slide,layout_path);
        if (part_path(master_path,layout_path,rel(layout_rels,NULL,"slideMaster")))
            master=xml(&slide,master_path);
    }
    slide.page=page_add(w->doc,width,height,true);
    if (slide.page)
        slide.page->has_background=slide_background(body,&slide.page->background) ||
                                   slide_background(layout,&slide.page->background) ||
                                   slide_background(master,&slide.page->background);
    ok=slide.page && shapes(&slide,shape_tree(body),shape_tree(layout),
                            shape_tree(master),(Transform){0,0,1,1},0,false);
    if (ok && (notes=related(&slide,"notesSlide")))
        ok=shapes(&slide,shape_tree(notes),NULL,NULL,(Transform){0,0,1,1},0,true);
done:
    w->extracted=slide.extracted;
    tree_free(slide.rels);
    tree_free(body);
    tree_free(layout);
    tree_free(layout_rels);
    tree_free(master);
    tree_free(notes);
    return ok;
}

static bool presentation(Word *w,Node *main)
{
    Node *size=child(main,"sldSz");
    double width=metric(size,"cx"),height=metric(size,"cy");
    if (width<72 || width>14400) width=720;
    if (height<72 || height>14400) height=540;
    for (Node *n=child(main,"sldIdLst")->child;n;n=n->next) {
        if (!is(n,"sldId")) continue;
        /* Slide entries also have an unqualified numeric id. */
        const char *id=NULL;
        for (Attr *a=n->attrs;a;a=a->next)
            if (strchr(a->name,':') && !strcmp(local(a->name),"id"))
                id=(char *)a->value.data;
        char path[512];
        if (!id || !part_path(path,w->part,rel(w->rels,id,NULL)) ||
            !one_slide(w,path,width,height))
            return failure(w->doc,"cannot read a PPTX slide");
    }
    return w->doc->len!=0;
}

bool read_office(Document *d, const Buffer *in, Format required)
{
    Word w = {.doc = d};
    if (!mz_zip_reader_init_mem(&w.zip, in->data, in->len, 0))
        return failure(d, "invalid ZIP container");
    Node *package = xml(&w, "_rels/.rels");
    Node *main = NULL, *foot = NULL, *end = NULL;
    bool ok = part_path(w.part, "", rel(package, NULL, "officeDocument")) &&
              (main = xml(&w, w.part));
    if (!ok)
        goto done;
    bool slides = is(main,"presentation") && child(main,"sldIdLst");
    if ((!slides && (!is(main,"document") || !child(main,"body"))) ||
        (required != UNKNOWN && required != (slides ? PPTX : DOCX))) {
        ok = failure(d, "Office package does not match a supported input type");
        goto done;
    }
    char path[1024];
    char *slash = strrchr(w.part, '/');
    int prefix = slash ? (int)(slash - w.part + 1) : 0;
    snprintf(path, sizeof path, "%.*s_rels/%s.rels", prefix, w.part,
             w.part + prefix);
    w.rels = xml(&w, path);
    if (slides) {
        ok = presentation(&w, main);
        goto done;
    }
    w.styles = related(&w, "styles");
    w.numbering = related(&w, "numbering");
    foot = related(&w, "footnotes");
    end = related(&w, "endnotes");
    Node *body = child(main, "body");
    Node *paper = child(child(body, "sectPr"), "pgSz");
    const char *width = attr(paper, "w"), *height = attr(paper, "h");
    double x = width ? strtol(width, NULL, 10) / 20.0 : 612;
    double y = height ? strtol(height, NULL, 10) / 20.0 : 792;
    if (x < 72 || x > 14400) x = 612;
    if (y < 72 || y > 14400) y = 792;
    w.page = page_add(d, x, y, false);
    ok = w.page && headers(&w, "header") && blocks(&w, body, PARAGRAPH) &&
         blocks(&w, foot, NOTE) && blocks(&w, end, NOTE) && headers(&w, "footer");
done:
    tree_free(package);
    tree_free(main);
    tree_free(w.rels);
    tree_free(w.styles);
    tree_free(w.numbering);
    tree_free(foot);
    tree_free(end);
    mz_zip_reader_end(&w.zip);
    return (ok && !d->fatal) || failure(d, "cannot read Office Open XML package");
}

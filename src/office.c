#include "glot.h"
#include <miniz.h>
#include <yxml.h>
#include <tam_uni.h>

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define NS_XML     "http://www.w3.org/XML/1998/namespace"
#define NS_PKG_REL "http://schemas.openxmlformats.org/package/2006/relationships"
#define NS_REL_T   "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define NS_REL_S   "http://purl.oclc.org/ooxml/officeDocument/relationships"
#define NS_WML_T   "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
#define NS_WML_S   "http://purl.oclc.org/ooxml/wordprocessingml/main"
#define NS_PML_T   "http://schemas.openxmlformats.org/presentationml/2006/main"
#define NS_PML_S   "http://purl.oclc.org/ooxml/presentationml/main"
#define NS_DML_T   "http://schemas.openxmlformats.org/drawingml/2006/main"
#define NS_DML_S   "http://purl.oclc.org/ooxml/drawingml/main"
#define NS_WP_T    "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing"
#define NS_WP_S    "http://purl.oclc.org/ooxml/drawingml/wordprocessingDrawing"

typedef struct Attr {
    struct Attr *next;
    char *name;
    const char *ns;
    Buffer value;
} Attr;

typedef struct Node {
    struct Node *next, *child, *tail;
    Attr *attrs;
    char *name;
    const char *ns;
    Buffer text;
} Node;

typedef bool (*NsPred)(const char *ns);

typedef struct NsBind {
    const struct NsBind *prev;
    const char *prefix;
    const char *uri;
} NsBind;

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

static bool ns_wml(const char *ns)
{
    return ns && (!strcmp(ns, NS_WML_T) || !strcmp(ns, NS_WML_S));
}

static bool ns_pml(const char *ns)
{
    return ns && (!strcmp(ns, NS_PML_T) || !strcmp(ns, NS_PML_S));
}

static bool ns_dml(const char *ns)
{
    return ns && (!strcmp(ns, NS_DML_T) || !strcmp(ns, NS_DML_S));
}

static bool ns_wp(const char *ns)
{
    return ns && (!strcmp(ns, NS_WP_T) || !strcmp(ns, NS_WP_S));
}

static bool ns_rel_attr(const char *ns)
{
    return ns && (!strcmp(ns, NS_REL_T) || !strcmp(ns, NS_REL_S));
}

static bool ns_pkg_rel(const char *ns)
{
    return ns && !strcmp(ns, NS_PKG_REL);
}

static bool ns_xml(const char *ns)
{
    return ns && !strcmp(ns, NS_XML);
}

static bool ns_none(const char *ns)
{
    return ns && !*ns;
}

static bool is(const Node *n, const char *name)
{
    return n && !strcmp(local(n->name), name);
}

static bool is_ns(const Node *n, NsPred pred, const char *name)
{
    return n && pred(n->ns) && !strcmp(local(n->name), name);
}

static bool is_w(const Node *n, const char *name)
{
    return is_ns(n, ns_wml, name);
}

static Node *child(const Node *n, const char *name)
{
    for (Node *p = n ? n->child : NULL; p; p = p->next)
        if (is(p, name))
            return p;
    return NULL;
}

static Node *child_ns(const Node *n, NsPred pred, const char *name)
{
    for (Node *p = n ? n->child : NULL; p; p = p->next)
        if (is_ns(p, pred, name))
            return p;
    return NULL;
}

static Node *w_child(const Node *n, const char *name)
{
    return child_ns(n, ns_wml, name);
}

static const char *attr(const Node *n, const char *name)
{
    for (Attr *a = n ? n->attrs : NULL; a; a = a->next)
        if (a->ns && !strcmp(local(a->name), name))
            return a->value.data ? (const char *)a->value.data : "";
    return NULL;
}

static const char *attr_ns(const Node *n, NsPred pred, const char *name)
{
    for (Attr *a = n ? n->attrs : NULL; a; a = a->next)
        if (pred(a->ns) && !strcmp(local(a->name), name))
            return a->value.data ? (const char *)a->value.data : "";
    return NULL;
}

static const char *w_attr(const Node *n, const char *name)
{
    return attr_ns(n, ns_wml, name);
}

static const char *w_val(const Node *n)
{
    return w_attr(n, "val");
}

static const char *r_attr(const Node *n, const char *name)
{
    return attr_ns(n, ns_rel_attr, name);
}

static const char *plain_attr(const Node *n, const char *name)
{
    return attr_ns(n, ns_none, name);
}

static const char *val(const Node *n)
{
    return attr(n, "val");
}

static const char *text(const Node *n)
{
    return n && n->text.data ? (const char *)n->text.data : "";
}

static const char *lookup_ns(const NsBind *scope, const char *prefix, size_t plen)
{
    if (plen == 3 && !memcmp(prefix, "xml", 3))
        return NS_XML;
    for (; scope; scope = scope->prev)
        if (strlen(scope->prefix) == plen && !memcmp(scope->prefix, prefix, plen))
            return scope->uri;
    return plen ? NULL : "";
}

static bool resolve_ns(Node *n, const NsBind *parent)
{
    for (; n; n = n->next) {
        size_t count = 0;
        for (Attr *a = n->attrs; a; a = a->next)
            if (!strcmp(a->name, "xmlns") || !strncmp(a->name, "xmlns:", 6))
                ++count;
        NsBind *binds = count ? malloc(count * sizeof *binds) : NULL;
        if (count && !binds)
            return false;
        const NsBind *scope = parent;
        size_t idx = 0;
        for (Attr *a = n->attrs; a; a = a->next) {
            const char *v = a->value.data ? (const char *)a->value.data : "";
            if (!strcmp(a->name, "xmlns")) {
                binds[idx] = (NsBind){scope, "", v};
                scope = &binds[idx++];
            } else if (!strncmp(a->name, "xmlns:", 6)) {
                binds[idx] = (NsBind){scope, a->name + 6, v};
                scope = &binds[idx++];
            }
        }
        const char *colon = strchr(n->name, ':');
        n->ns = colon ? lookup_ns(scope, n->name, (size_t)(colon - n->name))
                      : lookup_ns(scope, "", 0);
        for (Attr *a = n->attrs; a; a = a->next) {
            if (!strcmp(a->name, "xmlns") || !strncmp(a->name, "xmlns:", 6)) {
                a->ns = NULL;
                continue;
            }
            const char *ac = strchr(a->name, ':');
            a->ns = ac ? lookup_ns(scope, a->name, (size_t)(ac - a->name)) : "";
        }
        bool ok = resolve_ns(n->child, scope);
        free(binds);
        if (!ok)
            return false;
    }
    return true;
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
    if (yxml_eof(&x) == YXML_OK && !depth && resolve_ns(root, NULL))
        return root;
invalid:
    tree_free(root);
    return NULL;
}

typedef struct {
    char **keys;
    unsigned *vals;
    size_t len, cap, vcap;
} IdMap;

static unsigned idmap_find(IdMap *m, const char *key)
{
    if (!m || !key)
        return 0;
    for (size_t i = 0; i < m->len; ++i)
        if (!strcmp(m->keys[i], key))
            return m->vals[i];
    return 0;
}

static unsigned idmap_id(IdMap *m, Document *d, const char *key)
{
    if (!m || !key)
        return 0;
    for (size_t i = 0; i < m->len; ++i)
        if (!strcmp(m->keys[i], key))
            return m->vals[i];
    if (d->next_id == UINT_MAX ||
        !grow((void **)&m->keys, &m->cap, m->len + 1, sizeof(*m->keys)) ||
        !grow((void **)&m->vals, &m->vcap, m->len + 1, sizeof(*m->vals)))
        return 0;
    char *copy = strdup(key);
    if (!copy)
        return 0;
    m->keys[m->len] = copy;
    m->vals[m->len] = ++d->next_id;
    return m->vals[m->len++];
}

static void idmap_free(IdMap *m)
{
    if (!m)
        return;
    for (size_t i = 0; i < m->len; ++i)
        free(m->keys[i]);
    free(m->keys);
    free(m->vals);
    free(m);
}

typedef struct {
    unsigned fmt;
    long start, restart_after;
    bool has;
} NumLevel;

typedef struct {
    char *id;
    NumLevel level[9];
} NumAbs;

typedef struct {
    char *num_id, *abs_id;
    long start_override[9];
    bool has_override[9];
} NumInst;

typedef struct {
    char *num_id;
    long value[9];
    bool started[9];
} NumCount;

typedef struct {
    Document *doc;
    Page *page;
    mz_zip_archive zip;
    size_t extracted;
    Node *styles, *rels, *numbering, *settings;
    char part[512];
    bool page_break;
    unsigned slide;
    Block *parent, *section;
    unsigned pending_note, note_refs;
    unsigned pending_bookmark;
    bool even_headers;
    Block *lists[9], *last_item[9], *list_parent;
    char *list_num[9];
    unsigned list_depth;
    NumAbs *abstracts;
    size_t abstracts_len, abstracts_cap;
    NumInst *nums;
    size_t nums_len, nums_cap;
    NumCount *counters;
    size_t counters_len, counters_cap;
    IdMap *links, *notes, *bookmarks, *bookmark_seen;
} Word;

static void list_reset(Word *w)
{
    for (unsigned i = 0; i < 9; ++i) {
        w->lists[i] = NULL;
        w->last_item[i] = NULL;
        free(w->list_num[i]);
        w->list_num[i] = NULL;
    }
    w->list_depth = 0;
    w->list_parent = NULL;
}

static bool entry(Word *w, const char *name, Buffer *data)
{
    int index = mz_zip_reader_locate_file(&w->zip, name, NULL, MZ_ZIP_FLAG_CASE_SENSITIVE);
    if (index < 0)
        index = mz_zip_reader_locate_file(&w->zip, name, NULL, 0);
    if (index < 0)
        return false;
    mz_zip_archive_file_stat stat;
    if (!mz_zip_reader_file_stat(&w->zip, (mz_uint)index, &stat) ||
        stat.m_uncomp_size > GLOT_LIMIT ||
        stat.m_uncomp_size > GLOT_EXPANDED - w->extracted)
        return failure(w->doc, "Office part exceeds the decompression limit");
    size_t n = (size_t)stat.m_uncomp_size;
    if (!grow((void **)&data->data, &data->cap, n + 1, 1))
        return failure(w->doc, "out of memory");
    if (!mz_zip_reader_extract_to_mem(&w->zip, (mz_uint)index, data->data, n, 0))
        return failure(w->doc, "malformed or encrypted Office part");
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
            failure(w->doc, "invalid or oversized XML part in Office package");
    }
    free(b.data);
    return out;
}

static bool rel_type_is(const char *value, const char *type)
{
    static const char *bases[] = {NS_REL_T "/", NS_REL_S "/"};
    if (!value || !type)
        return false;
    for (size_t i = 0; i < 2; ++i) {
        size_t blen = strlen(bases[i]);
        if (!strncmp(value, bases[i], blen) && !strcmp(value + blen, type))
            return true;
    }
    return false;
}

static Node *rel(Node *rels, const char *id, const char *type)
{
    if (!is_ns(rels, ns_pkg_rel, "Relationships"))
        return NULL;
    for (Node *n = rels->child; n; n = n->next) {
        if (!is_ns(n, ns_pkg_rel, "Relationship"))
            continue;
        const char *rid = plain_attr(n, "Id");
        const char *rtype = plain_attr(n, "Type");
        if (id && (!rid || strcmp(id, rid)))
            continue;
        if (type && !rel_type_is(rtype, type))
            continue;
        if (id || type)
            return n;
    }
    return NULL;
}

static bool part_path(char path[512], const char *base, const Node *relationship)
{
    const char *s = plain_attr(relationship, "Target");
    const char *mode = plain_attr(relationship, "TargetMode");
    if (!s || !*s || (mode && strcmp(mode, "Internal")) || strchr(s, '\\') ||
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
    if (!is_w(styles, "styles"))
        return NULL;
    for (Node *n = styles->child; n; n = n->next) {
        const char *named = is_w(n, "style") ? w_attr(n, "styleId") : NULL;
        if (id && named && !strcmp(id, named))
            return n;
    }
    return NULL;
}

static bool on(Node *n)
{
    const char *s = w_val(n);
    return !s || (strcmp(s, "0") && strcmp(s, "false") &&
                  strcmp(s, "none") && strcmp(s, "off"));
}

static void run_style(Block *b, Node *p)
{
    const char *names[] = {"b", "i", "u"};
    for (unsigned i = 0; i < 3; ++i) {
        Node *flag = w_child(p, names[i]);
        if (flag)
            b->style = on(flag) ? b->style | (1u << i) : b->style & ~(1u << i);
    }
    const char *size = w_val(w_child(p, "sz"));
    if (size) {
        long n = strtol(size, NULL, 10);
        if (n > 0 && n < 500)
            b->size = (double)n / 2;
    }
    const char *color = w_val(w_child(p, "color"));
    if (color && strlen(color) == 6 && strspn(color, "0123456789abcdefABCDEF") == 6) {
        b->color = (unsigned)strtoul(color, NULL, 16);
        b->has_color = true;
    }
}

static void inherited(Word *w, Block *b, Node *s, unsigned depth)
{
    if (!s || depth == 32)
        return;
    inherited(w, b, style(w->styles, w_val(w_child(s, "basedOn"))), depth + 1);
    run_style(b, w_child(s, "rPr"));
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

static Node *descendant_ns(Node *n, NsPred pred, const char *name)
{
    for (; n; n = n->next) {
        if (is_ns(n, pred, name))
            return n;
        Node *p = descendant_ns(n->child, pred, name);
        if (p)
            return p;
    }
    return NULL;
}

static Block *word_block(Word *w, Kind kind)
{
    if (w->page_break && w->page->len > 0) {
        w->page = page_add(w->doc, w->page->width, w->page->height, false);
        if (!w->page)
            return NULL;
        w->page_break = false;
        list_reset(w);
        if (w->parent && w->section) {
            /* A section spanning a page break continues as a new SECTION
               node carrying the same stable id on the new page. Content
               after a break inside a deeper container (a cell) rejoins
               the section; the container itself stays on its own page. */
            Block *s = block_add(w->doc, w->page, SECTION);
            if (!s)
                return NULL;
            s->id = w->section->id;
            w->section = s;
            w->parent = s;
        } else if (w->parent) {
            w->parent = NULL;
        }
    }
    if (w->parent)
        return child_add(w->doc, w->parent, kind);
    return block_add(w->doc, w->page, kind);
}

static bool image(Word *w, Node *n)
{
    Node *blip = descendant_ns(n->child, ns_dml, "blip");
    const char *id = r_attr(blip, "embed");
    char path[512];
    if (!id || !part_path(path, w->part, rel(w->rels, id, "image"))) {
        char message[96];
        if (w->slide)
            snprintf(message, sizeof message,
                     "Office drawing or external image skipped on slide %u", w->slide);
        else
            snprintf(message, sizeof message, "Office drawing or external image skipped");
        loss(w->doc, message);
        return true;
    }
    Buffer data = {0};
    if (!entry(w, path, &data)) {
        char message[96];
        free(data.data);
        if (w->slide)
            snprintf(message, sizeof message, "Office image part missing on slide %u", w->slide);
        else
            snprintf(message, sizeof message, "Office image part missing");
        loss(w->doc, message);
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
    Block *b = word_block(w, PICTURE);
    if (!b) {
        free(data.data);
        return false;
    }
    b->image = data;
    b->mime = mime;
    Node *props = descendant_ns(n->child, ns_wp, "docPr");
    Node *extent = descendant_ns(n->child, ns_wp, "extent");
    const char *cx = plain_attr(extent, "cx"), *cy = plain_attr(extent, "cy");
    if (cx && cy) {
        b->w = strtol(cx, NULL, 10) / 12700.0;
        b->h = strtol(cy, NULL, 10) / 12700.0;
    }
    const char *alt = plain_attr(props, "descr");
    return !alt || puts_buf(&b->text, alt);
}

static bool space_preserved(const Node *n, bool inherited_preserve)
{
    const char *sp = attr_ns(n, ns_xml, "space");
    if (sp)
        return !strcmp(sp, "preserve");
    return inherited_preserve;
}

static bool is_xml_ws(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool append_word_text(Buffer *b, const char *s, bool preserve)
{
    size_t len = strlen(s);
    if (!preserve) {
        while (len && is_xml_ws((unsigned char)*s)) {
            ++s;
            --len;
        }
        while (len && is_xml_ws((unsigned char)s[len - 1]))
            --len;
    }
    while (len) {
        if (*s == '\r' && len > 1 && s[1] == '\n') {
            ++s;
            --len;
            continue;
        }
        uint32_t cp;
        size_t n = tam_utf8_decode(s, len, &cp);
        if (!scalar(b, cp))
            return false;
        s += n;
        len -= n;
    }
    return true;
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

static unsigned num_fmt_of(const char *f)
{
    if (!f || !strcmp(f, "bullet") || !strcmp(f, "none"))
        return LIST_BULLET;
    if (!strcmp(f, "lowerLetter"))
        return LIST_LOWER_LETTER;
    if (!strcmp(f, "upperLetter"))
        return LIST_UPPER_LETTER;
    if (!strcmp(f, "lowerRoman"))
        return LIST_LOWER_ROMAN;
    if (!strcmp(f, "upperRoman"))
        return LIST_UPPER_ROMAN;
    return LIST_DECIMAL;
}

static bool parse_numbering(Word *w)
{
    if (!is_w(w->numbering, "numbering"))
        return true;
    for (Node *n = w->numbering->child; n; n = n->next) {
        if (is_w(n, "abstractNum")) {
            const char *id = w_attr(n, "abstractNumId");
            if (!id)
                continue;
            if (!grow((void **)&w->abstracts, &w->abstracts_cap,
                      w->abstracts_len + 1, sizeof(*w->abstracts)))
                return failure(w->doc, "out of memory");
            NumAbs *a = &w->abstracts[w->abstracts_len++];
            *a = (NumAbs){0};
            if (!(a->id = strdup(id)))
                return failure(w->doc, "out of memory");
            for (unsigned i = 0; i < 9; ++i)
                a->level[i].restart_after = (long)i - 1;
            for (Node *l = n->child; l; l = l->next) {
                const char *index = w_attr(l, "ilvl");
                if (!is_w(l, "lvl") || !index)
                    continue;
                unsigned long level = strtoul(index, NULL, 10);
                if (level > 8)
                    continue;
                NumLevel *d = &a->level[level];
                d->has = true;
                d->fmt = num_fmt_of(w_val(w_child(l, "numFmt")));
                const char *start = w_val(w_child(l, "start"));
                d->start = start ? strtol(start, NULL, 10) : 1;
                const char *restart = w_val(w_child(l, "lvlRestart"));
                if (restart) {
                    long after = strtol(restart, NULL, 10);
                    d->restart_after = after > 0 ? after - 1 : -1;
                }
            }
        } else if (is_w(n, "num")) {
            const char *id = w_attr(n, "numId");
            if (!id)
                continue;
            if (!grow((void **)&w->nums, &w->nums_cap, w->nums_len + 1,
                      sizeof(*w->nums)))
                return failure(w->doc, "out of memory");
            NumInst *inst = &w->nums[w->nums_len++];
            *inst = (NumInst){0};
            const char *abs_id = w_val(w_child(n, "abstractNumId"));
            if (!(inst->num_id = strdup(id)) ||
                !(inst->abs_id = strdup(abs_id ? abs_id : "")))
                return failure(w->doc, "out of memory");
            for (Node *l = n->child; l; l = l->next) {
                const char *index = w_attr(l, "ilvl");
                if (!is_w(l, "lvlOverride") || !index)
                    continue;
                unsigned long level = strtoul(index, NULL, 10);
                if (level > 8)
                    continue;
                const char *start = w_val(w_child(l, "startOverride"));
                if (start) {
                    inst->has_override[level] = true;
                    inst->start_override[level] = strtol(start, NULL, 10);
                }
            }
        }
    }
    return true;
}

static void numbering_free(Word *w)
{
    for (size_t i = 0; i < w->abstracts_len; ++i)
        free(w->abstracts[i].id);
    free(w->abstracts);
    for (size_t i = 0; i < w->nums_len; ++i) {
        free(w->nums[i].num_id);
        free(w->nums[i].abs_id);
    }
    free(w->nums);
    for (size_t i = 0; i < w->counters_len; ++i)
        free(w->counters[i].num_id);
    free(w->counters);
}

typedef struct {
    bool item, numbered;
    unsigned fmt, number;
    const char *num_id;
} NumResult;

static bool num_resolve(Word *w, Node *properties, unsigned level,
                        NumResult *out)
{
    *out = (NumResult){0};
    const char *id = w_val(w_child(properties, "numId"));
    if (!id || !strcmp(id, "0"))
        return true;
    out->item = true;
    out->num_id = id;
    out->fmt = LIST_BULLET;
    NumInst *inst = NULL;
    for (size_t i = 0; i < w->nums_len; ++i)
        if (!strcmp(w->nums[i].num_id, id))
            inst = &w->nums[i];
    NumAbs *abs = NULL;
    if (inst)
        for (size_t i = 0; i < w->abstracts_len; ++i)
            if (!strcmp(w->abstracts[i].id, inst->abs_id))
                abs = &w->abstracts[i];
    if (!abs || !abs->level[level].has)
        return true;
    NumLevel *d = &abs->level[level];
    out->fmt = d->fmt;
    if (d->fmt == LIST_BULLET)
        return true;
    out->numbered = true;
    NumCount *c = NULL;
    for (size_t i = 0; i < w->counters_len; ++i)
        if (!strcmp(w->counters[i].num_id, id))
            c = &w->counters[i];
    if (!c) {
        if (!grow((void **)&w->counters, &w->counters_cap,
                  w->counters_len + 1, sizeof(*w->counters)))
            return failure(w->doc, "out of memory");
        c = &w->counters[w->counters_len++];
        *c = (NumCount){0};
        if (!(c->num_id = strdup(id)))
            return failure(w->doc, "out of memory");
    }
    if (!c->started[level]) {
        c->value[level] = inst->has_override[level]
                              ? inst->start_override[level] : d->start;
        c->started[level] = true;
    } else {
        ++c->value[level];
    }
    for (unsigned m = level + 1; m < 9; ++m)
        if (c->started[m] && abs->level[m].restart_after == (long)level)
            c->started[m] = false;
    out->number = c->value[level] < 1 ? 1 : (unsigned)c->value[level];
    return true;
}

typedef struct {
    Kind kind;
    unsigned style, level, color;
    double size;
    bool numbered, has_color;
    unsigned number, num_fmt;
    const char *num_id;
    Block *cur;
    bool used_kind;
} ParaState;

static bool list_slot_clear(Word *w, unsigned at)
{
    w->lists[at] = NULL;
    w->last_item[at] = NULL;
    free(w->list_num[at]);
    w->list_num[at] = NULL;
    return true;
}

static bool append_anchor_run(Block *b, unsigned bookmark_id)
{
    if (b->runs_len >= 100000 ||
        !grow((void **)&b->runs, &b->runs_cap, b->runs_len + 1, sizeof(Run)))
        return false;
    Run *r = &b->runs[b->runs_len++];
    *r = (Run){.start = b->text.len, .end = b->text.len,
               .bookmark_id = bookmark_id};
    return true;
}

static Block *para_block(Word *w, ParaState *ps)
{
    if (ps->cur)
        return ps->cur;
    Kind k = ps->used_kind && ps->kind == ITEM ? PARAGRAPH : ps->kind;
    Block *b;
    if (k == ITEM) {
        unsigned level = ps->level > 8 ? 8 : ps->level;
        if (w->list_parent != w->parent || !w->lists[0]) {
            list_reset(w);
            w->list_parent = w->parent;
        }
        if (w->list_depth > level + 1) {
            for (unsigned i = level + 1; i < w->list_depth; ++i)
                list_slot_clear(w, i);
            w->list_depth = level + 1;
        }
        if (w->list_depth == level + 1 && w->lists[level]) {
            const char *have = w->list_num[level];
            bool same = (have == ps->num_id) ||
                        (have && ps->num_id && !strcmp(have, ps->num_id));
            if (!same) {
                list_slot_clear(w, level);
                w->list_depth = level;
            }
        }
        while (w->list_depth <= level) {
            unsigned at = w->list_depth;
            Block *list;
            if (at == 0)
                list = word_block(w, LIST);
            else {
                if (!w->last_item[at - 1])
                    break;
                list = child_add(w->doc, w->last_item[at - 1], LIST);
            }
            if (!list)
                return NULL;
            list->level = at == level ? ps->level : at;
            list->numbered = at == level ? ps->numbered : false;
            list->num_fmt = at == level ? ps->num_fmt : LIST_BULLET;
            if (at == level && ps->num_id &&
                !(w->list_num[at] = strdup(ps->num_id)))
                return NULL;
            w->lists[at] = list;
            w->list_depth++;
        }
        if (w->list_depth <= level || !w->lists[level]) {
            b = word_block(w, ITEM);
            if (!b)
                return NULL;
        } else {
            b = child_add(w->doc, w->lists[level], ITEM);
            if (!b)
                return NULL;
            b->list_ref = w->lists[level]->id;
            w->last_item[level] = b;
        }
    } else {
        list_reset(w);
        b = word_block(w, k);
        if (!b)
            return NULL;
    }
    b->style = ps->style;
    b->level = ps->level;
    b->color = ps->color;
    b->size = ps->size;
    b->numbered = k == ITEM ? ps->numbered : false;
    b->number = k == ITEM ? ps->number : 0;
    b->num_fmt = k == ITEM ? ps->num_fmt : LIST_BULLET;
    b->has_color = ps->has_color;
    if (w->pending_note && k == NOTE) {
        b->note_id = w->pending_note;
        w->pending_note = 0;
    }
    if (w->pending_bookmark) {
        unsigned bm = w->pending_bookmark;
        w->pending_bookmark = 0;
        if (!append_anchor_run(b, bm))
            return NULL;
    }
    ps->cur = b;
    ps->used_kind = true;
    return b;
}

/* Stable id for a bookmark target, assigned once per name; 0 when the
   name was already anchored or cannot be recorded. */
static unsigned bookmark_id_for(Word *w, const char *name)
{
    if (!name || !*name || idmap_find(w->bookmark_seen, name))
        return 0;
    unsigned id = idmap_id(w->bookmarks, w->doc, name);
    if (!id || !idmap_id(w->bookmark_seen, w->doc, name))
        return 0;
    return id;
}

static bool bookmark_anchor(Word *w, ParaState *ps, const char *name)
{
    unsigned id = bookmark_id_for(w, name);
    if (!id)
        return true;
    Block *b = para_block(w, ps);
    return b && append_anchor_run(b, id);
}

static bool flush_run(Block *b, size_t start, const Block *sv, const char *target,
                      unsigned link_id)
{
    if (!b || start == b->text.len)
        return true;
    if (b->runs_len >= 100000 ||
        !grow((void **)&b->runs, &b->runs_cap, b->runs_len + 1, sizeof(Run)))
        return false;
    Run *r = &b->runs[b->runs_len++];
    *r = (Run){.start = start, .end = b->text.len,
               .style = sv->style, .size = sv->size,
               .color = sv->color, .has_color = sv->has_color,
               .link_id = link_id};
    if (target && !(r->link = strdup(target)))
        return false;
    return true;
}

static bool word_run(Word *w, ParaState *ps, Node *n, const char *target, bool preserve)
{
    bool run_preserve = space_preserved(n, preserve);
    Block sv = {.style = ps->style, .size = ps->size,
                .color = ps->color, .has_color = ps->has_color};
    Node *p = w_child(n, "rPr");
    inherited(w, &sv, style(w->styles, w_val(w_child(p, "rStyle"))), 0);
    run_style(&sv, p);
    unsigned link_id = target ? idmap_id(w->links, w->doc, target) : 0;

    size_t start = ps->cur ? ps->cur->text.len : 0;
    for (Node *v = n->child; v; v = v->next) {
        if (is_w(v, "rPr") || is_w(v, "delText") || is_w(v, "instrText") ||
            is_w(v, "lastRenderedPageBreak") || is_w(v, "fldChar"))
            continue;
        if (is_w(v, "t")) {
            Buffer tmp = {0};
            if (!append_word_text(&tmp, text(v), space_preserved(v, run_preserve))) {
                free(tmp.data);
                return false;
            }
            if (tmp.len) {
                Block *b = para_block(w, ps);
                if (!b) {
                    free(tmp.data);
                    return false;
                }
                if (start > b->text.len)
                    start = b->text.len;
                bool ok = append(&b->text, tmp.data, tmp.len);
                free(tmp.data);
                if (!ok)
                    return false;
            } else {
                free(tmp.data);
            }
        } else if (is_w(v, "tab") || is_w(v, "cr")) {
            Block *b = para_block(w, ps);
            if (!b)
                return false;
            if (start > b->text.len)
                start = b->text.len;
            if (!puts_buf(&b->text, is_w(v, "tab") ? "\t" : "\n"))
                return false;
        } else if (is_w(v, "br")) {
            const char *type = w_attr(v, "type");
            if (type && !strcmp(type, "page")) {
                if (!flush_run(ps->cur, start, &sv, target, link_id))
                    return false;
                w->page_break = true;
                ps->cur = NULL;
                start = 0;
            } else {
                Block *b = para_block(w, ps);
                if (!b)
                    return false;
                if (start > b->text.len)
                    start = b->text.len;
                if (!puts_buf(&b->text, "\n"))
                    return false;
            }
        } else if (is_w(v, "footnoteReference") ||
                   is_w(v, "endnoteReference")) {
            if (!flush_run(ps->cur, start, &sv, target, link_id))
                return false;
            const char *src = w_attr(v, "id");
            if (src) {
                char key[80];
                snprintf(key, sizeof key, "%s:%s",
                         is_w(v, "footnoteReference") ? "fn" : "en", src);
                unsigned anchor = idmap_id(w->notes, w->doc, key);
                if (anchor) {
                    Block *b = para_block(w, ps);
                    if (!b)
                        return false;
                    if (b->runs_len >= 100000 ||
                        !grow((void **)&b->runs, &b->runs_cap, b->runs_len + 1,
                              sizeof(Run)))
                        return false;
                    Run *r = &b->runs[b->runs_len++];
                    *r = (Run){.start = b->text.len, .end = b->text.len,
                               .style = sv.style, .size = sv.size,
                               .color = sv.color, .has_color = sv.has_color,
                               .note_id = anchor, .note_ref = ++w->note_refs};
                }
            }
            start = ps->cur ? ps->cur->text.len : 0;
        } else if (is_w(v, "drawing")) {
            if (!flush_run(ps->cur, start, &sv, target, link_id))
                return false;
            Page *before_page = w->page;
            size_t before_nodes = w->doc->nodes;
            if (!image(w, v))
                return false;
            list_reset(w);
            if (w->page != before_page || w->doc->nodes > before_nodes) {
                ps->cur = NULL;
                start = 0;
            } else {
                start = ps->cur ? ps->cur->text.len : 0;
            }
        } else if (is_w(v, "object") || is_w(v, "pict")) {
            loss(w->doc, "DOCX embedded object skipped");
        }
    }
    return flush_run(ps->cur, start, &sv, target, link_id);
}

static bool inlines(Word *w, ParaState *ps, Node *n, const char *target, bool preserve)
{
    for (; n; n = n->next) {
        bool p = space_preserved(n, preserve);
        if (is_w(n, "r")) {
            if (!word_run(w, ps, n, target, p))
                return false;
        } else if (is_w(n, "hyperlink")) {
            const char *id = r_attr(n, "id");
            Node *r = id ? rel(w->rels, id, "hyperlink") : NULL;
            const char *href = r ? plain_attr(r, "Target") : NULL;
            const char *anchor = w_attr(n, "anchor");
            Buffer ref = {0};
            if (href && anchor && !strchr(href, '#')) {
                if (!puts_buf(&ref, href) || !puts_buf(&ref, "#") || !puts_buf(&ref, anchor)) {
                    free(ref.data);
                    return false;
                }
                href = (char *)ref.data;
            } else if (!href && anchor) {
                unsigned bm = idmap_find(w->bookmarks, anchor);
                char bm_target[40];
                const char *name = anchor;
                if (bm) {
                    snprintf(bm_target, sizeof bm_target, "bm-%u", bm);
                    name = bm_target;
                }
                if (!puts_buf(&ref, "#") || !puts_buf(&ref, name)) {
                    free(ref.data);
                    return false;
                }
                href = (char *)ref.data;
            }
            if (id && !r) {
                loss(w->doc, "unsafe DOCX link skipped");
                href = NULL;
            } else if (href && !safe_link(href)) {
                loss(w->doc, "unsafe DOCX link skipped");
                href = NULL;
            }
            bool ok = inlines(w, ps, n->child, href, p);
            free(ref.data);
            if (!ok)
                return false;
        } else if (is_w(n, "ins") || is_w(n, "moveTo") || is_w(n, "sdt") ||
                   is_w(n, "sdtContent") || is_w(n, "fldSimple") ||
                   is_w(n, "smartTag")) {
            /* Inserted content is part of the default view. A complex
               field's cached result runs are likewise kept: word_run
               skips fldChar and instrText, so only the result shows. */
            if (!inlines(w, ps, n->child, target, p))
                return false;
        } else if (is_w(n, "del") || is_w(n, "moveFrom")) {
            /* Deleted content is outside the default view. */
            continue;
        } else if (is_w(n, "bookmarkStart")) {
            if (!bookmark_anchor(w, ps, w_attr(n, "name")))
                return false;
        }
    }
    return true;
}

static Node *style_chain_ppr(Node *styles, Node *s, const char *name)
{
    for (unsigned depth = 0; s && depth < 32; ++depth) {
        Node *found = w_child(w_child(s, "pPr"), name);
        if (found)
            return found;
        s = style(styles, w_val(w_child(s, "basedOn")));
    }
    return NULL;
}

static bool paragraph(Word *w, Node *n, Kind kind, bool preserve)
{
    Node *p = w_child(n, "pPr");
    Node *pbb = w_child(p, "pageBreakBefore");
    if (pbb && on(pbb))
        w->page_break = true;
    Block base = {.kind = kind};
    const char *id = w_val(w_child(p, "pStyle"));
    Node *s = style(w->styles, id);
    inherited(w, &base, s, 0);
    run_style(&base, w_child(p, "rPr"));
    const char *outline = w_val(w_child(p, "outlineLvl"));
    if (!outline)
        outline = w_val(style_chain_ppr(w->styles, s, "outlineLvl"));
    NumResult num = {0};
    bool have_num = false;
    if (kind == PARAGRAPH && !outline &&
        !(id && !strncasecmp(id, "Heading", 7))) {
        Node *num_node = w_child(p, "numPr");
        if (!num_node)
            num_node = style_chain_ppr(w->styles, s, "numPr");
        if (num_node) {
            const char *l = w_val(w_child(num_node, "ilvl"));
            unsigned long level = l ? strtoul(l, NULL, 10) : 0;
            if (level > 8) {
                loss(w->doc, "DOCX list level exceeds the supported range");
                level = 8;
            }
            if (!num_resolve(w, num_node, (unsigned)level, &num))
                return false;
            have_num = num.item;
            if (have_num)
                base.level = (unsigned)level;
        }
    }
    if (kind == PARAGRAPH && (outline || (id && !strncasecmp(id, "Heading", 7)))) {
        base.kind = HEADING;
        long value = outline ? strtol(outline, NULL, 10) : strtol(id + 7, NULL, 10);
        if (outline && value >= 0 && value < 6)
            ++value;
        base.level = value >= 1 && value <= 6 ? (unsigned)value : 1;
    } else if (kind == PARAGRAPH && have_num) {
        base.kind = ITEM;
        base.numbered = num.numbered;
        base.number = num.number;
        base.num_fmt = num.fmt;
    }
    ParaState ps = {
        .kind = base.kind, .style = base.style, .level = base.level,
        .color = base.color, .size = base.size, .numbered = base.numbered,
        .has_color = base.has_color, .number = base.number,
        .num_fmt = base.num_fmt, .num_id = num.num_id
    };
    if (!inlines(w, &ps, n->child, NULL, space_preserved(n, preserve)))
        return false;
    Node *sect = w_child(p, "sectPr");
    if (sect) {
        const char *type = w_val(w_child(sect, "type"));
        if (!type || strcmp(type, "continuous"))
            w->page_break = true;
    }
    return true;
}

typedef struct {
    unsigned origin_id; /* stable block id; Block pointers move on realloc */
    unsigned origin_col;
    bool continued;
} GridCol;

static Block *find_by_id(Block *blocks, size_t len, unsigned id)
{
    for (size_t i = 0; i < len; ++i) {
        if (blocks[i].id == id)
            return &blocks[i];
        Block *found = find_by_id(blocks[i].children,
                                  blocks[i].children_len, id);
        if (found)
            return found;
    }
    return NULL;
}

static Block *origin_block(Word *w, unsigned id)
{
    if (!id)
        return NULL;
    for (size_t i = 0; i < w->doc->len; ++i) {
        Block *found = find_by_id(w->doc->pages[i].blocks,
                                  w->doc->pages[i].len, id);
        if (found)
            return found;
    }
    return NULL;
}

static bool grid_ensure(Word *w, GridCol **grid, size_t *len, size_t *cap,
                        unsigned columns)
{
    if (columns <= *len)
        return true;
    if (columns > 512)
        return failure(w->doc, "DOCX table exceeds the supported column range");
    if (!grow((void **)grid, cap, columns, sizeof(**grid)))
        return failure(w->doc, "out of memory");
    for (size_t i = *len; i < columns; ++i)
        (*grid)[i] = (GridCol){0};
    *len = columns;
    return true;
}

static bool blocks(Word *w, Node *parent, Kind kind, bool preserve);

static bool table_blocks(Word *w, Node *tbl, Kind kind, bool preserve)
{
    list_reset(w);
    GridCol *grid = NULL;
    size_t grid_len = 0, grid_cap = 0;
    bool ok = true;
    for (Node *r = tbl->child; r && ok; r = r->next) {
        if (!is_w(r, "tr"))
            continue;
        for (size_t i = 0; i < grid_len; ++i)
            grid[i].continued = false;
        Block *row = word_block(w, TABLE_ROW);
        if (!row)
            return false;
        unsigned col = 0;
        for (Node *c = r->child; c && ok; c = c->next) {
            if (!is_w(c, "tc"))
                continue;
            Node *tcpr = w_child(c, "tcPr");
            const char *span = w_val(w_child(tcpr, "gridSpan"));
            unsigned long count = span ? strtoul(span, NULL, 10) : 1;
            if (count > 512) {
                loss(w->doc, "DOCX table column span exceeds the supported range");
                count = 512;
            }
            unsigned width = count > 0 ? (unsigned)count : 1;
            Node *vm = w_child(tcpr, "vMerge");
            const char *vmval = vm ? w_val(vm) : NULL;
            bool restart = vm && vmval && !strcmp(vmval, "restart");
            bool continuation = vm && !restart;
            /* A normal cell at a covered column ends the merge: skip the
               covered slots without extending the span. Only an explicit
               continuation cell extends it. */
            while (!continuation && col < grid_len && grid[col].origin_id &&
                   !grid[col].continued) {
                grid[col].continued = true;
                ++col;
            }
            if (col >= 512) {
                loss(w->doc, "DOCX table exceeds the supported column range");
                continue;
            }
            if (width > 512 - col)
                width = 512 - col;
            if (!grid_ensure(w, &grid, &grid_len, &grid_cap, col + width)) {
                ok = false;
                break;
            }
            if (continuation) {
                unsigned origin_id = grid[col].origin_id;
                Block *origin = origin_block(w, origin_id);
                bool rectangular = origin && grid[col].origin_col == col &&
                                   origin->colspan == width;
                if (rectangular)
                    for (unsigned k = col; k < col + width; ++k)
                        if (grid[k].origin_id != origin_id ||
                            grid[k].origin_col != col)
                            rectangular = false;
                if (!rectangular)
                    loss(w->doc,
                         "DOCX vertically merged cell does not form a rectangle");
                if (origin)
                    origin->rowspan++;
                Block *cell = child_add(w->doc, row, CELL);
                if (!cell) {
                    ok = false;
                    break;
                }
                cell->colspan = width;
                cell->covered = true;
                for (unsigned k = col; k < col + width; ++k) {
                    grid[k].origin_id = origin_id;
                    grid[k].origin_col = col;
                    grid[k].continued = true;
                }
                col += width;
                continue;
            }
            Block *cell = child_add(w->doc, row, CELL);
            if (!cell) {
                ok = false;
                break;
            }
            cell->colspan = width;
            cell->rowspan = 1;
            Block *save_parent = w->parent;
            w->parent = cell;
            list_reset(w);
            ok = blocks(w, c, kind, preserve);
            w->parent = save_parent;
            list_reset(w);
            if (!ok)
                break;
            /* Keep the cell's own text as its flattened content
               for writers that consume cells as plain text. */
            if (!block_flat_text(cell, &cell->text)) {
                ok = false;
                break;
            }
            for (unsigned k = col; k < col + width; ++k) {
                grid[k].origin_id = restart ? cell->id : 0;
                grid[k].origin_col = col;
                grid[k].continued = restart;
            }
            col += width;
        }
        for (size_t i = 0; i < grid_len; ++i)
            if (grid[i].origin_id && !grid[i].continued)
                grid[i].origin_id = 0;
    }
    free(grid);
    return ok;
}

static bool blocks(Word *w, Node *parent, Kind kind, bool preserve)
{
    bool p = space_preserved(parent, preserve);
    for (Node *n = parent ? parent->child : NULL; n; n = n->next) {
        if (is_w(n, "p")) {
            if (!paragraph(w, n, kind, p))
                return false;
        } else if (is_w(n, "tbl")) {
            if (!table_blocks(w, n, kind, p))
                return false;
        } else if (is_w(n, "sdt") || is_w(n, "sdtContent") ||
                   is_w(n, "ins") || is_w(n, "moveTo")) {
            if (!blocks(w, n, kind, p))
                return false;
        } else if (is_w(n, "del") || is_w(n, "moveFrom")) {
            continue;
        } else if (is_w(n, "bookmarkStart")) {
            unsigned bm = bookmark_id_for(w, w_attr(n, "name"));
            if (bm)
                w->pending_bookmark = bm;
        } else if (is_w(n, "altChunk")) {
            loss(w->doc, "DOCX alternate content skipped");
        }
    }
    return true;
}

typedef struct {
    char **items;
    size_t len, cap;
} StrList;

static void strlist_free(StrList *l)
{
    for (size_t i = 0; i < l->len; ++i)
        free(l->items[i]);
    free(l->items);
}

static bool strlist_has(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->len; ++i)
        if (!strcmp(l->items[i], s))
            return true;
    return false;
}

static bool strlist_add(StrList *l, const char *s)
{
    if (!s || !*s || strlist_has(l, s))
        return true;
    if (!grow((void **)&l->items, &l->cap, l->len + 1, sizeof(*l->items)))
        return false;
    char *copy = strdup(s);
    if (!copy)
        return false;
    l->items[l->len++] = copy;
    return true;
}

static bool collect_refs(Node *n, const char *elem, bool is_rel_id, StrList *out)
{
    for (; n; n = n->next) {
        if (is_w(n, elem)) {
            const char *v = is_rel_id ? r_attr(n, "id") : w_attr(n, "id");
            if (v && !strlist_add(out, v))
                return false;
        }
        if (!collect_refs(n->child, elem, is_rel_id, out))
            return false;
    }
    return true;
}

static Node *part_rels(Word *w, const char *path);

static bool word_subpart_blocks(Word *w, const char *path, const char *root_name,
                                Node *root_override, Kind kind)
{
    Word sub = *w;
    snprintf(sub.part, sizeof sub.part, "%s", path);
    sub.rels = part_rels(&sub, path);
    Node *loaded = root_override ? NULL : xml(&sub, path);
    Node *root = root_override ? root_override : loaded;
    bool ok = root && (!root_name || is_w(root, root_name)) &&
              blocks(&sub, root, kind, false);
    w->page = sub.page;
    w->page_break = sub.page_break;
    w->extracted = sub.extracted;
    tree_free(sub.rels);
    tree_free(loaded);
    return ok;
}

static bool word_subpart_into(Word *w, const char *path, const char *root_name,
                              Kind kind, unsigned role, bool hidden,
                              Block *section)
{
    Block *box = child_add(w->doc, section, kind);
    if (!box)
        return false;
    box->role = role;
    box->hidden = hidden;
    Word sub = *w;
    snprintf(sub.part, sizeof sub.part, "%s", path);
    sub.rels = part_rels(&sub, path);
    Node *root = xml(&sub, path);
    sub.parent = box;
    sub.section = NULL;
    bool ok = root && is_w(root, root_name) &&
              blocks(&sub, root, PARAGRAPH, false);
    w->page = sub.page;
    w->page_break = sub.page_break;
    w->extracted = sub.extracted;
    tree_free(sub.rels);
    tree_free(root);
    return ok;
}

typedef struct {
    char path[512];
    bool have;
} SecPart;

/* Resolve one header/footer kind for a section: each role starts from the
   previous section's part (linked-to-previous inheritance) and is replaced
   by this section's own reference of that role when it has one. */
static void resolve_secparts(Word *w, Node *sectPr, const char *elem,
                             const char *rel_type, SecPart cur[3],
                             const SecPart prev[3])
{
    for (unsigned role = 0; role < 3; ++role)
        cur[role] = prev[role];
    if (!sectPr)
        return;
    for (Node *n = sectPr->child; n; n = n->next) {
        if (!is_w(n, elem))
            continue;
        const char *type = w_attr(n, "type");
        unsigned role = !type || !strcmp(type, "default")
                        ? SECTION_ROLE_DEFAULT
                        : !strcmp(type, "first") ? SECTION_ROLE_FIRST
                        : !strcmp(type, "even") ? SECTION_ROLE_EVEN : 3;
        if (role > 2)
            continue;
        char path[512];
        Node *r = rel(w->rels, r_attr(n, "id"), rel_type);
        if (r && part_path(path, w->part, r)) {
            snprintf(cur[role].path, sizeof cur[role].path, "%s", path);
            cur[role].have = true;
        }
    }
}

static bool load_secparts(Word *w, Block *section, const SecPart parts[3],
                          const char *root_name, Kind kind, bool title_page)
{
    unsigned visible = title_page && parts[SECTION_ROLE_FIRST].have
                       ? SECTION_ROLE_FIRST : SECTION_ROLE_DEFAULT;
    for (unsigned role = 0; role < 3; ++role) {
        if (!parts[role].have)
            continue;
        if (!word_subpart_into(w, parts[role].path, root_name, kind, role,
                               role != visible, section))
            return false;
    }
    return true;
}

static bool body_child(Word *w, Node *n, bool preserve)
{
    if (is_w(n, "p"))
        return paragraph(w, n, PARAGRAPH, preserve);
    if (is_w(n, "tbl"))
        return table_blocks(w, n, PARAGRAPH, preserve);
    if (is_w(n, "sdt") || is_w(n, "sdtContent") || is_w(n, "ins") ||
        is_w(n, "moveTo"))
        return blocks(w, n, PARAGRAPH, preserve);
    if (is_w(n, "del") || is_w(n, "moveFrom") || is_w(n, "sectPr"))
        return true;
    if (is_w(n, "bookmarkStart")) {
        unsigned bm = bookmark_id_for(w, w_attr(n, "name"));
        if (bm)
            w->pending_bookmark = bm;
        return true;
    }
    if (is_w(n, "altChunk"))
        loss(w->doc, "DOCX alternate content skipped");
    return true;
}

/* Emit the body one section at a time. A paragraph's pPr sectPr ends the
   section that paragraph belongs to; a body-level sectPr ends the last.
   Headers are loaded before the section's content and footers after it,
   so both sit inside their SECTION in logical order. */
static bool word_body(Word *w, Node *body, bool preserve)
{
    Node **kids = NULL;
    size_t len = 0, cap = 0;
    for (Node *n = body->child; n; n = n->next) {
        if (!grow((void **)&kids, &cap, len + 1, sizeof(*kids))) {
            free(kids);
            return false;
        }
        kids[len++] = n;
    }
    bool bp = space_preserved(body, preserve);
    SecPart prev_hdr[3], prev_ftr[3];
    memset(prev_hdr, 0, sizeof prev_hdr);
    memset(prev_ftr, 0, sizeof prev_ftr);
    bool ok = true;
    size_t lo = 0;
    while (ok && lo < len) {
        Node *sectPr = NULL;
        size_t hi = lo, next = len;
        for (size_t i = lo; i < len; ++i) {
            hi = i + 1;
            next = i + 1;
            if (is_w(kids[i], "sectPr")) {
                sectPr = kids[i];
                hi = i;
                break;
            }
            Node *sp = is_w(kids[i], "p")
                       ? w_child(w_child(kids[i], "pPr"), "sectPr") : NULL;
            if (sp) {
                sectPr = sp;
                break;
            }
        }
        SecPart hdr[3], ftr[3];
        resolve_secparts(w, sectPr, "headerReference", "header", hdr, prev_hdr);
        resolve_secparts(w, sectPr, "footerReference", "footer", ftr, prev_ftr);
        if (w->page_break && w->page && w->page->len) {
            double width = w->page->width, height = w->page->height;
            w->page = page_add(w->doc, width, height, false);
            w->page_break = false;
            if (!w->page)
                ok = false;
        }
        Block *section = ok ? block_add(w->doc, w->page, SECTION) : NULL;
        if (!section) {
            ok = false;
            break;
        }
        unsigned section_id = section->id;
        Node *tp = sectPr ? w_child(sectPr, "titlePg") : NULL;
        bool title_page = tp && on(tp);
        section->title_page = title_page;
        section->even_headers = w->even_headers;
        w->section = section;
        w->parent = section;
        list_reset(w);
        ok = load_secparts(w, section, hdr, "hdr", HEADER, title_page);
        if (ok) {
            Block *again = origin_block(w, section_id);
            if (again) {
                w->section = again;
                w->parent = again;
            }
        }
        for (size_t i = lo; ok && i < hi; ++i)
            ok = body_child(w, kids[i], bp);
        if (ok && w->section)
            ok = load_secparts(w, w->section, ftr, "ftr", FOOTER, title_page);
        memcpy(prev_hdr, hdr, sizeof hdr);
        memcpy(prev_ftr, ftr, sizeof ftr);
        w->parent = NULL;
        w->section = NULL;
        list_reset(w);
        lo = next;
    }
    free(kids);
    return ok;
}

static void collect_bookmarks(Word *w, Node *n)
{
    for (; n; n = n->next) {
        if (is_w(n, "bookmarkStart"))
            idmap_id(w->bookmarks, w->doc, w_attr(n, "name"));
        collect_bookmarks(w, n->child);
    }
}

static bool word_notes(Word *w, Node *body, const char *ref_elem,
                       const char *rel_type, const char *root_name,
                       const char *item_name)
{
    StrList ids = {0};
    if (!collect_refs(body, ref_elem, false, &ids)) {
        strlist_free(&ids);
        return false;
    }
    if (!ids.len) {
        strlist_free(&ids);
        return true;
    }
    char path[512];
    if (!part_path(path, w->part, rel(w->rels, NULL, rel_type))) {
        strlist_free(&ids);
        return true;
    }
    Node *root = xml(w, path);
    bool ok = true;
    if (root && is_w(root, root_name)) {
        for (Node *n = root->child; ok && n; n = n->next) {
            if (!is_w(n, item_name))
                continue;
            const char *type = w_attr(n, "type");
            if (type && (!strcmp(type, "separator") ||
                         !strcmp(type, "continuationSeparator") ||
                         !strcmp(type, "continuationNotice")))
                continue;
            const char *id = w_attr(n, "id");
            if (id && strlist_has(&ids, id)) {
                char key[80];
                snprintf(key, sizeof key, "%s:%s",
                         !strcmp(item_name, "footnote") ? "fn" : "en", id);
                w->pending_note = idmap_id(w->notes, w->doc, key);
                ok = word_subpart_blocks(w, path, NULL, n, NOTE);
                w->pending_note = 0;
            }
        }
    }
    tree_free(root);
    strlist_free(&ids);
    return ok;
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
        r->link_id=idmap_id(w->links,w->doc,href);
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
            Block *cell=child_add(w->doc,b,CELL);
            if (!cell)
                return false;
            if (!flatten(&cell->text,c->child))
                return false;
            const char *cols=attr(c,"gridSpan");
            long n=cols ? strtol(cols,NULL,10) : 1;
            cell->colspan=n>0 && n<=512 ? (unsigned)n : 1;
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
                b->decorative=true;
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
    unsigned slide = 0;
    for (Node *n=child(main,"sldIdLst")->child;n;n=n->next) {
        if (!is(n,"sldId")) continue;
        /* Slide entries also have an unqualified numeric id. */
        const char *id = r_attr(n, "id");
        char path[512];
        w->slide = ++slide;
        if (!id || !part_path(path,w->part,rel(w->rels,id,NULL)) ||
            !one_slide(w,path,width,height)) {
            char message[96];
            snprintf(message, sizeof message, "cannot read PPTX slide %u", slide);
            return failure(w->doc,message);
        }
    }
    return w->doc->len!=0;
}

bool read_office(Document *d, const Buffer *in, Format required)
{
    Word w = {.doc = d};
    w.links = calloc(1, sizeof *w.links);
    w.notes = calloc(1, sizeof *w.notes);
    w.bookmarks = calloc(1, sizeof *w.bookmarks);
    w.bookmark_seen = calloc(1, sizeof *w.bookmark_seen);
    if (!w.links || !w.notes || !w.bookmarks || !w.bookmark_seen) {
        idmap_free(w.links);
        idmap_free(w.notes);
        idmap_free(w.bookmarks);
        idmap_free(w.bookmark_seen);
        return failure(d, "out of memory");
    }
    if (!mz_zip_reader_init_mem(&w.zip, in->data, in->len, 0)) {
        idmap_free(w.links);
        idmap_free(w.notes);
        idmap_free(w.bookmarks);
        idmap_free(w.bookmark_seen);
        return failure(d, "invalid ZIP container");
    }
    Node *package = xml(&w, "_rels/.rels");
    Node *main = NULL;
    bool ok = part_path(w.part, "", rel(package, NULL, "officeDocument")) &&
              (main = xml(&w, w.part));
    if (!ok)
        goto done;
    bool slides = is_ns(main, ns_pml, "presentation") &&
                  child_ns(main, ns_pml, "sldIdLst");
    bool word = is_w(main, "document") && w_child(main, "body");
    if ((!slides && !word) ||
        (required != UNKNOWN && required != (slides ? PPTX : DOCX))) {
        ok = failure(d, "Office package does not match a supported input type");
        goto done;
    }
    w.rels = part_rels(&w, w.part);
    if (slides) {
        ok = presentation(&w, main);
        goto done;
    }
    w.styles = related(&w, "styles");
    w.numbering = related(&w, "numbering");
    w.settings = related(&w, "settings");
    Node *eo = w.settings ? w_child(w.settings, "evenAndOddHeaders") : NULL;
    w.even_headers = eo && on(eo);
    if (!parse_numbering(&w))
        goto done;
    Node *body = w_child(main, "body");
    Node *paper = w_child(w_child(body, "sectPr"), "pgSz");
    const char *width = w_attr(paper, "w"), *height = w_attr(paper, "h");
    double x = width ? strtol(width, NULL, 10) / 20.0 : 612;
    double y = height ? strtol(height, NULL, 10) / 20.0 : 792;
    if (x < 72 || x > 14400) x = 612;
    if (y < 72 || y > 14400) y = 792;
    w.page = page_add(d, x, y, false);
    bool root_preserve = space_preserved(main, false);
    collect_bookmarks(&w, main);
    ok = w.page && word_body(&w, body, root_preserve);
    w.parent = NULL;
    w.section = NULL;
    list_reset(&w);
    ok = ok &&
         word_notes(&w, body, "footnoteReference", "footnotes", "footnotes", "footnote") &&
         word_notes(&w, body, "endnoteReference", "endnotes", "endnotes", "endnote");
done:
    list_reset(&w);
    numbering_free(&w);
    idmap_free(w.links);
    idmap_free(w.notes);
    idmap_free(w.bookmarks);
    idmap_free(w.bookmark_seen);
    tree_free(package);
    tree_free(main);
    tree_free(w.rels);
    tree_free(w.styles);
    tree_free(w.numbering);
    tree_free(w.settings);
    mz_zip_reader_end(&w.zip);
    return (ok && !d->fatal) || failure(d, "cannot read Office Open XML package");
}

#include "glot.h"

#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <miniz.h>

typedef struct { const unsigned char *p; size_t n; } Bytes;
typedef struct { Bytes s; size_t i; } Lexer;
typedef struct { size_t offset; unsigned member; unsigned char type; } Xref;
typedef struct {
    Bytes value, data;
} Object;
typedef struct {
    Bytes in;
    Xref *xref;
    size_t cap, expanded, tree_visits;
    Buffer *object_streams;
    size_t stream_cap;
    Document *doc;
} Reader;

static bool ws(unsigned c)
{
    return c == 0 || c == 9 || c == 10 || c == 12 || c == 13 || c == 32;
}

static bool delimiter(unsigned c)
{
    return ws(c) || (c && strchr("()<>[]{}/%", (int)c));
}

static void skip(Lexer *l)
{
    while (l->i < l->s.n) {
        unsigned c = l->s.p[l->i];
        if (ws(c))
            ++l->i;
        else if (c == '%') {
            while (l->i < l->s.n && l->s.p[l->i] != '\r' && l->s.p[l->i] != '\n')
                ++l->i;
        } else
            break;
    }
}

static bool eq(Bytes b, const char *s)
{
    return strlen(s) == b.n && (!b.n || !memcmp(b.p, s, b.n));
}

static Bytes token(Lexer *l)
{
    skip(l);
    if (l->i == l->s.n)
        return (Bytes){0};
    size_t start = l->i++;
    unsigned c = l->s.p[start];
    if (c == '(') {
        unsigned depth = 1;
        while (l->i < l->s.n && depth) {
            unsigned next = l->s.p[l->i++];
            if (next == '(') ++depth;
            else if (next == ')') --depth;
            else if (next == '\\' && l->i < l->s.n) ++l->i;
        }
        if (depth) return (Bytes){0};
    } else if (c == '<' || c == '>') {
        if (l->i < l->s.n && l->s.p[l->i] == c)
            ++l->i;
        else if (c == '<') {
            while (l->i < l->s.n && l->s.p[l->i] != '>')
                ++l->i;
            if (l->i == l->s.n)
                return (Bytes){0};
            ++l->i;
        }
    } else if (c == '/' || !delimiter(c)) {
        while (l->i < l->s.n && !delimiter(l->s.p[l->i]))
            ++l->i;
    }
    return (Bytes){l->s.p + start, l->i - start};
}

static bool uint_value(Bytes b, size_t *value)
{
    if (!b.n || b.n > 19)
        return false;
    size_t n = 0;
    for (size_t i = 0; i < b.n; ++i) {
        unsigned c = b.p[i] - (unsigned)'0';
        if (c > 9 || n > (SIZE_MAX - c) / 10)
            return false;
        n = n * 10 + c;
    }
    *value = n;
    return true;
}

static bool real_value(Bytes b, double *out)
{
    if (!b.n || b.n >= 48)
        return false;
    double n = 0, place = 0;
    size_t i = 0;
    bool negative = b.p[0] == '-';
    if (negative || b.p[0] == '+') ++i;
    bool digit = false;
    for (; i < b.n; ++i) {
        unsigned c = b.p[i];
        if (c == '.' && place == 0) {
            place = 1;
            continue;
        }
        if (c < '0' || c > '9')
            return false;
        digit = true;
        if (place) {
            place *= 0.1;
            n += (c - '0') * place;
        } else {
            n = n * 10 + c - '0';
            if (n > 1e12)
                return false;
        }
    }
    *out = negative ? -n : n;
    return digit;
}

static double number(Bytes b, double fallback)
{
    double result;
    return real_value(b, &result) ? result : fallback;
}

static Bytes value(Lexer *l, unsigned depth)
{
    Bytes t = token(l);
    if (!t.n || depth > 96 || eq(t, ">>") || eq(t, "]"))
        return (Bytes){0};
    if (eq(t, "<<") || eq(t, "[")) {
        const char *end = eq(t, "<<") ? ">>" : "]";
        for (;;) {
            Lexer look = *l;
            Bytes part = token(&look);
            if (eq(part, end)) {
                *l = look;
                t.n = (size_t)((l->s.p + l->i) - t.p);
                return t;
            }
            if (!part.n || !value(l, depth + 1).n)
                return (Bytes){0};
        }
    }
    size_t a, b;
    if (uint_value(t, &a)) {
        Lexer look = *l;
        if (uint_value(token(&look), &b) && eq(token(&look), "R")) {
            *l = look;
            t.n = (size_t)((l->s.p + l->i) - t.p);
        }
    }
    return t;
}

static Bytes key(Bytes dict, const char *name)
{
    Lexer l = {.s = dict};
    if (!eq(token(&l), "<<"))
        return (Bytes){0};
    for (;;) {
        Bytes k = token(&l);
        if (!k.n || k.p[0] != '/')
            return (Bytes){0};
        Bytes v = value(&l, 0);
        if (!v.n || eq(k, name))
            return v;
    }
}

static size_t integer(Bytes b, size_t fallback)
{
    size_t x;
    return uint_value(b, &x) ? x : fallback;
}

static size_t reference(Bytes b)
{
    Lexer l = {.s = b};
    size_t id = integer(token(&l), 0);
    return integer(token(&l), SIZE_MAX) != SIZE_MAX && eq(token(&l), "R") ? id : 0;
}

static Object object(Reader *r, size_t id, unsigned depth);

static Object at_offset(Reader *r, size_t offset, size_t expected, unsigned depth)
{
    Object empty = {0};
    if (offset >= r->in.n || depth > 32)
        return empty;
    Lexer l = {.s = r->in, .i = offset};
    size_t id = integer(token(&l), 0);
    if (!id || (expected && id != expected) ||
        integer(token(&l), SIZE_MAX) == SIZE_MAX || !eq(token(&l), "obj"))
        return empty;
    Object o = {.value = value(&l, 0)};
    if (!o.value.n)
        return empty;
    Bytes next = token(&l);
    if (eq(next, "endobj"))
        return o;
    if (!eq(next, "stream"))
        return empty;
    Bytes spec = key(o.value, "/Length");
    size_t ref = reference(spec);
    size_t length = integer(ref ? object(r, ref, depth + 1).value : spec, SIZE_MAX);
    if (l.i < l.s.n && l.s.p[l.i] == '\r') ++l.i;
    if (l.i < l.s.n && l.s.p[l.i] == '\n') ++l.i;
    if (length > l.s.n - l.i)
        return empty;
    o.data = (Bytes){l.s.p + l.i, length};
    l.i += length;
    if (!eq(token(&l), "endstream") || !eq(token(&l), "endobj"))
        return empty;
    return o;
}

static int hex(unsigned c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

static bool raw_string(Buffer *out, Bytes b)
{
    if (b.n < 2)
        return false;
    if (b.p[0] == '<') {
        int top = -1;
        for (size_t i = 1; i + 1 < b.n; ++i) {
            if (ws(b.p[i])) continue;
            int n = hex(b.p[i]);
            if (n < 0) return false;
            if (top < 0) top = n;
            else {
                unsigned char c = (unsigned char)(top * 16 + n);
                if (!append(out, &c, 1)) return false;
                top = -1;
            }
        }
        if (top >= 0) {
            unsigned char c = (unsigned char)(top * 16);
            return append(out, &c, 1);
        }
        return true;
    }
    if (b.p[0] != '(')
        return false;
    for (size_t i = 1; i + 1 < b.n; ++i) {
        unsigned c = b.p[i];
        if (c == '\\') {
            if (i + 2 >= b.n) return false;
            c = b.p[++i];
            switch (c) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case '\r':
                if (i + 2 < b.n && b.p[i + 1] == '\n') ++i;
                continue;
            case '\n': continue;
            default:
                if (c >= '0' && c <= '7') {
                    c -= '0';
                    for (unsigned j = 0; j < 2 && i + 2 < b.n &&
                         b.p[i + 1] >= '0' && b.p[i + 1] <= '7'; ++j)
                        c = c * 8 + b.p[++i] - '0';
                }
            }
        }
        unsigned char byte = (unsigned char)c;
        if (!append(out, &byte, 1)) return false;
    }
    return true;
}

static unsigned paeth(unsigned a, unsigned b, unsigned c)
{
    int p = (int)a + (int)b - (int)c;
    int x = abs(p - (int)a), y = abs(p - (int)b), z = abs(p - (int)c);
    return x <= y && x <= z ? a : y <= z ? b : c;
}

static bool predictor(Buffer *data, Bytes params)
{
    size_t mode = integer(key(params, "/Predictor"), 1);
    size_t cols = integer(key(params, "/Columns"), 1);
    size_t colors = integer(key(params, "/Colors"), 1);
    size_t bits = integer(key(params, "/BitsPerComponent"), 8);
    if (mode == 1)
        return true;
    if (mode < 10 || mode > 15 || bits != 8 || !cols || !colors ||
        colors > 16 || cols > GLOT_LIMIT / colors)
        return false;
    size_t stride = cols * colors;
    if (data->len % (stride + 1))
        return false;
    size_t out = 0;
    for (size_t pos = 0; pos < data->len;) {
        unsigned type = data->data[pos++];
        if (type > 4)
            return false;
        for (size_t i = 0; i < stride; ++i) {
            unsigned a = i >= colors ? data->data[out - colors] : 0;
            unsigned b = out >= stride ? data->data[out - stride] : 0;
            unsigned c = i >= colors && out >= stride ? data->data[out - stride - colors] : 0;
            unsigned add = type == 1 ? a : type == 2 ? b : type == 3 ? (a + b) / 2 :
                           type == 4 ? paeth(a, b, c) : 0;
            data->data[out++] = (unsigned char)(data->data[pos++] + add);
        }
    }
    data->len = out;
    return true;
}

static bool ascii85(Buffer *out, Bytes s)
{
    uint64_t n = 0;
    unsigned count = 0;
    for (size_t i = 0; i < s.n; ++i) {
        unsigned c = s.p[i];
        if (ws(c)) continue;
        if (c == '~') {
            if (i + 1 == s.n || s.p[i + 1] != '>' || count == 1)
                return false;
            if (!count)
                return true;
            for (unsigned j = count; j < 5; ++j) n = n * 85 + 84;
            unsigned char bytes[] = {n >> 24, n >> 16, n >> 8, n};
            return n <= UINT32_MAX && append(out, bytes, count - 1);
        }
        if (c == 'z' && !count) {
            if (!append(out, "\0\0\0\0", 4)) return false;
            continue;
        }
        if (c < '!' || c > 'u')
            return false;
        n = n * 85 + c - '!';
        if (++count == 5) {
            unsigned char bytes[] = {n >> 24, n >> 16, n >> 8, n};
            if (n > UINT32_MAX || !append(out, bytes, 4)) return false;
            n = count = 0;
        }
    }
    return false;
}

static bool decode(Reader *r, Object o, Buffer *out)
{
    if (!o.data.p)
        return false;
    Bytes filter = key(o.value, "/Filter"), param = key(o.value, "/DecodeParms");
    if (!filter.n)
        return append(out, o.data.p, o.data.n);
    Lexer filters = {.s = filter}, params = {.s = param};
    bool array = filter.p[0] == '[';
    if (array) token(&filters);
    bool parray = param.n && param.p[0] == '[';
    if (parray) token(&params);
    Bytes data = o.data;
    Buffer previous = {0};
    bool ok = false;
    for (unsigned step = 0; step < 8; ++step) {
        Bytes f = token(&filters);
        if (eq(f, "]")) {
            *out = previous;
            return true;
        }
        Bytes p = parray ? value(&params, 0) : param;
        Buffer stage = {0};
        size_t max = GLOT_EXPANDED - r->expanded;
        if (eq(f, "/FlateDecode") || eq(f, "/Fl"))
            ok = decompress(&stage, data.p, data.n, max, true) && predictor(&stage, p);
        else if (eq(f, "/ASCII85Decode") || eq(f, "/A85"))
            ok = ascii85(&stage, data);
        else if (eq(f, "/ASCIIHexDecode") || eq(f, "/AHx")) {
            Buffer string = {0};
            ok = puts_buf(&string, "<") && append(&string, data.p, data.n);
            while (ok && string.len > 1 && ws(string.data[string.len - 1]))
                --string.len;
            ok = ok && string.len > 1 && string.data[string.len - 1] == '>' &&
                 raw_string(&stage, (Bytes){string.data, string.len});
            free(string.data);
        } else
            ok = false;
        free(previous.data);
        if (!ok || stage.len > max) {
            free(stage.data);
            return false;
        }
        previous = stage;
        if (!array) {
            *out = stage;
            r->expanded += stage.len;
            return true;
        }
        r->expanded += stage.len;
        data = (Bytes){stage.data, stage.len};
    }
    free(previous.data);
    return false;
}

static Object object(Reader *r, size_t id, unsigned depth)
{
    if (depth > 32 || id >= r->cap)
        return (Object){0};
    Xref x = r->xref[id];
    if (x.type == 2)
        return at_offset(r, x.offset, id, depth);
    if (x.type != 3 || x.offset == id)
        return (Object){0};
    if (x.offset >= r->stream_cap || r->xref[x.offset].type != 2)
        return (Object){0};
    /* Cache slots are separately zeroed when the index is allocated. */
    Object container = at_offset(r, r->xref[x.offset].offset, x.offset, depth + 1);
    if (!eq(key(container.value, "/Type"), "/ObjStm"))
        return (Object){0};
    Buffer *data = &r->object_streams[x.offset];
    if (!data->data && !decode(r, container, data))
        return (Object){0};
    size_t first = integer(key(container.value, "/First"), SIZE_MAX);
    size_t count = integer(key(container.value, "/N"), 0);
    if (first >= data->len || x.member >= count || count > 100000)
        return (Object){0};
    Lexer head = {.s = {data->data, first}};
    for (unsigned i = 0; i <= x.member; ++i) {
        size_t embedded = integer(token(&head), 0);
        size_t offset = integer(token(&head), SIZE_MAX);
        if (offset >= data->len - first)
            return (Object){0};
        if (i == x.member && embedded == id) {
            Lexer l = {.s = {data->data, data->len}, .i = first + offset};
            return (Object){.value = value(&l, 0)};
        }
    }
    return (Object){0};
}

static bool xput(Reader *r, size_t id, unsigned type, size_t offset, size_t member)
{
    size_t old = r->cap;
    if (id >= 1000000 || member > UINT_MAX ||
        !grow((void **)&r->xref, &r->cap, id + 1, sizeof(Xref)))
        return false;
    if (old < r->cap)
        memset(r->xref + old, 0, (r->cap - old)*sizeof(Xref));
    if (!r->xref[id].type)
        r->xref[id] = (Xref){offset, (unsigned)member, (unsigned char)type};
    return true;
}

static bool xstream(Reader *r, Object o)
{
    Bytes widths = key(o.value, "/W");
    Lexer w = {.s = widths};
    if (!eq(token(&w), "["))
        return false;
    size_t a = integer(token(&w), 9), b = integer(token(&w), 9),
           c = integer(token(&w), 9);
    if (a > 4 || b > sizeof(size_t) || c > sizeof(size_t) || !b)
        return false;
    Bytes index = key(o.value, "/Index");
    Lexer ix = {.s = index};
    if (index.n && !eq(token(&ix), "["))
        return false;
    Buffer data = {0};
    if (!decode(r, o, &data))
        return false;
    size_t pos = 0;
    bool ok = false;
    do {
        Bytes start = index.n ? token(&ix) : (Bytes){0};
        if (eq(start, "]")) break;
        size_t id = index.n ? integer(start, SIZE_MAX) : 0;
        size_t count = integer(index.n ? token(&ix) : key(o.value, "/Size"), SIZE_MAX);
        if (id >= 1000000 || count > 1000000 - id || count > (data.len - pos) / (a+b+c))
            goto done;
        for (size_t i = 0; i < count; ++i) {
            size_t fields[3] = {a ? 0 : 1, 0, 0}, n[] = {a,b,c};
            for (size_t j = 0; j < 3; ++j)
                for (size_t k = 0; k < n[j]; ++k)
                    fields[j] = (fields[j] << 8) | data.data[pos++];
            if (fields[0] > 2 || !xput(r, id+i, (unsigned)fields[0]+1, fields[1], fields[2]))
                goto done;
        }
    } while (index.n);
    ok = pos == data.len;
done:
    free(data.data);
    return ok;
}

static bool xrefs(Reader *r, size_t offset, size_t *root)
{
    for (unsigned chain = 0; chain < 256; ++chain) {
        if (offset >= r->in.n)
            return false;
        Lexer l = {.s = r->in, .i = offset};
        Bytes trailer;
        if (eq(token(&l), "xref")) {
            for (;;) {
                Bytes t = token(&l);
                if (eq(t, "trailer")) break;
                size_t id = integer(t, SIZE_MAX), n = integer(token(&l), SIZE_MAX);
                if (id >= 1000000 || n > 1000000 - id)
                    return false;
                for (size_t i = 0; i < n; ++i) {
                    size_t off = integer(token(&l), SIZE_MAX), gen = integer(token(&l), SIZE_MAX);
                    Bytes type = token(&l);
                    if (off == SIZE_MAX || gen > 65535 || (!eq(type,"n") && !eq(type,"f")) ||
                        !xput(r,id+i,eq(type,"n") ? 2 : 1,off,0))
                        return false;
                }
            }
            trailer = value(&l, 0);
            size_t extra = integer(key(trailer, "/XRefStm"), 0);
            if (extra) {
                Object a = at_offset(r, extra, 0, 0);
                if (!eq(key(a.value, "/Type"), "/XRef") || !xstream(r, a))
                    return false;
            }
        } else {
            Object a = at_offset(r, offset, 0, 0);
            trailer = a.value;
            if (!eq(key(trailer, "/Type"), "/XRef") || !xstream(r, a))
                return false;
        }
        if (key(trailer, "/Encrypt").n)
            return failure(r->doc, "encrypted PDF is unsupported");
        if (!*root)
            *root = reference(key(trailer, "/Root"));
        size_t prev = integer(key(trailer, "/Prev"), 0);
        if (!prev)
            return *root != 0;
        if (prev >= offset)
            return false;
        offset = prev;
    }
    return false;
}

static Bytes resolve(Reader *r, Bytes b)
{
    size_t ref = reference(b);
    return ref ? object(r, ref, 0).value : b;
}

typedef struct { unsigned char len; uint32_t code; Buffer text; } Mapping;
typedef struct {
    Bytes name;
    Mapping *glyphs;
    size_t len, cap;
    double simple_width[256];
    unsigned flags;
    bool composite;
} Face;

typedef struct { double a,b,c,d,e,f; } Matrix;
static const Matrix identity = {1,0,0,1,0,0};
typedef struct {
    Reader *r;
    Page *p;
    Bytes resources;
    Face faces[64];
    size_t faces_len;
    double left, bottom, right, top;
    unsigned rotate;
    bool skipped, ambiguous;
} View;

typedef struct {
    Matrix ctm, text, line;
    Face *face;
    double size, leading, spacing, word, scale, rise;
    unsigned color;
    double rect[4];
    bool pending, hidden;
} State;

static Matrix combine(Matrix a, Matrix b)
{
    return (Matrix){
        a.a*b.a+a.c*b.b, a.b*b.a+a.d*b.b,
        a.a*b.c+a.c*b.d, a.b*b.c+a.d*b.d,
        a.a*b.e+a.c*b.f+a.e, a.b*b.e+a.d*b.f+a.f
    };
}

static double coord(double value)
{
    return value >= -1000000 && value <= 1000000 ? value : 0;
}

static void point(const View *v, Matrix m, double u, double w, double *x, double *y)
{
    double a = m.a*u + m.c*w + m.e;
    double b = m.b*u + m.d*w + m.f;
    if (v->rotate == 90) { *x = b - v->bottom; *y = a - v->left; }
    else if (v->rotate == 180) { *x = v->right - a; *y = b - v->bottom; }
    else if (v->rotate == 270) { *x = v->top - b; *y = v->right - a; }
    else { *x = a - v->left; *y = v->top - b; }
    *x = coord(*x);
    *y = coord(*y);
}

static double absolute(double v) { return v < 0 ? -v : v; }

static bool codepoint(Bytes b, uint32_t *code, unsigned *len)
{
    if (b.n < 4 || b.n > 10 || b.p[0] != '<' ||
        (b.n % 2) || b.p[b.n - 1] != '>')
        return false;
    *code = 0;
    *len = (unsigned)(b.n - 2)/2;
    for (size_t i = 1; i + 1 < b.n; ++i) {
        int digit = hex(b.p[i]);
        if (digit < 0)
            return false;
        *code = *code * 16 + (unsigned)digit;
    }
    return true;
}

static bool mapping(Face *face, uint32_t code, unsigned len, Buffer *raw)
{
    if (face->len == 100000 || !grow((void **)&face->glyphs, &face->cap,
                                    face->len+1, sizeof(Mapping)))
        return false;
    Mapping *m = &face->glyphs[face->len++];
    *m = (Mapping){.len = (unsigned char)len, .code = code};
    return utf16(&m->text, raw->data, raw->len, false);
}

static int map_order(const void *a, const void *b)
{
    const Mapping *x = a, *y = b;
    if (x->len != y->len)
        return (int)x->len - (int)y->len;
    return x->code < y->code ? -1 : x->code > y->code;
}

static bool cmap(Face *face, const Buffer *data)
{
    Lexer l = {.s = {data->data, data->len}};
    for (Bytes t; (t = token(&l)).n;) {
        const char *end;
        bool range = eq(t, "beginbfrange");
        if (range) end = "endbfrange";
        else if (eq(t, "beginbfchar")) end = "endbfchar";
        else continue;
        for (;;) {
            Bytes first = token(&l);
            if (eq(first, end))
                break;
            uint32_t low, high;
            unsigned len, other;
            if (!codepoint(first, &low, &len))
                return false;
            high = low;
            if (range && (!codepoint(token(&l), &high, &other) || len != other ||
                          high < low || high-low > 100000))
                return false;
            Bytes dest = token(&l);
            bool list = eq(dest, "[");
            Buffer raw = {0};
            bool ok = list || raw_string(&raw, dest);
            for (uint32_t c = low; ok; ++c) {
                if (list) {
                    raw.len = 0;
                    ok = raw_string(&raw, token(&l));
                }
                ok = ok && mapping(face, c, len, &raw);
                if (c == high)
                    break;
                if (!list)
                    for (size_t i = raw.len; i && !++raw.data[i-1]; --i) {}
            }
            free(raw.data);
            if (!ok || (list && !eq(token(&l), "]")))
                return false;
        }
    }
    if (face->len)
        qsort(face->glyphs, face->len, sizeof(Mapping), map_order);
    return true;
}

static void free_face(Face *f)
{
    for (size_t i = 0; i < f->len; ++i)
        free(f->glyphs[i].text.data);
    free(f->glyphs);
    f->glyphs = NULL;
    f->len = f->cap = 0;
}

static bool contains(Bytes b, const char *needle)
{
    size_t n = strlen(needle);
    for (size_t i = 0; i + n <= b.n; ++i)
        if (!memcmp(b.p+i, needle, n))
            return true;
    return false;
}

static Face *face(View *v, Bytes name)
{
    for (size_t i = 0; i < v->faces_len; ++i)
        if (name.n == v->faces[i].name.n && !memcmp(name.p, v->faces[i].name.p, name.n))
            return &v->faces[i];
    if (!name.n || name.n > 255 || v->faces_len == 64)
        return NULL;
    Face *result = &v->faces[v->faces_len++];
    *result = (Face){.name = name};
    char keyname[256];
    memcpy(keyname, name.p, name.n);
    keyname[name.n] = 0;
    Bytes fonts = resolve(v->r, key(v->resources, "/Font"));
    Bytes dict = resolve(v->r, key(fonts, keyname));
    Bytes base = key(dict, "/BaseFont");
    if (contains(base, "Bold")) result->flags |= BOLD;
    if (contains(base, "Italic") || contains(base, "Oblique")) result->flags |= ITALIC;
    result->composite = eq(key(dict, "/Subtype"), "/Type0");
    Lexer widths = {.s = resolve(v->r, key(dict, "/Widths"))};
    size_t first = integer(key(dict, "/FirstChar"), 0);
    if (eq(token(&widths), "["))
        for (size_t i = first; i < 256; ++i) {
            Bytes t = token(&widths);
            if (!t.n || eq(t, "]"))
                break;
            result->simple_width[i] = number(t, 0);
        }
    Object unicode = object(v->r, reference(key(dict, "/ToUnicode")), 0);
    if (unicode.data.p) {
        Buffer data = {0};
        bool ok = decode(v->r, unicode, &data) && cmap(result, &data);
        free(data.data);
        if (!ok) {
            free_face(result);
            v->ambiguous = true;
        }
    }
    return result;
}

static bool show(View *v, State *s, Buffer *text, Bytes part, double *advance)
{
    Buffer raw = {0};
    if (!raw_string(&raw, part)) {
        free(raw.data);
        return false;
    }
    bool ok = true;
    for (size_t i = 0; ok && i < raw.len;) {
        unsigned c = raw.data[i], len = 1;
        Face *f = s->face;
        Mapping *found = NULL;
        if (f && f->len) {
            uint32_t index = 0;
            for (unsigned n = 1; n <= 4 && n <= raw.len - i; ++n) {
                index = index*256+raw.data[i+n-1];
                Mapping keymap = {.len = (unsigned char)n, .code = index};
                found = bsearch(&keymap, f->glyphs, f->len, sizeof(Mapping), map_order);
                if (found) { len = n; break; }
            }
        }
        if (found)
            ok = append(text, found->text.data, found->text.len);
        else if (f && f->composite) {
            v->ambiguous = true;
            len = raw.len - i >= 2 ? 2 : 1;
            ok = scalar(text, 0xfffd);
        } else
            ok = latin(text, raw.data + i, 1);
        double width = f && f->simple_width[c] > 0 ? f->simple_width[c] : c == 32 ? 280 : 500;
        *advance += (width*s->size/1000 + s->spacing + (c == 32 ? s->word : 0))*s->scale;
        i += len;
    }
    free(raw.data);
    return ok;
}

static bool shown(View *v, State *s, Bytes arg)
{
    Buffer b = {0};
    bool ok = true;
    double advance = 0;
    if (arg.n && arg.p[0] == '[') {
        Lexer l = {.s = arg};
        token(&l);
        for (Bytes t; (t = token(&l)).n && !eq(t, "]");) {
            double offset;
            if (real_value(t, &offset)) {
                if (offset < -160 && b.len && b.data[b.len-1] != ' ')
                    ok = puts_buf(&b, " ");
                advance -= offset * s->size * s->scale / 1000;
            } else
                ok = show(v, s, &b, t, &advance);
            if (!ok) break;
        }
    } else
        ok = show(v, s, &b, arg, &advance);
    Matrix m = combine(s->ctm, s->text);
    s->text = combine(s->text, (Matrix){1,0,0,1,advance,0});
    if (!ok || !b.len) {
        free(b.data);
        return ok;
    }
    double x, y, after_x, after_y;
    point(v, m, 0, s->rise, &x, &y);
    point(v, m, advance, s->rise, &after_x, &after_y);
    double h = s->size * (absolute(m.d) + absolute(m.c));
    if (!(h > 0 && h < 1000)) h = 12;
    /* Vertical advance (text set sideways) is outside the supported subset.
       On a quarter-turned page ordinary horizontal text advances along y,
       so test the axis across the reading direction instead. */
    if ((v->rotate == 90 || v->rotate == 270) ?
            absolute(after_x-x) > h * .2 : absolute(after_y-y) > h * .2)
        v->skipped = true;
    Block *block = block_add(v->r->doc, v->p, PARAGRAPH);
    if (!block) {
        free(b.data);
        return false;
    }
    block->text = b;
    block->x = x;
    block->y = y - h * .81;
    block->size = h;
    block->w = absolute(after_x-x);
    block->positioned = block->has_color = true;
    block->style = s->face ? s->face->flags : 0;
    block->color = s->color;
    block->hidden = s->hidden;
    return true;
}

static unsigned channel(double value)
{
    return value <= 0 ? 0 : value >= 1 ? 255 : (unsigned)(value*255+.5);
}

static bool box(View *v, Matrix m, Block *b, double x, double y, double w, double h)
{
    double a, c, q, z;
    point(v, m, x, y, &a, &c);
    point(v, m, x+w, y+h, &q, &z);
    b->x = a < q ? a : q;
    b->y = c < z ? c : z;
    b->w = absolute(a-q);
    b->h = absolute(c-z);
    b->positioned = true;
    return b->w > 0 && b->h > 0;
}

static bool execute(View *v, State *state, Bytes data, unsigned depth);

static bool xobject(View *v, State *state, Bytes name, unsigned depth)
{
    if (!name.n || name.n >= 256 || name.p[0] != '/')
        return false;
    char k[256];
    memcpy(k, name.p, name.n);
    k[name.n] = 0;
    Bytes dict = resolve(v->r, key(v->resources, "/XObject"));
    Object o = object(v->r, reference(key(dict,k)), 0);
    Bytes subtype = key(o.value, "/Subtype");
    if (eq(subtype, "/Form") && depth < 16) {
        Buffer buffer = {0};
        if (!decode(v->r, o, &buffer)) {
            free(buffer.data);
            v->skipped = true;
            return true;
        }
        State scoped = *state;
        Bytes old = v->resources;
        Bytes next = resolve(v->r, key(o.value, "/Resources"));
        size_t old_faces = v->faces_len;
        if (next.n) v->resources = next;
        if (next.n) v->faces_len = 0;
        /* Each form resource scope has its own face table. */
        Face saved[64];
        if (next.n) memcpy(saved, v->faces, old_faces * sizeof(Face));
        Bytes trans = key(o.value, "/Matrix");
        Lexer l = {.s = trans};
        if (eq(token(&l), "[")) {
            double a[6];
            for (size_t i = 0; i < 6; ++i)
                a[i] = number(token(&l), i == 0 || i == 3 ? 1 : 0);
            scoped.ctm = combine(scoped.ctm, (Matrix){a[0],a[1],a[2],a[3],a[4],a[5]});
        }
        bool ok = execute(v, &scoped, (Bytes){buffer.data,buffer.len}, depth+1);
        if (next.n) {
            for (size_t i = 0; i < v->faces_len; ++i)
                free_face(&v->faces[i]);
            memcpy(v->faces, saved, old_faces * sizeof(Face));
            v->faces_len = old_faces;
        }
        v->resources = old;
        free(buffer.data);
        return ok;
    }
    if (!eq(subtype, "/Image") || !o.data.p) {
        v->skipped = true;
        return true;
    }
    Buffer image = {0};
    Bytes filter = key(o.value,"/Filter");
    const char *mime = NULL;
    if (eq(filter,"/DCTDecode") && o.data.n >= 3 &&
        !memcmp(o.data.p,"\377\330\377",3)) {
        if (!append(&image,o.data.p,o.data.n)) return false;
        mime = "image/jpeg";
    } else {
        size_t w = integer(key(o.value,"/Width"),0), h = integer(key(o.value,"/Height"),0);
        Bytes color = key(o.value,"/ColorSpace");
        size_t channels = eq(color,"/DeviceGray") ? 1 : eq(color,"/DeviceRGB") ? 3 : 0;
        if (w && h && w <= 32768 && h <= 32768 && w*h <= 32*1024*1024 && channels &&
            integer(key(o.value,"/BitsPerComponent"),0) == 8) {
            Buffer pixels = {0};
            if (decode(v->r,o,&pixels) && pixels.len == w*h*channels) {
                size_t size = 0;
                void *png = tdefl_write_image_to_png_file_in_memory(pixels.data,(int)w,(int)h,
                                                                  (int)channels,&size);
                if (png && append(&image,png,size))
                    mime = "image/png";
                mz_free(png);
            }
            free(pixels.data);
        }
    }
    if (!mime) {
        free(image.data);
        v->skipped = true;
        return true;
    }
    if (key(o.value,"/SMask").n || key(o.value,"/Mask").n) v->skipped = true;
    Block b = {.kind=PICTURE,.mime=mime,.image=image};
    if (!box(v,state->ctm,&b,0,0,1,1)) {
        free(image.data);
        return true;
    }
    Block *dest = block_add(v->r->doc,v->p,PICTURE);
    if (!dest) {
        free(image.data);
        return false;
    }
    *dest = b;
    return true;
}

static bool execute(View *v, State *s, Bytes data, unsigned depth)
{
    Lexer l = {.s=data};
    Bytes args[12] = {{0}};
    size_t n = 0, saved = 0;
    State stack[64];
    for (Bytes op; (op = value(&l,0)).n;) {
        unsigned c = op.p[0];
        if (c == '/' || c == '(' || c == '<' || c == '[' ||
            c == '-' || c == '+' || c == '.' || (c >= '0' && c <= '9') ||
            eq(op,"true") || eq(op,"false") || eq(op,"null")) {
            if (n < 12) args[n++] = op;
            continue;
        }
        double a[6] = {0};
        for (size_t i = 0; i < n && i < 6; ++i) a[i] = number(args[i],0);
        if (eq(op,"q") && saved < 64) stack[saved++] = *s;
        else if (eq(op,"Q") && saved) *s = stack[--saved];
        else if (eq(op,"cm") && n == 6)
            s->ctm = combine(s->ctm,(Matrix){a[0],a[1],a[2],a[3],a[4],a[5]});
        else if (eq(op,"BT")) s->text = s->line = identity;
        else if (eq(op,"Tf") && n == 2) { s->face=face(v,args[0]); s->size=absolute(a[1]); }
        else if (eq(op,"TL") && n == 1) s->leading=a[0];
        else if (eq(op,"Tc") && n == 1) s->spacing=a[0];
        else if (eq(op,"Tw") && n == 1) s->word=a[0];
        else if (eq(op,"Tz") && n == 1) s->scale=a[0]/100;
        else if (eq(op,"Ts") && n == 1) s->rise=a[0];
        else if (eq(op,"Tr") && n == 1) s->hidden = a[0] == 3;
        else if (eq(op,"Tm") && n == 6)
            s->text=s->line=(Matrix){a[0],a[1],a[2],a[3],a[4],a[5]};
        else if ((eq(op,"Td") || eq(op,"TD")) && n == 2) {
            if (eq(op,"TD")) s->leading=-a[1];
            s->text=s->line=combine(s->line,(Matrix){1,0,0,1,a[0],a[1]});
        } else if (eq(op,"T*") || eq(op,"'") || eq(op,"\"")) {
            s->text=s->line=combine(s->line,(Matrix){1,0,0,1,0,-s->leading});
            if (eq(op,"\"") && n == 3) { s->word=a[0]; s->spacing=a[1]; }
            if (n && !shown(v,s,args[n-1])) return false;
        } else if ((eq(op,"Tj") || eq(op,"TJ")) && n == 1) {
            if (!shown(v,s,args[0])) return false;
        } else if (eq(op,"rg") && n == 3)
            s->color=(channel(a[0])<<16) | (channel(a[1])<<8) | channel(a[2]);
        else if (eq(op,"g") && n == 1) s->color=channel(a[0])*0x010101;
        else if (eq(op,"re") && n == 4) {
            memcpy(s->rect,a,4*sizeof(double));
            s->pending=true;
        } else if (eq(op,"f") || eq(op,"f*") || eq(op,"F")) {
            if (s->pending) {
                Block *b=block_add(v->r->doc,v->p,RECT);
                if (!b) return false;
                box(v,s->ctm,b,s->rect[0],s->rect[1],s->rect[2],s->rect[3]);
                b->has_color=true; b->color=s->color;
                b->decorative=true;
            } else v->skipped=true;
            s->pending=false;
        } else if (eq(op,"n")) s->pending=false;
        else if (eq(op,"Do") && n == 1) {
            if (!xobject(v,s,args[0],depth)) return false;
        } else if (eq(op,"BI")) {
            v->skipped=true;
            /* Inline binary images may contain the marker. Skip to the first
               whitespace-delimited candidate, then continue at a token. */
            while (l.i+3 < l.s.n) {
                if (ws(l.s.p[l.i]) && l.s.p[l.i+1]=='E' &&
                    l.s.p[l.i+2]=='I' && ws(l.s.p[l.i+3])) {
                    l.i+=3;
                    break;
                }
                ++l.i;
            }
        } else if (eq(op,"S") || eq(op,"s") || eq(op,"sh") || eq(op,"k") ||
                   eq(op,"B") || eq(op,"B*")) {
            s->pending=false;
            v->skipped=true;
        }
        n=0;
    }
    return true;
}

static bool array4(Reader *r, Bytes array, double values[4])
{
    Lexer l = {.s = resolve(r,array)};
    if (!eq(token(&l),"["))
        return false;
    for (size_t i = 0; i < 4; ++i)
        if (!real_value(resolve(r,value(&l,0)), &values[i]))
            return false;
    return true;
}

typedef struct { Bytes resources, media, crop; unsigned rotate; } Inheritance;

static bool contents(View *v, State *s, Bytes element, unsigned depth)
{
    if (depth == 8) return false;
    Object o = object(v->r,reference(element),0);
    if (o.data.p) {
        Buffer b = {0};
        bool ok = decode(v->r,o,&b);
        if (!ok) {
            v->skipped=true;
            free(b.data);
            return true;
        }
        ok=execute(v,s,(Bytes){b.data,b.len},0);
        free(b.data);
        return ok;
    }
    if (o.value.n) element=o.value;
    Lexer l={.s=element};
    if (!eq(token(&l),"["))
        return eq(element,"null") || !element.n;
    for (;;) {
        Lexer check=l;
        if (eq(token(&check),"]")) return true;
        Bytes next=value(&l,0);
        if (!next.n || !contents(v,s,next,depth+1)) return false;
    }
}

static bool page_tree(Reader *r, size_t id, Inheritance base, unsigned depth)
{
    if (!id || depth > 64)
        return false;
    /* A page tree visits each node once, so total visits stay within the
       xref size. Branching cycles otherwise revisit nodes exponentially
       until the page cap stops them. */
    if (++r->tree_visits > 2 * r->cap + 16)
        return failure(r->doc, "malformed PDF page tree");
    Object o=object(r,id,0);
    Bytes type=key(o.value,"/Type");
    Bytes res=resolve(r,key(o.value,"/Resources"));
    Bytes media=key(o.value,"/MediaBox"), crop=key(o.value,"/CropBox"),
          rotate=resolve(r,key(o.value,"/Rotate"));
    if (res.n) base.resources=res;
    if (media.n) base.media=media;
    if (crop.n) base.crop=crop;
    if (rotate.n) {
        double a=number(rotate,0);
        base.rotate=absolute(a)>360000 ? 0 : (unsigned)(((int)a%360+360)%360);
    }
    if (eq(type,"/Pages")) {
        Lexer l={.s=resolve(r,key(o.value,"/Kids"))};
        if (!eq(token(&l),"[")) return false;
        for (;;) {
            Lexer check=l;
            if (eq(token(&check),"]")) return true;
            if (!page_tree(r,reference(value(&l,0)),base,depth+1)) return false;
        }
    }
    if (!eq(type,"/Page"))
        return false;
    double boxvalues[4];
    if (!array4(r,base.crop.n ? base.crop : base.media,boxvalues))
        return false;
    double w=boxvalues[2]-boxvalues[0], h=boxvalues[3]-boxvalues[1];
    if (w<=0 || h<=0 || w>14400 || h>14400)
        return false;
    bool swapped=base.rotate==90 || base.rotate==270;
    Page *p=page_add(r->doc,swapped?h:w,swapped?w:h,true);
    if (!p) return false;
    p->geometric = true;
    View view={.r=r,.p=p,.resources=base.resources,.left=boxvalues[0],
               .bottom=boxvalues[1],.right=boxvalues[2],.top=boxvalues[3],
               .rotate=base.rotate};
    State state={.ctm=identity,.text=identity,.line=identity,.size=12,.scale=1};
    bool ok=contents(&view,&state,key(o.value,"/Contents"),0);
    for (size_t i=0;i<view.faces_len;++i)
        free_face(&view.faces[i]);
    if (view.skipped) loss(r->doc,"PDF page contains graphics or filters outside the supported subset");
    if (view.ambiguous) loss(r->doc,"PDF font could not be mapped completely to Unicode");
    return ok;
}

static size_t backwards(Bytes bytes,const char *literal,size_t max)
{
    size_t n=strlen(literal);
    if (bytes.n < n) return SIZE_MAX;
    size_t start=bytes.n-n;
    for (size_t i=start;;--i) {
        if (!memcmp(bytes.p+i,literal,n)) return i;
        if (!i || start-i>=max) return SIZE_MAX;
    }
}

bool read_pdf(Document *d,const Buffer *in,bool copy_only)
{
    Reader r={.in={in->data,in->len},.doc=d};
    size_t end=backwards(r.in,"%%EOF",4096), root=0;
    bool ok=false;
    if (end==SIZE_MAX) goto done;
    size_t at=backwards((Bytes){in->data,end},"startxref",4096);
    if (at==SIZE_MAX) goto done;
    Lexer l={.s=r.in,.i=at+9};
    if (!xrefs(&r,integer(token(&l),SIZE_MAX),&root)) goto done;
    r.stream_cap=r.cap;
    r.object_streams=calloc(r.stream_cap,sizeof(Buffer));
    if (!r.object_streams) goto done;
    Object catalog=object(&r,root,0);
    size_t pages=reference(key(catalog.value,"/Pages"));
    if (!eq(key(catalog.value,"/Type"),"/Catalog") || !pages ||
        !eq(key(object(&r,pages,0).value,"/Type"),"/Pages")) goto done;
    ok=copy_only || (page_tree(&r,pages,(Inheritance){0},0) && d->len);
done:
    if (r.object_streams)
        for (size_t i=0;i<r.stream_cap;++i) free(r.object_streams[i].data);
    free(r.object_streams);
    free(r.xref);
    return ok || failure(d,"malformed or unsupported PDF structure");
}

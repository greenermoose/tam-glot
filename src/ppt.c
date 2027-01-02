#include "glot.h"
#include <stdlib.h>
#include <string.h>

#define END 0xfffffffeu
#define FREE 0xffffffffu

typedef struct { const unsigned char *p; size_t n; } Slice;
typedef struct { Slice body; unsigned kind, version, instance; size_t next; } Record;
typedef struct {
    const Buffer *bytes;
    size_t sector, count, mini_size, cutoff;
    Buffer fat, mini_fat, directory, mini;
} Cfb;

static const unsigned char *sector(const Cfb *c, uint32_t i)
{
    return i < c->count ? c->bytes->data + ((size_t)i + 1) * c->sector : NULL;
}

static bool chain(Buffer *b, const unsigned char *base, size_t count, size_t stride,
                  const Buffer *fat, uint32_t i, size_t size, bool sized)
{
    size_t visited = 0;
    while (i != END && (!sized || b->len < size)) {
        if (i >= count || i >= fat->len / 4 || visited++ >= count)
            return false;
        size_t n = sized && size - b->len < stride ? size - b->len : stride;
        if (!append(b, base + (size_t)i * stride, n))
            return false;
        i = le32(fat->data + (size_t)i * 4);
    }
    return i == END && (!sized || b->len == size);
}

static bool regular(const Cfb *c, Buffer *b, uint32_t i, size_t size, bool sized)
{
    return chain(b, c->bytes->data + c->sector, c->count, c->sector,
                 &c->fat, i, size, sized);
}

static bool cfb_init(Cfb *c, const Buffer *input)
{
    if (input->len < 512)
        return false;
    const unsigned char *h = input->data;
    unsigned major = le16(h + 26), shift = le16(h + 30);
    if (!((major == 3 && shift == 9) || (major == 4 && shift == 12)) ||
        le16(h + 28) != 0xfffe || le16(h + 32) != 6)
        return false;
    c->bytes = input;
    c->sector = (size_t)1 << shift;
    if (input->len % c->sector || input->len < 2 * c->sector)
        return false;
    c->count = input->len / c->sector - 1;
    c->mini_size = 64;
    c->cutoff = le32(h + 56);
    if (c->cutoff != 4096)
        return false;
    uint32_t count = le32(h + 44), dif = le32(h + 68), dif_count = le32(h + 72);
    if (!count || count > c->count || dif_count > c->count)
        return false;
    for (uint32_t i = 0; i < count && i < 109; ++i) {
        const unsigned char *p = sector(c, le32(h + 76 + i * 4));
        if (!p || !append(&c->fat, p, c->sector))
            return false;
    }
    for (uint32_t i = 0; i < dif_count; ++i) {
        const unsigned char *p = sector(c, dif);
        if (!p)
            return false;
        for (size_t j = 0; j + 4 < c->sector && c->fat.len / c->sector < count; j += 4) {
            const unsigned char *data = sector(c, le32(p + j));
            if (!data || !append(&c->fat, data, c->sector))
                return false;
        }
        dif = le32(p + c->sector - 4);
    }
    uint32_t mini_count = le32(h + 64);
    if (c->fat.len / c->sector != count || mini_count > c->count ||
        !regular(c, &c->directory, le32(h + 48), 0, false) ||
        c->directory.len < 128 || c->directory.data[66] != 5)
        return false;
    const unsigned char *root = c->directory.data;
    size_t mini_size = le32(root + 120);
    if (mini_count && (!regular(c, &c->mini_fat, le32(h + 60),
                               (size_t)mini_count * c->sector, true) ||
                       !regular(c, &c->mini, le32(root + 116), mini_size, true)))
        return false;
    return true;
}

static const unsigned char *directory_entry(const Cfb *c, const char *name)
{
    const size_t count = c->directory.len / 128;
    const size_t len = strlen(name);
    for (size_t i = 1; i < count; ++i) {
        const unsigned char *p = c->directory.data + i * 128;
        if (p[66] != 2 || le16(p + 64) != 2 * (len + 1))
            continue;
        size_t j = 0;
        for (; j < len && le16(p + 2 * j) == (unsigned char)name[j]; ++j) {}
        if (j == len)
            return p;
    }
    return NULL;
}

static bool stream(const Cfb *c, Buffer *b, const char *name)
{
    const unsigned char *p = directory_entry(c, name);
    if (!p)
        return false;
    uint32_t size = le32(p + 120), i = le32(p + 116);
    if (size > GLOT_LIMIT || (c->sector == 4096 && le32(p + 124)))
        return false;
    if (size >= c->cutoff)
        return regular(c, b, i, size, true);
    return chain(b, c->mini.data, c->mini.len / c->mini_size, c->mini_size,
                 &c->mini_fat, i, size, true);
}

static bool record(Slice stream, size_t off, Record *r)
{
    if (off > stream.n || stream.n - off < 8)
        return false;
    const unsigned char *p = stream.p + off;
    size_t n = le32(p + 4);
    if (n > stream.n - off - 8)
        return false;
    *r = (Record){{p + 8, n}, le16(p + 2), p[0] & 15u, le16(p) >> 4, off + 8 + n};
    return true;
}

static Record find(Slice stream, unsigned kind)
{
    for (size_t i = 0; i < stream.n;) {
        Record r;
        if (!record(stream, i, &r))
            break;
        if (r.kind == kind)
            return r;
        i = r.next;
    }
    return (Record){0};
}

static bool persists(Slice ppt, uint32_t edit, uint32_t map[1 << 20], uint32_t *doc_id)
{
    for (unsigned step = 0; step < 4096; ++step) {
        Record r, directory;
        if (!record(ppt, edit, &r) || r.kind != 4085 || r.body.n < 28 ||
            !record(ppt, le32(r.body.p + 12), &directory) ||
            (directory.kind != 6002 && directory.kind != 6001))
            return false;
        if (!step) {
            *doc_id = le32(r.body.p + 16);
            if (r.body.n >= 32)
                return false;
        }
        Slice s = directory.body;
        size_t pos = 0;
        while (s.n - pos >= 4) {
            uint32_t index = le32(s.p + pos);
            unsigned first = index & 0xfffff, count = index >> 20;
            pos += 4;
            if (!count || count > (1 << 20) - first || count > (s.n - pos) / 4)
                return false;
            for (unsigned i = 0; i < count; ++i, pos += 4) {
                uint32_t off = le32(s.p + pos);
                if (off >= ppt.n)
                    return false;
                if (map[first + i] == FREE)
                    map[first + i] = off;
            }
        }
        if (pos != s.n)
            return false;
        uint32_t previous = le32(r.body.p + 8);
        if (!previous)
            return *doc_id < (1 << 20);
        if (previous >= edit)
            return false;
        edit = previous;
    }
    return false;
}

static bool add_text(Document *doc, Page *page, Record r, unsigned role,
                     bool positioned, double x, double y, double w, double h)
{
    if (!r.body.n)
        return true;
    Block *b = block_add(doc, page, role == 0 || role == 6 ? HEADING : PARAGRAPH);
    if (!b)
        return false;
    b->level = 1;
    b->size = b->kind == HEADING ? 24 : 16;
    b->x = x; b->y = y; b->w = w; b->h = h;
    b->positioned = positioned;
    return r.kind == 4000 ? utf16(&b->text, r.body.p, r.body.n, true) :
                            latin(&b->text, r.body.p, r.body.n);
}

typedef struct {
    Document *doc;
    Page *page;
    Slice list, store, pictures;
    bool placed, notes;
    unsigned number;
} Slide;

static bool text_records(Slide *slide, Slice source, bool positioned,
                         double x, double y, double w, double h)
{
    unsigned role = 4;
    for (size_t i = 0; i < source.n;) {
        Record r;
        if (!record(source, i, &r))
            return false;
        if (r.kind == 3999 && r.body.n >= 4)
            role = le32(r.body.p);
        else if (r.kind == 4000 || r.kind == 4008) {
            size_t before = slide->page->len;
            if (!add_text(slide->doc, slide->page, r, role, positioned, x, y, w, h))
                return false;
            if (slide->notes && slide->page->len > before) {
                Block *note = &slide->page->blocks[before];
                note->kind = NOTE;
                note->positioned = false;
            }
            y += 20;
        } else if (r.kind == 3998 && r.body.n >= 4 && positioned) {
            uint32_t which = le32(r.body.p), at = 0;
            Slice s = slide->list;
            for (size_t j = 0; j < s.n;) {
                Record t;
                if (!record(s, j, &t))
                    return false;
                if (t.kind == 3999) {
                    if (at == which) {
                        size_t k = t.next;
                        Record q;
                        while (record(s, k, &q) && q.kind != 3999) {
                            if (q.kind == 4000 || q.kind == 4008) {
                                if (!add_text(slide->doc, slide->page, q,
                                              t.body.n >= 4 ? le32(t.body.p) : 4,
                                              true, x, y, w, h))
                                    return false;
                                slide->placed = true;
                                break;
                            }
                            k = q.next;
                        }
                        break;
                    }
                    ++at;
                }
                j = t.next;
            }
        }
        i = r.next;
    }
    return true;
}

static double coord(const unsigned char *p, size_t stride)
{
    return stride == 2 ? (int16_t)le16(p) / 8.0 : (int32_t)le32(p) / 8.0;
}

static Record deep_find(Slice s, unsigned kind, unsigned depth)
{
    for (size_t i = 0; i < s.n && depth < 32;) {
        Record r;
        if (!record(s,i,&r))
            break;
        if (r.kind == kind)
            return r;
        if (r.version == 15) {
            Record sub = deep_find(r.body,kind,depth+1);
            if (sub.kind)
                return sub;
        }
        i = r.next;
    }
    return (Record){0};
}

static bool picture(Slide *s, Record props, double x, double y, double w, double h)
{
    uint32_t ref = 0;
    for (size_t i = 0; i + 6 <= props.body.n && i / 6 < props.instance; i += 6) {
        const unsigned char *p = props.body.p + i;
        if ((le16(p) & 0x3fff) == 260) {
            ref = le32(p + 2);
            break;
        }
    }
    Record image = {0};
    Slice list = s->store;
    for (size_t i = 0; ref && i < list.n;) {
        Record r;
        if (!record(list,i,&r))
            break;
        if (--ref == 0) {
            image = r;
            if (r.kind == 0xf007 && r.body.n >= 36 &&
                !record(r.body,36 + r.body.p[33],&image)) {
                if (!record(s->pictures,le32(r.body.p + 28),&image))
                    image = (Record){0};
            }
            break;
        }
        i = r.next;
    }
    const char *mime = image.kind == 0xf01e ? "image/png" :
                       (image.kind == 0xf01d || image.kind == 0xf02a) ? "image/jpeg" : NULL;
    size_t start = 0;
    if (mime) {
        bool png = image.kind == 0xf01e;
        const char *signature = png ? "\211PNG\r\n\032\n" : "\377\330\377";
        size_t n = png ? 8 : 3;
        for (size_t i = 17; i <= 33 && i+n <= image.body.n; i+=16)
            if (!memcmp(image.body.p+i,signature,n)) start=i;
    }
    if (!start) {
        char message[128];
        if (s->number)
            snprintf(message, sizeof message,
                     "PPT picture is missing or uses an unsupported format on slide %u",
                     s->number);
        else
            snprintf(message, sizeof message,
                     "PPT picture is missing or uses an unsupported format");
        loss(s->doc,message);
        return true;
    }
    Block *b=block_add(s->doc,s->page,PICTURE);
    if (!b)
        return false;
    b->x=x; b->y=y; b->w=w; b->h=h; b->mime=mime; b->positioned=true;
    return append(&b->image,image.body.p+start,image.body.n-start);
}

static bool drawing(Slide *slide, Slice s, unsigned depth)
{
    if (depth > 64)
        return false;
    for (size_t i = 0; i < s.n;) {
        Record r;
        if (!record(s, i, &r))
            return false;
        if (r.kind == 0xf004) {
            Record anchor = find(r.body, 0xf010), box = find(r.body, 0xf00d);
            Record shape = find(r.body, 0xf00a), props = find(r.body, 0xf00b);
            double x = 24, y = 24 + slide->page->len * 28.0, w = slide->page->width - 48, h = 0;
            if (anchor.body.n == 8 || anchor.body.n == 16) {
                size_t stride = anchor.body.n / 4;
                y = coord(anchor.body.p, stride);
                x = coord(anchor.body.p + stride, stride);
                w = coord(anchor.body.p + 2*stride, stride) - x;
                h = coord(anchor.body.p + 3*stride, stride) - y;
            }
            if (shape.instance == 1 && anchor.body.n >= 8 && props.body.n >= 6) {
                for (size_t j = 0; j + 6 <= props.body.n && j / 6 < props.instance; j += 6) {
                    const unsigned char *p = props.body.p + j;
                    uint32_t rgb = le32(p + 2);
                    if ((le16(p) & 0x3fff) == 385 && !(rgb & 0xff000000u)) {
                        Block *b = block_add(slide->doc, slide->page, RECT);
                        if (!b)
                            return false;
                        b->x = x; b->y = y; b->w = w; b->h = h;
                        b->positioned = b->has_color = true;
                        b->decorative = true;
                        b->color = (rgb & 0xff) << 16 | (rgb & 0xff00) | (rgb >> 16);
                    }
                }
            }
            if (box.kind && !text_records(slide, box.body, true, x, y, w, h))
                return false;
            if (!slide->notes && shape.instance == 75 && !picture(slide,props,x,y,w,h))
                return false;
        } else if (r.version == 15 && !drawing(slide, r.body, depth + 1)) {
            return false;
        }
        i = r.next;
    }
    return true;
}

static bool speaker_notes(Slide *s, Slice ppt, const uint32_t *map, Slice notes, uint32_t id)
{
    for (size_t i=0; id && i<notes.n;) {
        Record r;
        if (!record(notes,i,&r))
            return false;
        if (r.kind==1011 && r.body.n>=16 && le32(r.body.p+12)==id) {
            uint32_t ref=le32(r.body.p);
            Record page;
            if (ref>=(1<<20) || !record(ppt,map[ref],&page) || page.kind!=1008)
                return false;
            Record draw=find(page.body,1036);
            s->notes=true;
            return !draw.kind || drawing(s,draw.body,0);
        }
        i=r.next;
    }
    return true;
}

static bool slide_blocks(Document *d, Slice ppt, const uint32_t *map, Slice list,
                         Slice notes, Slice store, Slice pictures, double width, double height)
{
    for (size_t i = 0; i < list.n;) {
        Record r;
        if (!record(list, i, &r) || r.kind != 1011 || r.body.n < 16)
            return false;
        uint32_t id = le32(r.body.p);
        Record slide;
        if (id >= (1 << 20) || !record(ppt, map[id], &slide) || slide.kind != 1006)
            return false;
        size_t end = r.next;
        for (Record q; end < list.n; end = q.next) {
            if (!record(list, end, &q))
                return false;
            if (q.kind == 1011)
                break;
        }
        Page *p = page_add(d, width, height, true);
        if (!p)
            return false;
        Slide context = {.doc = d, .page = p, .list = {list.p + r.next, end - r.next},
                         .store = store, .pictures = pictures, .number = (unsigned)d->len};
        Record draw = find(slide.body, 1036);
        if (draw.kind && !drawing(&context, draw.body, 0))
            return false;
        if (!context.placed && !text_records(&context, context.list, false, 32, 30, width - 64, 0))
            return false;
        Record slide_atom=find(slide.body,1007);
        if (slide_atom.body.n>=20 &&
            !speaker_notes(&context,ppt,map,notes,le32(slide_atom.body.p+16)))
            return false;
        i = end;
    }
    return true;
}

bool read_ppt(Document *d, const Buffer *in)
{
    Cfb c = {0};
    Buffer document = {0}, user = {0}, pictures = {0};
    uint32_t *map = NULL;
    bool ok = false;
    if (!cfb_init(&c, in) || !stream(&c, &document, "PowerPoint Document") ||
        !stream(&c, &user, "Current User"))
        goto done;
    if (user.len < 20 || le32(user.data + 12) != 0xe391c05f)
        goto done;
    map = malloc((1 << 20) * sizeof *map);
    if (!map)
        goto done;
    memset(map, 0xff, (1 << 20) * sizeof *map);
    Slice ppt = {document.data, document.len};
    uint32_t doc_id;
    Record root;
    if (!persists(ppt, le32(user.data + 16), map, &doc_id) ||
        !record(ppt, map[doc_id], &root) || root.kind != 1000)
        goto done;
    Record atom = find(root.body, 1001);
    double width = 720, height = 540;
    if (atom.body.n >= 8) {
        width = le32(atom.body.p) / 8.0;
        height = le32(atom.body.p + 4) / 8.0;
    }
    if (width < 72 || width > 14400 || height < 72 || height > 14400)
        goto done;
    if (directory_entry(&c, "Pictures") && !stream(&c,&pictures,"Pictures"))
        loss(d,"PPT Pictures stream could not be read");
    Slice notes = {0}, slides = {0};
    Record store = deep_find(find(root.body,1035).body,0xf001,0);
    ok = true;
    for (size_t i = 0; i < root.body.n;) {
        Record r;
        if (!record(root.body, i, &r)) {
            ok = false;
            break;
        }
        if (r.kind == 4080 && r.instance == 0)
            slides = r.body;
        if (r.kind == 4080 && r.instance == 2)
            notes = r.body;
        i = r.next;
    }
    ok = ok && slides.n && slide_blocks(d,ppt,map,slides,notes,store.body,
                  (Slice){pictures.data,pictures.len},width,height) && d->len;
done:
    free(c.fat.data);
    free(c.mini_fat.data);
    free(c.directory.data);
    free(c.mini.data);
    free(document.data);
    free(user.data);
    free(pictures.data);
    free(map);
    return ok || failure(d, "unreadable, encrypted, or unsupported PowerPoint 97–2003 document");
}

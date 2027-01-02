#include "glot.h"
#include <tam_uni.h>
#include <miniz.h>

#include <stdlib.h>
#include <string.h>

extern const unsigned char font_regular[], font_regular_end[];
extern const unsigned char font_bold[], font_bold_end[];
extern const unsigned char font_italic[], font_italic_end[];
extern const unsigned char font_both[], font_both_end[];

typedef struct {
    const unsigned char *font, *end, *cmap, *metrics;
    const char *name;
    unsigned cmap_type, units, metrics_len;
    uint32_t *codes;
    size_t codes_len, codes_cap;
    uint16_t *lookup;
    unsigned obj;
    bool missing;
} Font;

typedef struct {
    FILE *file;
    off_t *offsets;
    size_t cap, len;
    Font fonts[4];
    unsigned *pages;
    size_t page_cap, page_len;
    Document *doc;
} Writer;

static unsigned be16(const unsigned char *p) { return ((unsigned)p[0] << 8) | p[1]; }
static uint32_t be32(const unsigned char *p) { return ((uint32_t)be16(p) << 16) | be16(p+2); }

static const unsigned char *font_table(const unsigned char *font, const char *name)
{
    for (size_t i = 0; i < be16(font + 4); ++i) {
        const unsigned char *record = font + 12 + 16 * i;
        if (!memcmp(record, name, 4))
            return font + be32(record + 8);
    }
    return NULL;
}

static void font_init(Font *f)
{
    const unsigned char *c = font_table(f->font, "cmap");
    for (size_t i = 0; i < be16(c + 2); ++i) {
        const unsigned char *map = c + be32(c + 8 + 8 * i);
        unsigned version = be16(map);
        if ((version == 4 || version == 12) && version > f->cmap_type) {
            f->cmap_type = version;
            f->cmap = map;
        }
    }
    f->metrics = font_table(f->font, "hmtx");
    f->units = be16(font_table(f->font, "head") + 18);
    f->metrics_len = be16(font_table(f->font, "hhea") + 34);
}

static unsigned glyph(const Font *f, uint32_t cp)
{
    const unsigned char *m = f->cmap;
    if (f->cmap_type == 12) {
        size_t left = 0, right = be32(m + 12);
        while (left < right) {
            size_t i = (left + right) / 2;
            const unsigned char *group = m + 16 + 12 * i;
            uint32_t start = be32(group), end = be32(group + 4);
            if (cp < start) right = i;
            else if (cp > end) left = i + 1;
            else return be32(group + 8) + cp - start;
        }
        return 0;
    }
    if (cp > 0xffff)
        return 0;
    unsigned n = be16(m + 6) / 2;
    for (unsigned i = 0; i < n; ++i) {
        const unsigned char *end = m + 14 + 2 * i;
        unsigned hi = be16(end);
        if (cp > hi)
            continue;
        unsigned lo = be16(end + 2*n + 2);
        if (cp < lo)
            break;
        unsigned delta = be16(end + 4*n + 2);
        const unsigned char *range = end + 6*n + 2;
        unsigned offset = be16(range);
        if (!offset)
            return (cp + delta) & 0xffff;
        unsigned id = be16(range + offset + 2*(cp-lo));
        return id ? (id + delta) & 0xffff : 0;
    }
    return 0;
}

static unsigned width(const Font *f, uint32_t cp)
{
    unsigned id = glyph(f, cp);
    if (id >= f->metrics_len)
        id = f->metrics_len - 1;
    return (be16(f->metrics + 4*id) * 1000u + f->units / 2) / f->units;
}

static unsigned reserve(Writer *w)
{
    if (w->len >= 1000000 ||
        !grow((void **)&w->offsets, &w->cap, w->len + 1, sizeof(*w->offsets)))
        return 0;
    w->offsets[w->len++] = 0;
    return (unsigned)w->len;
}

static void begin(Writer *w, unsigned obj)
{
    w->offsets[obj - 1] = ftello(w->file);
    fprintf(w->file, "%u 0 obj\n", obj);
}

static bool stream_object(Writer *w, unsigned obj, const void *data, size_t len,
                          const char *extra)
{
    if (!obj)
        return false;
    begin(w, obj);
    fprintf(w->file, "<< /Length %zu%s >>\nstream\n", len, extra ? extra : "");
    if (len && fwrite(data, 1, len, w->file) != len)
        return false;
    fputs("\nendstream\nendobj\n", w->file);
    return !ferror(w->file);
}

static unsigned cid(Font *f, uint32_t cp)
{
    if (!f->lookup) {
        f->lookup = calloc(0x110000, sizeof(*f->lookup));
        if (!f->lookup)
            return 0;
    }
    if (f->lookup[cp])
        return f->lookup[cp];
    if (f->codes_len == 65535 ||
        !grow((void **)&f->codes, &f->codes_cap, f->codes_len + 1, sizeof(*f->codes)))
        return 0;
    f->codes[f->codes_len++] = cp;
    f->lookup[cp] = (uint16_t)f->codes_len;
    if (!glyph(f, cp))
        f->missing = true;
    return (unsigned)f->codes_len;
}

static bool font_objects(Writer *w, Font *f)
{
    if (!f->codes_len) {
        begin(w, f->obj);
        fputs("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>\nendobj\n", w->file);
        return !ferror(w->file);
    }
    unsigned face = reserve(w), desc = reserve(w), file = reserve(w),
             gids = reserve(w), map = reserve(w);
    if (!map)
        return false;
    size_t len = (size_t)((uintptr_t)f->end - (uintptr_t)f->font);
    char extra[64];
    snprintf(extra, sizeof extra, " /Length1 %zu", len);
    if (!stream_object(w, file, f->font, len, extra))
        return false;
    Buffer bytes = {0};
    unsigned char empty[2] = {0, 0};
    bool ok = append(&bytes, empty, 2);
    for (size_t i = 0; ok && i < f->codes_len; ++i) {
        unsigned id = glyph(f, f->codes[i]);
        unsigned char pair[] = {(unsigned char)(id >> 8), (unsigned char)id};
        ok = append(&bytes, pair, 2);
    }
    ok = ok && stream_object(w, gids, bytes.data, bytes.len, NULL);
    free(bytes.data);
    if (!ok)
        return false;
    FILE *unicode = open_memstream((char **)&bytes.data, &bytes.len);
    if (!unicode)
        return false;
    fputs("/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
          "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
          "/CMapName /GlotUnicode def\n/CMapType 2 def\n"
          "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n", unicode);
    for (size_t start = 0; start < f->codes_len; start += 100) {
        size_t count = f->codes_len - start;
        if (count > 100) count = 100;
        fprintf(unicode, "%zu beginbfchar\n", count);
        for (size_t i = start; i < start + count; ++i) {
            uint32_t cp = f->codes[i];
            if (cp < 0x10000)
                fprintf(unicode, "<%04zX> <%04X>\n", i + 1, cp);
            else
                fprintf(unicode, "<%04zX> <%04X%04X>\n", i + 1,
                        0xd800 + ((cp - 0x10000) >> 10), 0xdc00 + ((cp - 0x10000) & 1023));
        }
        fputs("endbfchar\n", unicode);
    }
    fputs("endcmap\nCMapName currentdict /CMap defineresource pop\nend end\n", unicode);
    ok = fclose(unicode) == 0 && stream_object(w, map, bytes.data, bytes.len, NULL);
    free(bytes.data);
    if (!ok)
        return false;
    begin(w, desc);
    fprintf(w->file, "<< /Type /FontDescriptor /FontName /%s /Flags 32 "
            "/FontBBox [-1021 -463 1793 1232] /ItalicAngle 0 /Ascent 928 "
            "/Descent -236 /CapHeight 729 /StemV 80 /FontFile2 %u 0 R >>\nendobj\n",
            f->name, file);
    begin(w, face);
    fprintf(w->file, "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /%s "
            "/CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> "
            "/FontDescriptor %u 0 R /CIDToGIDMap %u 0 R /W [1 [",
            f->name, desc, gids);
    for (size_t i = 0; i < f->codes_len; ++i)
        fprintf(w->file, "%u ", width(f, f->codes[i]));
    fputs("]] >>\nendobj\n", w->file);
    begin(w, f->obj);
    fprintf(w->file, "<< /Type /Font /Subtype /Type0 /BaseFont /%s /Encoding /Identity-H "
            "/DescendantFonts [%u 0 R] /ToUnicode %u 0 R >>\nendobj\n", f->name, face, map);
    return !ferror(w->file);
}

typedef struct {
    const Page *source;
    FILE *content;
    char *bytes;
    size_t len;
    unsigned *images;
    size_t image_len, image_cap;
    unsigned *annotations;
    size_t ann_len, ann_cap;
    double y;
} Sheet;

static bool sheet_begin(Sheet *s)
{
    s->content = open_memstream(&s->bytes, &s->len);
    s->y = 38;
    if (s->content && s->source->has_background) {
        unsigned c=s->source->background;
        fprintf(s->content,"%.4f %.4f %.4f rg 0 0 %.3f %.3f re f\n",
                ((c>>16)&255)/255.0,((c>>8)&255)/255.0,(c&255)/255.0,
                s->source->width,s->source->height);
    }
    return s->content != NULL;
}

static bool sheet_end(Writer *w, Sheet *s)
{
    bool ok = fclose(s->content) == 0;
    s->content = NULL;
    unsigned contents = reserve(w), page = reserve(w);
    if (!ok || !page || !stream_object(w, contents, s->bytes, s->len, NULL) ||
        !grow((void **)&w->pages, &w->page_cap, w->page_len + 1, sizeof(*w->pages)))
        return false;
    w->pages[w->page_len++] = page;
    begin(w, page);
    fprintf(w->file, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.3f %.3f] "
            "/Contents %u 0 R /Resources << /Font <<",
            s->source->width, s->source->height, contents);
    for (unsigned i = 0; i < 4; ++i)
        fprintf(w->file, " /F%u %u 0 R", i, w->fonts[i].obj);
    fputs(" >> /XObject <<", w->file);
    for (size_t i = 0; i < s->image_len; ++i)
        fprintf(w->file, " /Im%zu %u 0 R", i, s->images[i]);
    fputs(" >> >> /Annots [", w->file);
    for (size_t i = 0; i < s->ann_len; ++i)
        fprintf(w->file, "%u 0 R ", s->annotations[i]);
    fputs("] >>\nendobj\n", w->file);
    free(s->bytes);
    s->bytes = NULL;
    s->len = s->image_len = s->ann_len = 0;
    return !ferror(w->file);
}

static bool annotation(Writer *w, Sheet *s, unsigned *id)
{
    if (!grow((void **)&s->annotations, &s->ann_cap, s->ann_len + 1,
              sizeof(*s->annotations)))
        return false;
    *id = reserve(w);
    if (!*id)
        return false;
    s->annotations[s->ann_len++] = *id;
    begin(w, *id);
    return true;
}

static const Run *run_at(const Block *b, size_t offset)
{
    size_t lo = 0, hi = b->runs_len;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        const Run *r = &b->runs[mid];
        if (offset < r->start)
            hi = mid;
        else if (offset >= r->end)
            lo = mid + 1;
        else
            return r;
    }
    return NULL;
}

static bool paint(Writer *w, Sheet *s, unsigned style, unsigned color,
                  const char *link, const char *start, const char *end,
                  double *x, double baseline, double size)
{
    unsigned n = style & 3;
    Font *f = &w->fonts[n];
    double left = *x;
    fprintf(s->content, "%.4f %.4f %.4f rg BT /F%u %.3f Tf %.3f %.3f Td <",
            ((color >> 16) & 255) / 255.0, ((color >> 8) & 255) / 255.0,
            (color & 255) / 255.0, n, size, left, baseline);
    while (start < end) {
        uint32_t cp;
        start += tam_utf8_decode(start, (size_t)(end - start), &cp);
        if (cp == '\t' || cp == '\n') cp = ' ';
        unsigned id = cid(f, cp);
        if (!id)
            return false;
        *x += width(f, cp) * size / 1000.0;
        fprintf(s->content, "%04X", id);
    }
    fputs("> Tj ET\n", s->content);
    if (style & UNDERLINE)
        fprintf(s->content, "%.4f %.4f %.4f RG %.2f w %.3f %.3f m %.3f %.3f l S\n",
                ((color >> 16)&255)/255.0, ((color >> 8)&255)/255.0, (color&255)/255.0,
                size/18, left, baseline-1, *x, baseline-1);
    if (*x > left && safe_link(link) && *link != '#') {
        unsigned id;
        if (!annotation(w,s,&id))
            return false;
        fprintf(w->file, "<< /Type /Annot /Subtype /Link /Rect [%.3f %.3f %.3f %.3f] "
                "/Border [0 0 0] /A << /S /URI /URI <",left,baseline-2,*x,baseline+size);
        for (const unsigned char *p=(const unsigned char *)link; *p; ++p)
            fprintf(w->file,"%02X",*p);
        fputs("> >> >>\nendobj\n",w->file);
    }
    return !ferror(s->content);
}

static bool line(Writer *w, Sheet *s, const Block *b, const char *start,
                 const char *end, double x, double y, double size)
{
    double baseline = s->source->height - y - size;
    if (!b->runs_len)
        return paint(w,s,b->style,b->color,NULL,start,end,&x,baseline,size);
    const char *text = (const char *)b->text.data;
    while (start < end) {
        const Run *r = run_at(b, (size_t)(start - text));
        const char *stop = r && text + r->end < end ? text + r->end : end;
        if (!paint(w,s,r?r->style:b->style,r?r->color:b->color,r?r->link:NULL,
                   start,stop,&x,baseline,r && r->size > 0 ? r->size : size))
            return false;
        start=stop;
    }
    return true;
}

static bool fixed_note(Writer *w, Sheet *s, const Block *b)
{
    if (!b->text.len)
        return true;
    unsigned id;
    if (!annotation(w,s,&id))
        return false;
    fputs("<< /Type /Annot /Subtype /Text /Rect [4 4 20 20] /Contents <FEFF",w->file);
    const char *p=(const char *)b->text.data;
    for (size_t i=0;i<b->text.len;) {
        uint32_t cp;
        i+=tam_utf8_decode(p+i,b->text.len-i,&cp);
        if (cp<0x10000)
            fprintf(w->file,"%04X",cp);
        else
            fprintf(w->file,"%04X%04X",0xd800+((cp-0x10000)>>10),
                    0xdc00+((cp-0x10000)&1023));
    }
    fputs("> >>\nendobj\n",w->file);
    return !ferror(w->file);
}

static bool write_picture(Writer *w, Sheet *s, const Block *b)
{
    int x, y;
    unsigned char *pixels = decode_image(&b->image, &x, &y);
    if (!pixels) {
        loss(w->doc, "image could not be decoded for PDF");
        return true;
    }
    size_t size = (size_t)x * (size_t)y * 3;
    for (size_t i = 0; i < size / 3; ++i) {
        unsigned alpha = pixels[4*i + 3];
        for (size_t c = 0; c < 3; ++c)
            pixels[3*i+c] = (unsigned char)((pixels[4*i+c]*alpha + 255*(255-alpha)) / 255);
    }
    mz_ulong n = mz_compressBound(size);
    unsigned char *packed = malloc(n);
    bool ok = packed && mz_compress(packed, &n, pixels, size) == MZ_OK;
    free(pixels);
    char dict[240];
    snprintf(dict, sizeof dict, " /Type /XObject /Subtype /Image /Width %d /Height %d "
             "/ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode", x, y);
    unsigned obj = reserve(w);
    ok = ok && stream_object(w, obj, packed, n, dict);
    free(packed);
    if (!ok || !grow((void **)&s->images, &s->image_cap, s->image_len + 1, sizeof(*s->images)))
        return false;
    double left = b->positioned ? b->x : 36;
    double top = b->positioned ? b->y : s->y;
    double width_pt = b->w > 0 ? b->w : x * .75;
    double height_pt = b->h > 0 ? b->h : width_pt * y / x;
    if (!b->positioned && width_pt > s->source->width - 72) {
        height_pt *= (s->source->width - 72) / width_pt;
        width_pt = s->source->width - 72;
    }
    if (!b->positioned && height_pt > s->source->height - 80) {
        width_pt *= (s->source->height - 80) / height_pt;
        height_pt = s->source->height - 80;
    }
    if (!b->positioned && top + height_pt > s->source->height - 28 && top > 38) {
        if (!sheet_end(w, s) || !sheet_begin(s))
            return false;
        top = s->y;
    }
    fprintf(s->content, "q %.3f 0 0 %.3f %.3f %.3f cm /Im%zu Do Q\n",
            width_pt, height_pt, left, s->source->height - top - height_pt, s->image_len);
    s->images[s->image_len++] = obj;
    if (!b->positioned)
        s->y = top + height_pt + 7;
    return true;
}

static bool write_row(Writer *w, Sheet *s, const Block *b)
{
    double x=b->positioned ? b->x : 36;
    double top=b->positioned ? b->y : s->y;
    double available=b->w>0 ? b->w : s->source->width-x-36;
    double row=20;
    if (!b->positioned && !s->source->fixed && top+row>s->source->height-30 && top>38) {
        if (!sheet_end(w,s) || !sheet_begin(s))
            return false;
        top=s->y;
    }
    Buffer joined={0};
    if (b->children_len) {
        for (size_t i=0;i<b->children_len;++i) {
            const Block *cell=&b->children[i];
            Buffer flat={0};
            bool ok=cell->text.len ? append(&joined,cell->text.data,cell->text.len)
                                   : block_flat_text(cell,&flat);
            if (ok && flat.data)
                ok=append(&joined,flat.data,flat.len);
            free(flat.data);
            if (!ok || (i+1<b->children_len && !puts_buf(&joined,"\t"))) {
                free(joined.data);
                return false;
            }
        }
    }
    const char *p=joined.data ? (const char *)joined.data :
                  b->text.data ? (const char *)b->text.data : "";
    size_t columns=0;
    if (b->children_len) {
        for (size_t i=0;i<b->children_len;++i)
            columns+=b->children[i].colspan ? b->children[i].colspan : 1;
    }
    if (!columns)
        columns=1;
    double unit=available/columns;
    size_t i=0;
    do {
        const char *end=strchr(p,'\t');
        if (!end) end=p+strlen(p);
        unsigned span=i<b->children_len && b->children[i].colspan ? b->children[i].colspan : 1;
        double cell_width=span*unit;
        fprintf(s->content,"q .7 .7 .7 RG .5 w %.3f %.3f %.3f %.3f re S Q\n",
                x,s->source->height-top-row,cell_width,row);
        double ink=0;
        for (const char *q=p;q<end;) {
            uint32_t cp;
            q+=tam_utf8_decode(q,(size_t)(end-q),&cp);
            ink+=width(&w->fonts[0],cp=='\n' ? ' ' : cp)/1000.0;
        }
        double size=10;
        if (ink>0 && ink*size>cell_width-8)
            size=(cell_width-8)/ink;
        if (size<5) {
            size=5;
            loss(w->doc,"PDF table cell text may exceed its column");
        }
        double left=x+4;
        if (!paint(w,s,0,0,NULL,p,end,&left,s->source->height-top-14,size)) {
            free(joined.data);
            return false;
        }
        x+=cell_width;
        if (!*end)
            break;
        p=end+1;
        ++i;
    } while (true);
    free(joined.data);
    if (!b->positioned)
        s->y=top+row;
    return true;
}

static bool write_block(Writer *w, Sheet *s, const Block *b)
{
    if (b->kind == PICTURE)
        return write_picture(w, s, b);
    if (b->kind == TABLE_ROW)
        return write_row(w,s,b);
    if (b->kind == NOTE && s->source->fixed)
        return fixed_note(w,s,b);
    if (b->kind == RECT) {
        unsigned c = b->color;
        fprintf(s->content, "%.4f %.4f %.4f rg %.3f %.3f %.3f %.3f re f\n",
                ((c >> 16) & 255)/255.0, ((c >> 8) & 255)/255.0, (c & 255)/255.0,
                b->x, s->source->height - b->y - b->h, b->w, b->h);
        return true;
    }
    double size = b->size > 0 ? b->size : b->kind == HEADING ? 18 : 11;
    if (size > s->source->height / 3)
        size = s->source->height / 3;
    double left = b->positioned ? b->x : 36, top = b->positioned ? b->y : s->y;
    double available = b->w > 0 ? b->w : s->source->width - left - 36;
    if (available < size)
        available = size;
    const char *p = b->text.data ? (const char *)b->text.data : "";
    if (b->kind == ITEM) {
        unsigned level = b->level > 8 ? 8 : b->level;
        Buffer label = {0};
        Buffer mark = {0};
        bool ok = block_number_label(b, &label) &&
                  append(&mark, label.data, label.len) &&
                  puts_buf(&mark, b->numbered ? ". " : " ");
        free(label.data);
        if (!b->numbered) {
            free(mark.data);
            mark = (Buffer){0};
            ok = puts_buf(&mark, "• ");
        }
        double after = left + level * size * 1.5;
        left = after;
        if (ok)
            ok = paint(w,s,b->style,b->color,NULL,
                       (const char *)mark.data, (const char *)mark.data + mark.len,
                       &after, s->source->height-top-size,size);
        free(mark.data);
        if (!ok)
            return false;
        left += size * 1.5;
        available -= size * 1.5 * (level + 1);
    }
    for (const char *end = p + strlen(p); p < end;) {
        const char *q = p, *space = NULL;
        double used = 0;
        while (q < end && *q != '\n') {
            uint32_t cp;
            size_t bytes = tam_utf8_decode(q, (size_t)(end - q), &cp);
            const Run *r = run_at(b, (size_t)(q - (const char *)b->text.data));
            Font *f = &w->fonts[(r ? r->style : b->style) & 3];
            used += width(f, cp == '\t' ? ' ' : cp) *
                    (r && r->size > 0 ? r->size : size) / 1000.0;
            if (used > available && q > p) {
                if (space)
                    q = space;
                break;
            }
            if (cp == ' ')
                space = q + bytes;
            q += bytes;
        }
        if (!b->positioned && !s->source->fixed &&
            top + size * 1.25 > s->source->height - 30 && top > 38) {
            if (!sheet_end(w, s) || !sheet_begin(s))
                return false;
            top = s->y;
        }
        if (!line(w, s, b, p, q, left, top, size))
            return false;
        top += size * 1.24;
        p = q + (q < end && *q == '\n');
    }
    if (!b->positioned)
        s->y = top + 7;
    return true;
}

bool render_pdf(Document *d, FILE *out)
{
    Writer w = {
        .file = out, .doc = d,
        .fonts = {
            {.font=font_regular, .end=font_regular_end, .name="DejaVuSans"},
            {.font=font_bold, .end=font_bold_end, .name="DejaVuSans-Bold"},
            {.font=font_italic, .end=font_italic_end, .name="DejaVuSans-Oblique"},
            {.font=font_both, .end=font_both_end, .name="DejaVuSans-BoldOblique"},
        },
    };
    unsigned catalog = reserve(&w), pages = reserve(&w);
    bool ok = pages != 0;
    fputs("%PDF-1.7\n%\342\343\317\323\n", out);
    for (size_t i = 0; ok && i < 4; ++i) {
        w.fonts[i].obj = reserve(&w);
        ok = w.fonts[i].obj != 0;
        font_init(&w.fonts[i]);
    }
    for (size_t i = 0; ok && i < d->len; ++i) {
        Sheet s = {.source = &d->pages[i]};
        ok = sheet_begin(&s);
        size_t leaf_count = block_leaf_count(s.source->blocks, s.source->len);
        const Block **leaves = leaf_count ? malloc(leaf_count * sizeof(*leaves)) : NULL;
        if (leaf_count && !leaves)
            ok = failure(d, "out of memory writing PDF");
        if (ok && leaf_count) {
            size_t used = 0;
            block_collect_leaves(s.source->blocks, s.source->len, leaves, &used);
            for (size_t j = 0; ok && j < leaf_count; ++j)
                ok = write_block(&w, &s, leaves[j]);
        }
        free(leaves);
        if (ok)
            ok = sheet_end(&w, &s);
        if (s.content)
            fclose(s.content);
        free(s.bytes);
        free(s.images);
        free(s.annotations);
    }
    for (size_t i = 0; ok && i < 4; ++i) {
        ok = font_objects(&w, &w.fonts[i]);
        if (w.fonts[i].missing)
            loss(d, "embedded PDF font lacks one or more glyphs");
    }
    if (ok && w.page_len) {
        begin(&w, pages);
        fprintf(out, "<< /Type /Pages /Count %zu /Kids [", w.page_len);
        for (size_t i = 0; i < w.page_len; ++i)
            fprintf(out, "%u 0 R ", w.pages[i]);
        fputs("] >>\nendobj\n", out);
        begin(&w, catalog);
        fprintf(out, "<< /Type /Catalog /Pages %u 0 R >>\nendobj\n", pages);
        off_t start = ftello(out);
        fprintf(out, "xref\n0 %zu\n0000000000 65535 f \n", w.len + 1);
        for (size_t i = 0; i < w.len; ++i)
            fprintf(out, "%010lld 00000 n \n", (long long)w.offsets[i]);
        fprintf(out, "trailer\n<< /Size %zu /Root %u 0 R >>\nstartxref\n%lld\n%%%%EOF\n",
                w.len + 1, catalog, (long long)start);
    }
    for (size_t i = 0; i < 4; ++i) {
        free(w.fonts[i].codes);
        free(w.fonts[i].lookup);
    }
    free(w.offsets);
    free(w.pages);
    return ok && w.page_len && !ferror(out);
}

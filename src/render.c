#include "glot.h"

#include <stdlib.h>
#include <string.h>

static void html_escape(FILE *out, const char *s)
{
    for (; s && *s; ++s) {
        switch (*s) {
        case '&': fputs("&amp;", out); break;
        case '<': fputs("&lt;", out); break;
        case '>': fputs("&gt;", out); break;
        case '"': fputs("&quot;", out); break;
        case '\'': fputs("&#39;", out); break;
        default: fputc(*s, out); break;
        }
    }
}

static void md_escape(FILE *out, const char *s, bool table)
{
    for (; s && *s; ++s) {
        if (*s == '\n' && table) {
            fputs("<br>", out);
            continue;
        }
        if (strchr("\\`*_{}[]<>#!|~&+-.()", *s))
            fputc('\\', out);
        fputc(*s, out);
    }
}

static void css(FILE *out, const Document *d)
{
    fputs("body{margin:1rem auto;max-width:70rem;padding:0 1rem;"
          "font-family:system-ui,sans-serif;color:#202020}\n"
          ".page{position:relative;box-sizing:border-box;margin:0 auto 1rem;"
          "padding:1.5rem;border:1px solid #ccc}\n"
          ".fixed{padding:0;overflow:hidden}.fixed .pos{position:absolute;"
          "white-space:pre-wrap;margin:0}.pdf .pos{white-space:pre}.hidden{opacity:0}\n"
          "p,li{white-space:pre-wrap}img{max-width:100%;height:auto}"
          "table{border-collapse:collapse}td{border:1px solid #aaa;padding:.25rem}"
          ".fixed .row{display:flex}.fixed .cell{border:1px solid #aaa;flex:1;padding:.25rem}\n"
          "@media print{body{margin:0;padding:0}.page{border:0;break-after:page}}\n",
          out);
    for (size_t i = 0; i < d->len; ++i) {
        const Page *p = &d->pages[i];
        if (p->fixed) {
            fprintf(out, ".p%zu{width:%.3fpt;height:%.3fpt", i, p->width, p->height);
            if (p->has_background)
                fprintf(out,";background:#%06x",p->background);
            fputs("}\n",out);
        }
        for (size_t j = 0; j < p->len; ++j) {
            const Block *b = &p->blocks[j];
            for (size_t k = 0; k < b->runs_len; ++k) {
                const Run *r = &b->runs[k];
                if (r->size > 0 || r->has_color) {
                    fprintf(out, ".r%zu-%zu-%zu{", i, j, k);
                    if (r->size > 0)
                        fprintf(out, "font-size:%.3fpt;", r->size);
                    if (r->has_color)
                        fprintf(out, "color:#%06x;", r->color);
                    fputs("}\n", out);
                }
            }
            if (!b->positioned && !b->size && !b->has_color && !b->w && !b->h)
                continue;
            fprintf(out, ".b%zu-%zu{", i, j);
            if (b->positioned)
                fprintf(out, "left:%.3fpt;top:%.3fpt;", b->x, b->y);
            if (b->w > 0)
                fprintf(out, "width:%.3fpt;", b->w);
            if (b->h > 0)
                fprintf(out, "height:%.3fpt;", b->h);
            if (b->size > 0)
                fprintf(out, "font-size:%.3fpt;", b->size);
            if (b->has_color)
                fprintf(out, "%s:#%06x;", b->kind == RECT ? "background" : "color", b->color);
            fputs("}\n", out);
        }
    }
}

static void base64(FILE *out, const Buffer *b)
{
    static const char encoding[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < b->len; i += 3) {
        size_t n = b->len - i;
        unsigned a = b->data[i], c = n > 1 ? b->data[i + 1] : 0,
                 e = n > 2 ? b->data[i + 2] : 0;
        fputc(encoding[a >> 2], out);
        fputc(encoding[((a & 3) << 4) | (c >> 4)], out);
        fputc(n > 1 ? encoding[((c & 15) << 2) | (e >> 6)] : '=', out);
        fputc(n > 2 ? encoding[e & 63] : '=', out);
    }
}

static void html_inline(FILE *out, const char *s, size_t len, unsigned style,
                        const char *link)
{
    if (safe_link(link)) {
        fputs("<a href=\"", out);
        html_escape(out, link);
        fputs("\">", out);
    }
    if (style & BOLD) fputs("<strong>", out);
    if (style & ITALIC) fputs("<em>", out);
    if (style & UNDERLINE) fputs("<u>", out);
    for (size_t i = 0; i < len; ++i) {
        char c[2] = {s[i], 0};
        html_escape(out, c);
    }
    if (style & UNDERLINE) fputs("</u>", out);
    if (style & ITALIC) fputs("</em>", out);
    if (style & BOLD) fputs("</strong>", out);
    if (safe_link(link)) fputs("</a>", out);
}

static void html_text(FILE *out, const Block *b, size_t page, size_t index)
{
    const char *s = (const char *)b->text.data;
    if (!b->runs_len)
        html_inline(out, s, b->text.len, b->style, NULL);
    for (size_t i = 0; i < b->runs_len; ++i) {
        const Run *r = &b->runs[i];
        fprintf(out, "<span class=\"r%zu-%zu-%zu\">", page, index, i);
        html_inline(out, s + r->start, r->end - r->start, r->style, r->link);
        fputs("</span>", out);
    }
}

static void html_block(FILE *out, const Block *b, size_t page, size_t index)
{
    char heading[3] = {'h', (char)('0' + (b->level > 0 && b->level <= 6 ? b->level : 1)), 0};
    const char *tag = b->kind == HEADING ? heading : b->kind == ITEM ? "li" :
                      b->kind == NOTE ? "aside" : b->kind == RECT ? "div" :
                      b->kind == TABLE_ROW ? (b->positioned ? "div" : "tr") : b->kind == PICTURE ? "img" : "p";
    fprintf(out, "<%s class=\"%s%s%sb%zu-%zu\"", tag, b->positioned ? "pos " : "",
            b->hidden ? "hidden " : "", b->positioned && b->kind == TABLE_ROW ? "row " : "",
            page, index);
    if (b->kind == PICTURE) {
        fputs(" alt=\"", out);
        html_escape(out, (const char *)b->text.data);
        fprintf(out, "\" src=\"data:%s;base64,", b->mime);
        base64(out, &b->image);
        fputs("\">\n", out);
        return;
    }
    if (b->kind == TABLE_ROW && b->positioned)
        fputs(" role=\"row\"", out);
    fputc('>', out);
    if (b->kind == TABLE_ROW) {
        size_t cell = 0;
        const char *start = b->positioned ?
            "<span class=\"cell\" role=\"cell\" aria-colspan=\"%u\">" : "<td colspan=\"%u\">";
        const char *end = b->positioned ? "</span>" : "</td>";
        fprintf(out, start, b->cells ? b->colspans[cell] : 1);
        const char *s = (const char *)b->text.data;
        for (; s && *s; ++s) {
            char c[2] = {*s, 0};
            if (*s == '\t') {
                ++cell;
                fputs(end, out);
                fprintf(out, start, cell < b->cells ? b->colspans[cell] : 1);
            } else
                html_escape(out, c);
        }
        fputs(end, out);
    } else {
        html_text(out, b, page, index);
    }
    fprintf(out, "</%s>\n", tag);
}

static void html(FILE *out, const Document *d, const char *stylesheet)
{
    fputs("<!doctype html>\n<html><head><meta charset=\"utf-8\">\n"
          "<meta name=\"viewport\" content=\"width=device-width\">\n"
          "<title>Converted document</title>\n", out);
    if (stylesheet)
        fprintf(out, "<link rel=\"stylesheet\" href=\"%s\">\n", stylesheet);
    else {
        fputs("<style>\n", out);
        css(out, d);
        fputs("</style>\n", out);
    }
    fputs("</head><body>\n", out);
    for (size_t i = 0; i < d->len; ++i) {
        const Page *p = &d->pages[i];
        fprintf(out, "<section class=\"page %s%sp%zu\">\n", p->fixed ? "fixed " : "",
                p->geometric ? "pdf " : "", i);
        const char *open = NULL;
        for (size_t j = 0; j < p->len; ++j) {
            const Block *b = &p->blocks[j];
            if (p->fixed && b->kind == NOTE)
                continue;
            const char *next = b->kind == TABLE_ROW && !b->positioned ? "table" : b->kind == ITEM ?
                               (b->numbered ? "ol" : "ul") : NULL;
            if (open && (!next || strcmp(open, next)))
                fprintf(out, "</%s>\n", open);
            if (next && (!open || strcmp(open, next)))
                fprintf(out, "<%s>\n", next);
            open = next;
            html_block(out, b, i, j);
        }
        if (open)
            fprintf(out, "</%s>\n", open);
        fputs("</section>\n", out);
        if (p->fixed)
            for (size_t j = 0; j < p->len; ++j)
                if (p->blocks[j].kind == NOTE)
                    html_block(out, &p->blocks[j], i, j);
    }
    fputs("</body></html>\n", out);
}

static void table_row(FILE *out, const char *s, bool header)
{
    fputs("| ", out);
    size_t cols = 1;
    for (; *s; ++s) {
        char piece[2] = {*s, 0};
        if (*s == '\t') {
            fputs(" | ", out);
            ++cols;
        } else {
            md_escape(out, piece, true);
        }
    }
    fputs(" |\n", out);
    if (header) {
        fputc('|', out);
        for (size_t i = 0; i < cols; ++i)
            fputs(" --- |", out);
        fputc('\n', out);
    }
}

static void md_inline(FILE *out, const char *s, size_t len, unsigned style,
                      const char *href)
{
    bool link = safe_link(href);
    if (link) fputc('[', out);
    if (style & BOLD) fputs("**", out);
    if (style & ITALIC) fputc('*', out);
    for (size_t i = 0; i < len; ++i) {
        char c[2] = {s[i], 0};
        md_escape(out, c, false);
    }
    if (style & ITALIC) fputc('*', out);
    if (style & BOLD) fputs("**", out);
    if (link) {
        fputs("](<", out);
        for (const char *u = href; *u; ++u) {
            if (*u == ' ' || *u == '<' || *u == '>' || *u == '\\')
                fprintf(out, "%%%02X", (unsigned char)*u);
            else
                fputc(*u, out);
        }
        fputs(">)", out);
    }
}

typedef struct { const Block *b; int band; size_t source; } Order;

static int reading_order(const void *a, const void *b)
{
    const Order *x = a, *y = b;
    if (x->band != y->band)
        return x->band < y->band ? -1 : 1;
    if (x->b->x != y->b->x)
        return x->b->x < y->b->x ? -1 : 1;
    return x->source < y->source ? -1 : x->source > y->source;
}

static bool textual(FILE *out, Document *d, bool md)
{
    bool found = false;
    for (size_t i = 0; i < d->len; ++i) {
        const Page *p = &d->pages[i];
        if (i)
            fputs(md ? "\n---\n\n" : "\n\f\n", out);
        bool table = false;
        Order *order = NULL;
        if (p->geometric && p->len) {
            order = malloc(p->len * sizeof(*order));
            if (!order)
                return failure(d, "out of memory arranging PDF text");
            for (size_t j = 0; j < p->len; ++j) {
                const Block *b = &p->blocks[j];
                order[j] = (Order){b, (int)((b->y + b->size * .81) / 4), j};
            }
            qsort(order, p->len, sizeof(*order), reading_order);
        }
        int line_band = 0;
        bool line_started = false;
        for (size_t j = 0; j < p->len; ++j) {
            const Block *b = order ? order[j].b : &p->blocks[j];
            const char *s = (const char *)b->text.data;
            if (!s || !*s || (p->geometric && strspn(s, " \t\n") == b->text.len))
                continue;
            found = true;
            if (order) {
                if (line_started)
                    fputs(line_band == order[j].band ? " " : md ? "\n\n" : "\n", out);
                line_started = true;
                line_band = order[j].band;
                if (md)
                    md_inline(out,s,b->text.len,b->style,NULL);
                else
                    fputs(s,out);
                continue;
            }
            if (md && b->kind == TABLE_ROW) {
                table_row(out, s, !table);
                table = true;
                continue;
            }
            if (table) {
                fputc('\n', out);
                table = false;
            }
            if (b->kind == ITEM) fputs(b->numbered ? "1. " : "- ", out);
            if (b->kind == NOTE) fputs(md ? "> " : "Note: ", out);
            if (b->kind == PICTURE) fputs("Image: ", out);
            if (!md) {
                fprintf(out, "%s\n%s", s, b->kind == PARAGRAPH && !p->fixed ? "\n" : "");
                continue;
            }
            if (b->kind == HEADING) {
                unsigned level = b->level > 0 && b->level <= 6 ? b->level : 1;
                while (level--) fputc('#', out);
                fputc(' ', out);
            }
            if (!b->runs_len)
                md_inline(out, s, b->text.len, b->style, NULL);
            for (size_t k = 0; k < b->runs_len; ++k) {
                const Run *r = &b->runs[k];
                md_inline(out, s + r->start, r->end - r->start, r->style, r->link);
            }
            fputs(b->kind == ITEM ? "\n" : "\n\n", out);
        }
        if (line_started)
            fputc('\n',out);
        free(order);
    }
    return found || failure(d, "document has no extractable text");
}

bool render(Document *d, Format type, FILE *out, const char *stylesheet)
{
    switch (type) {
    case CSS: css(out, d); break;
    case HTML: html(out, d, stylesheet); break;
    case TEXT: return textual(out, d, false);
    case MARKDOWN: return textual(out, d, true);
    case PDF: return render_pdf(d, out);
    default: return failure(d, "unsupported output format");
    }
    return !ferror(out);
}

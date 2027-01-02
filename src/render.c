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

static const Block **page_leaves(const Page *p, size_t *count)
{
    *count = block_leaf_count(p->blocks, p->len);
    if (!*count)
        return NULL;
    const Block **leaves = malloc(*count * sizeof(*leaves));
    if (!leaves)
        return NULL;
    size_t used = 0;
    block_collect_leaves(p->blocks, p->len, leaves, &used);
    return leaves;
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
        size_t leaf_count = 0;
        const Block **leaves = page_leaves(p, &leaf_count);
        for (size_t j = 0; j < leaf_count; ++j) {
            const Block *b = leaves[j];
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
        free(leaves);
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
                        const char *link, unsigned link_id)
{
    if (safe_link(link)) {
        fputs("<a href=\"", out);
        html_escape(out, link);
        if (link_id)
            fprintf(out, "\" data-anchor=\"%u", link_id);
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
        html_inline(out, s, b->text.len, b->style, NULL, 0);
    for (size_t i = 0; i < b->runs_len; ++i) {
        const Run *r = &b->runs[i];
        if (r->bookmark_id && r->start == r->end) {
            fprintf(out, "<span id=\"bm-%u\"></span>", r->bookmark_id);
            continue;
        }
        if (r->note_id && r->start == r->end) {
            fprintf(out, "<sup id=\"noteref-%u-%u\"><a href=\"#note-%u\">[%u]</a>"
                         "</sup>", r->note_id,
                    r->note_ref ? r->note_ref : r->note_id, r->note_id,
                    r->note_ref ? r->note_ref : r->note_id);
            continue;
        }
        fprintf(out, "<span class=\"r%zu-%zu-%zu\">", page, index, i);
        html_inline(out, s + r->start, r->end - r->start, r->style, r->link,
                    r->link_id);
        fputs("</span>", out);
    }
}

static void html_flat(FILE *out, const Block *b)
{
    Buffer flat = {0};
    if (block_flat_text(b, &flat) && flat.data)
        html_escape(out, (const char *)flat.data);
    free(flat.data);
}

static void html_row_cells(FILE *out, const Block *b);

static void html_cell_list(FILE *out, const Block *list);

static void html_cell_item(FILE *out, const Block *item)
{
    bool nested = false;
    for (size_t i = 0; i < item->children_len; ++i)
        if (item->children[i].kind == LIST)
            nested = true;
    fputs("<li>", out);
    if (!nested) {
        html_flat(out, item);
    } else {
        html_escape(out, (const char *)item->text.data);
        for (size_t i = 0; i < item->children_len; ++i) {
            const Block *c = &item->children[i];
            if (c->kind == LIST)
                html_cell_list(out, c);
            else
                html_flat(out, c);
        }
    }
    fputs("</li>\n", out);
}

static void html_cell_list(FILE *out, const Block *list)
{
    const char *tag = list->numbered ? "ol" : "ul";
    fprintf(out, "<%s", tag);
    if (list->numbered && list->children_len &&
        list->children[0].kind == ITEM && list->children[0].number > 1)
        fprintf(out, " start=\"%u\"", list->children[0].number);
    fputs(">\n", out);
    for (size_t i = 0; i < list->children_len; ++i)
        if (list->children[i].kind == ITEM)
            html_cell_item(out, &list->children[i]);
        else
            html_flat(out, &list->children[i]);
    fprintf(out, "</%s>\n", tag);
}

static void html_cell_content(FILE *out, const Block *cell)
{
    bool first = true;
    const char *open = NULL;
    for (size_t i = 0; i < cell->children_len; ++i) {
        const Block *c = &cell->children[i];
        if (c->kind == LIST) {
            if (open)
                fprintf(out, "</%s>\n", open);
            open = NULL;
            html_cell_list(out, c);
            first = false;
            continue;
        }
        if (c->kind == ITEM) {
            const char *tag = c->numbered ? "ol" : "ul";
            if (!open || strcmp(open, tag)) {
                if (open)
                    fprintf(out, "</%s>\n", open);
                fprintf(out, "<%s>\n", tag);
                open = tag;
            }
            fputs("<li>", out);
            html_flat(out, c);
            fputs("</li>\n", out);
            first = false;
            continue;
        }
        if (open) {
            fprintf(out, "</%s>\n", open);
            open = NULL;
        }
        if (c->kind == TABLE_ROW) {
            if (!first)
                fputc('\n', out);
            fputs("<table>\n", out);
            html_row_cells(out, c);
            fputs("</table>\n", out);
        } else if (c->kind == PICTURE) {
            if (!first)
                fputc('\n', out);
            fputs("<img alt=\"", out);
            html_escape(out, (const char *)c->text.data);
            fprintf(out, "\" src=\"data:%s;base64,", c->mime);
            base64(out, &c->image);
            fputs("\">", out);
        } else if (c->kind == SECTION) {
            if (!first)
                fputc('\n', out);
            html_cell_content(out, c);
        } else {
            if (!first)
                fputc('\n', out);
            html_flat(out, c);
        }
        first = false;
    }
    if (open)
        fprintf(out, "</%s>\n", open);
}

static void html_row_cells(FILE *out, const Block *b)
{
    const char *end = b->positioned ? "</span>" : "</td>";
    if (!b->children_len) {
        fputs(b->positioned ? "<span class=\"cell\" role=\"cell\" aria-colspan=\"1\">"
                             : "<td colspan=\"1\">", out);
        html_escape(out, (const char *)b->text.data);
        fputs(end, out);
        return;
    }
    for (size_t i = 0; i < b->children_len; ++i) {
        const Block *cell = &b->children[i];
        if (cell->covered)
            continue;
        if (b->positioned) {
            fprintf(out, "<span class=\"cell\" role=\"cell\" aria-colspan=\"%u\"",
                    cell->colspan ? cell->colspan : 1);
            if (cell->rowspan > 1)
                fprintf(out, " aria-rowspan=\"%u\"", cell->rowspan);
            fputc('>', out);
        } else {
            fprintf(out, "<td colspan=\"%u\"",
                    cell->colspan ? cell->colspan : 1);
            if (cell->rowspan > 1)
                fprintf(out, " rowspan=\"%u\"", cell->rowspan);
            fputc('>', out);
        }
        if (cell->children_len)
            html_cell_content(out, cell);
        else
            html_escape(out, (const char *)cell->text.data);
        fputs(end, out);
    }
}

static void html_block(FILE *out, const Block *b, size_t page, size_t index,
                       bool defer_close)
{
    char heading[3] = {'h', (char)('0' + (b->level > 0 && b->level <= 6 ? b->level : 1)), 0};
    const char *tag = b->kind == HEADING ? heading : b->kind == ITEM ? "li" :
                      b->kind == NOTE ? "aside" : b->kind == RECT ? "div" :
                      b->kind == TABLE_ROW ? (b->positioned ? "div" : "tr") : b->kind == PICTURE ? "img" : "p";
    fprintf(out, "<%s class=\"%s%s%sb%zu-%zu\"", tag, b->positioned ? "pos " : "",
            b->hidden ? "hidden " : "", b->positioned && b->kind == TABLE_ROW ? "row " : "",
            page, index);
    if (b->kind == NOTE && b->note_id)
        fprintf(out, " id=\"note-%u\"", b->note_id);
    if (b->decorative)
        fputs(" aria-hidden=\"true\"", out);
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
        html_row_cells(out, b);
    } else {
        html_text(out, b, page, index);
    }
    if (!defer_close)
        fprintf(out, "</%s>\n", tag);
}

typedef struct {
    const char *tag;
    unsigned id;
    bool in_li;
} HtmlList;

static void html_close_lists(FILE *out, HtmlList *stack, unsigned *len,
                             unsigned keep)
{
    while (*len > keep) {
        HtmlList top = stack[--*len];
        fprintf(out, "</%s>\n", top.tag);
        if (top.in_li)
            fputs("</li>\n", out);
    }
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
        bool table_open = false;
        HtmlList open_stack[10];
        unsigned open_len = 0;
        size_t leaf_count = 0;
        const Block **leaves = page_leaves(p, &leaf_count);
        for (size_t j = 0; j < leaf_count; ++j) {
            const Block *b = leaves[j];
            if (p->fixed && b->kind == NOTE)
                continue;
            bool defer_close = false;
            if (b->kind == ITEM) {
                if (table_open) {
                    fputs("</table>\n", out);
                    table_open = false;
                }
                unsigned level = b->level > 8 ? 8 : b->level;
                unsigned want = level + 1;
                html_close_lists(out, open_stack, &open_len, want);
                if (open_len == want && open_len &&
                    open_stack[open_len - 1].id != b->list_ref)
                    html_close_lists(out, open_stack, &open_len, want - 1);
                bool first_open = true;
                while (open_len < want) {
                    bool innermost = open_len == want - 1;
                    const char *tag = innermost && b->numbered ? "ol" : "ul";
                    fputc('<', out);
                    fputs(tag, out);
                    if (innermost && b->numbered && b->number > 1)
                        fprintf(out, " start=\"%u\"", b->number);
                    fputs(">\n", out);
                    open_stack[open_len] = (HtmlList){
                        .tag = tag,
                        .id = innermost ? b->list_ref : 0,
                        .in_li = first_open && open_len > 0};
                    first_open = false;
                    ++open_len;
                }
                const Block *next =
                    j + 1 < leaf_count ? leaves[j + 1] : NULL;
                defer_close = next && next->kind == ITEM &&
                              (next->level > 8 ? 8 : next->level) > level;
            } else {
                html_close_lists(out, open_stack, &open_len, 0);
                if (b->kind == TABLE_ROW && !b->positioned) {
                    if (!table_open) {
                        fputs("<table>\n", out);
                        table_open = true;
                    }
                } else if (table_open) {
                    fputs("</table>\n", out);
                    table_open = false;
                }
            }
            html_block(out, b, i, j, defer_close);
        }
        html_close_lists(out, open_stack, &open_len, 0);
        if (table_open)
            fputs("</table>\n", out);
        fputs("</section>\n", out);
        if (p->fixed)
            for (size_t j = 0; j < leaf_count; ++j)
                if (leaves[j]->kind == NOTE)
                    html_block(out, leaves[j], i, j, false);
        free(leaves);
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

static bool row_has_span(const Block *b)
{
    for (size_t i = 0; i < b->children_len; ++i)
        if (b->children[i].colspan > 1 || b->children[i].rowspan > 1 ||
            b->children[i].covered)
            return true;
    return false;
}

static bool row_join_text(const Block *b, Buffer *out)
{
    if (!b->children_len)
        return !b->text.len || append(out, b->text.data, b->text.len);
    bool first = true;
    for (size_t i = 0; i < b->children_len; ++i) {
        const Block *cell = &b->children[i];
        if (cell->covered)
            continue;
        if (!first && !puts_buf(out, "\t"))
            return false;
        first = false;
        if (cell->text.len) {
            if (!append(out, cell->text.data, cell->text.len))
                return false;
        } else if (!block_flat_text(cell, out)) {
            return false;
        }
    }
    return true;
}

static bool textual(FILE *out, Document *d, bool md)
{
    bool found = false;
    for (size_t i = 0; i < d->len; ++i) {
        const Page *p = &d->pages[i];
        if (i)
            fputs(md ? "\n---\n\n" : "\n\f\n", out);
        bool table = false;
        size_t leaf_count = 0;
        const Block **leaves = page_leaves(p, &leaf_count);
        if (p->len && !leaves)
            return failure(d, "out of memory arranging PDF text");
        Order *order = NULL;
        if (p->geometric && leaf_count) {
            order = malloc(leaf_count * sizeof(*order));
            if (!order) {
                free(leaves);
                return failure(d, "out of memory arranging PDF text");
            }
            for (size_t j = 0; j < leaf_count; ++j) {
                const Block *b = leaves[j];
                order[j] = (Order){b, (int)((b->y + b->size * .81) / 4), j};
            }
            qsort(order, leaf_count, sizeof(*order), reading_order);
        }
        int line_band = 0;
        bool line_started = false;
        for (size_t j = 0; j < leaf_count; ++j) {
            const Block *b = order ? order[j].b : leaves[j];
            if (md && !order && !table && b->kind == TABLE_ROW &&
                b->children_len) {
                bool spanned = false;
                for (size_t k = j; k < leaf_count &&
                                    leaves[k]->kind == TABLE_ROW; ++k)
                    if (row_has_span(leaves[k]))
                        spanned = true;
                if (spanned) {
                    fputs("<table>\n", out);
                    while (j < leaf_count &&
                           leaves[j]->kind == TABLE_ROW) {
                        fputs("<tr>", out);
                        html_row_cells(out, leaves[j]);
                        fputs("</tr>\n", out);
                        found = true;
                        ++j;
                    }
                    fputs("</table>\n\n", out);
                    --j;
                    continue;
                }
            }
            if (!order && b->kind == TABLE_ROW && b->children_len) {
                Buffer rowbuf = {0};
                if (!row_join_text(b, &rowbuf)) {
                    free(rowbuf.data);
                    free(order);
                    free(leaves);
                    return failure(d, "out of memory arranging table text");
                }
                if (rowbuf.len) {
                    found = true;
                    if (md) {
                        table_row(out, (const char *)rowbuf.data, !table);
                        table = true;
                    } else {
                        fprintf(out, "%s\n", (const char *)rowbuf.data);
                    }
                }
                free(rowbuf.data);
                continue;
            }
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
            if (b->kind == ITEM) {
                unsigned level = b->level > 8 ? 8 : b->level;
                for (unsigned k = 0; k < level * 2; ++k)
                    fputc(' ', out);
                Buffer label = {0};
                if (block_number_label(b, &label)) {
                    fprintf(out, "%s", label.data ? (const char *)label.data : "-");
                    fputs(b->numbered ? ". " : " ", out);
                }
                free(label.data);
            }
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
                if (r->bookmark_id && r->start == r->end)
                    continue;
                if (r->note_id && r->start == r->end) {
                    fprintf(out, "[%u]", r->note_ref ? r->note_ref : r->note_id);
                    continue;
                }
                md_inline(out, s + r->start, r->end - r->start, r->style, r->link);
            }
            fputs(b->kind == ITEM ? "\n" : "\n\n", out);
        }
        if (line_started)
            fputc('\n',out);
        free(order);
        free(leaves);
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

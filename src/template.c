#include "template.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ---- growable string buffer ---------------------------------------------- */
typedef struct { char *p; size_t len, cap; } Sb;

static void sb_init(Sb *b) { b->cap = 128; b->len = 0; b->p = malloc(b->cap); b->p[0] = 0; }
static void sb_putn(Sb *b, const char *s, size_t n) {
    if (b->len + n + 1 > b->cap) {
        while (b->len + n + 1 > b->cap) b->cap *= 2;
        b->p = realloc(b->p, b->cap);
    }
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = 0;
}
static void sb_puts(Sb *b, const char *s) { if (s) sb_putn(b, s, strlen(s)); }
static void sb_putc(Sb *b, char c) { sb_putn(b, &c, 1); }

/* ---- field lookup -------------------------------------------------------- */
static const char *field_value(const FieldSet *f, const char *name, int len) {
    for (int i = 0; i < f->n; i++)
        if ((int)strlen(f->names[i]) == len && strncmp(f->names[i], name, len) == 0)
            return f->values[i] ? f->values[i] : "";
    return "";
}
static int field_nonempty(const FieldSet *f, const char *name, int len) {
    const char *v = field_value(f, name, len);
    return v && v[0] != 0;
}

/* A parsed {{...}} tag. */
typedef struct {
    int kind;          /* 0 plain, 1 section '#', 2 inverted '^', 3 close '/' */
    const char *name;  /* tag name start */
    int nlen;          /* tag name length */
    const char *mod;   /* modifier ("type", "hint", ...) or NULL */
    int mlen;
    const char *after; /* pointer just past closing }} */
} Tag;

/* Parse a tag starting at `s` (which points at "{{"). Returns 0 on success. */
static int parse_tag(const char *s, const char *end, Tag *t) {
    if (s + 2 > end || s[0] != '{' || s[1] != '{') return -1;
    const char *p = s + 2;
    const char *close = NULL;
    for (const char *q = p; q + 1 < end; q++)
        if (q[0] == '}' && q[1] == '}') { close = q; break; }
    if (!close) return -1;
    t->after = close + 2;
    t->kind = 0; t->mod = NULL; t->mlen = 0;
    while (p < close && (*p == ' ' || *p == '\t')) p++;
    if (p < close && (*p == '#' || *p == '^' || *p == '/')) {
        t->kind = (*p == '#') ? 1 : (*p == '^') ? 2 : 3;
        p++;
    }
    /* trim leading spaces after sigil */
    while (p < close && (*p == ' ' || *p == '\t')) p++;
    const char *nameEnd = close;
    while (nameEnd > p && (nameEnd[-1] == ' ' || nameEnd[-1] == '\t')) nameEnd--;
    /* check for modifier "mod:Field" */
    const char *colon = NULL;
    for (const char *q = p; q < nameEnd; q++) if (*q == ':') { colon = q; break; }
    if (colon) {
        t->mod = p; t->mlen = (int)(colon - p);
        t->name = colon + 1; t->nlen = (int)(nameEnd - (colon + 1));
    } else {
        t->name = p; t->nlen = (int)(nameEnd - p);
    }
    return 0;
}

/* Find the matching {{/name}} for a section that opened at `s` (after its }}).
 * Returns pointer to the opening "{{" of the close tag, or NULL. */
static const char *find_close(const char *s, const char *end) {
    int depth = 1;
    const char *p = s;
    while (p + 1 < end) {
        if (p[0] == '{' && p[1] == '{') {
            Tag t;
            if (parse_tag(p, end, &t) == 0) {
                if (t.kind == 1 || t.kind == 2) depth++;
                else if (t.kind == 3) { depth--; if (depth == 0) return p; }
                p = t.after;
                continue;
            }
        }
        p++;
    }
    return NULL;
}

static void render_range(Sb *b, const char *s, const char *end,
                         const FieldSet *f, int is_answer, const char *frontside);

static void emit_value(Sb *b, const Tag *t, const FieldSet *f,
                       int is_answer, const char *frontside) {
    if (t->nlen == 9 && strncmp(t->name, "FrontSide", 9) == 0) {
        sb_puts(b, frontside ? frontside : "");
        return;
    }
    if (t->mod) {
        if (t->mlen == 4 && strncmp(t->mod, "type", 4) == 0) {
            /* hidden on the question, revealed on the answer */
            if (is_answer) sb_puts(b, field_value(f, t->name, t->nlen));
            return;
        }
        /* hint: and any other modifier -> treat as plain field */
    }
    sb_puts(b, field_value(f, t->name, t->nlen));
}

static void render_range(Sb *b, const char *s, const char *end,
                         const FieldSet *f, int is_answer, const char *frontside) {
    const char *p = s;
    while (p < end) {
        if (p + 1 < end && p[0] == '{' && p[1] == '{') {
            Tag t;
            if (parse_tag(p, end, &t) == 0) {
                if (t.kind == 1 || t.kind == 2) {     /* section */
                    const char *close = find_close(t.after, end);
                    const char *inner_end = close ? close : end;
                    Tag ct;
                    const char *resume = end;
                    if (close && parse_tag(close, end, &ct) == 0) resume = ct.after;
                    int ne = field_nonempty(f, t.name, t.nlen);
                    int show = (t.kind == 1) ? ne : !ne;
                    if (show)
                        render_range(b, t.after, inner_end, f, is_answer, frontside);
                    p = resume;
                    continue;
                } else if (t.kind == 0) {              /* substitution */
                    emit_value(b, &t, f, is_answer, frontside);
                    p = t.after;
                    continue;
                } else {                               /* stray close */
                    p = t.after;
                    continue;
                }
            }
        }
        sb_putc(b, *p);
        p++;
    }
}

/* ---- HTML -> plain text -------------------------------------------------- */
static void append_entity(Sb *b, const char *name, int len) {
    struct { const char *n; const char *v; } ents[] = {
        {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""},
        {"apos", "'"}, {"nbsp", " "}, {"#39", "'"},
    };
    for (size_t i = 0; i < sizeof(ents) / sizeof(ents[0]); i++)
        if ((int)strlen(ents[i].n) == len && strncmp(ents[i].n, name, len) == 0) {
            sb_puts(b, ents[i].v); return;
        }
    if (len > 1 && name[0] == '#') {
        long cp = (name[1] == 'x' || name[1] == 'X')
                      ? strtol(name + 2, NULL, 16) : strtol(name + 1, NULL, 10);
        /* encode codepoint as UTF-8 */
        if (cp < 0x80) sb_putc(b, (char)cp);
        else if (cp < 0x800) {
            sb_putc(b, (char)(0xC0 | (cp >> 6)));
            sb_putc(b, (char)(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            sb_putc(b, (char)(0xE0 | (cp >> 12)));
            sb_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
            sb_putc(b, (char)(0x80 | (cp & 0x3F)));
        } else {
            sb_putc(b, (char)(0xF0 | (cp >> 18)));
            sb_putc(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
            sb_putc(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
            sb_putc(b, (char)(0x80 | (cp & 0x3F)));
        }
        return;
    }
    /* unknown entity: emit verbatim */
    sb_putc(b, '&'); sb_putn(b, name, len); sb_putc(b, ';');
}

/* Returns 1 if the (lowercased) tag name triggers a line break. */
static int is_break_tag(const char *name, int len) {
    const char *brk[] = { "br", "/div", "/p", "/li", "/tr", "/h1", "/h2",
                          "/h3", "hr", "div", "p" };
    char buf[8];
    if (len >= (int)sizeof(buf)) return 0;
    for (int i = 0; i < len; i++) buf[i] = (char)tolower((unsigned char)name[i]);
    buf[len] = 0;
    for (size_t i = 0; i < sizeof(brk) / sizeof(brk[0]); i++)
        if (strcmp(buf, brk[i]) == 0) return 1;
    return 0;
}

/* Extract the first [sound:...] reference, strip all of them from `s`. */
static char *strip_sounds(char *s, char **sound_out) {
    char *first = NULL;
    char *r = s, *w = s;
    while (*r) {
        if (strncmp(r, "[sound:", 7) == 0) {
            char *cl = strchr(r + 7, ']');
            if (cl) {
                if (!first) {
                    int n = (int)(cl - (r + 7));
                    first = malloc(n + 1);
                    memcpy(first, r + 7, n);
                    first[n] = 0;
                }
                r = cl + 1;
                continue;
            }
        }
        *w++ = *r++;
    }
    *w = 0;
    if (sound_out) *sound_out = first; else free(first);
    return s;
}

static char *html_to_text(char *html, char **sound_out) {
    html = strip_sounds(html, sound_out);
    Sb b; sb_init(&b);
    const char *p = html;
    while (*p) {
        if (*p == '<') {
            const char *gt = strchr(p, '>');
            if (!gt) { sb_putc(&b, *p++); continue; }
            const char *n = p + 1;
            int nlen = 0;
            while (n + nlen < gt && n[nlen] != ' ' && n[nlen] != '/' &&
                   !(nlen && n[nlen] == '>')) nlen++;
            /* keep leading slash as part of name for closing tags */
            if (*(p + 1) == '/') { n = p + 1; nlen = 0;
                while (n + nlen < gt && n[nlen] != ' ' && n[nlen] != '>') nlen++; }
            if (is_break_tag(n, nlen)) sb_putc(&b, '\n');
            p = gt + 1;
            continue;
        }
        if (*p == '&') {
            const char *sc = strchr(p, ';');
            if (sc && sc - p <= 10) {
                append_entity(&b, p + 1, (int)(sc - (p + 1)));
                p = sc + 1;
                continue;
            }
        }
        sb_putc(&b, *p++);
    }
    /* collapse runs of blank lines and trim */
    Sb out; sb_init(&out);
    const char *q = b.p;
    int nl_run = 0, started = 0;
    for (; *q; q++) {
        if (*q == '\r') continue;
        if (*q == '\n') {
            nl_run++;
            continue;
        }
        if ((*q == ' ' || *q == '\t') && !started) continue; /* trim line start after nl */
        if (started && nl_run) {
            sb_putc(&out, '\n');
            if (nl_run > 1) sb_putc(&out, '\n');
        }
        nl_run = 0;
        started = 1;
        sb_putc(&out, *q);
    }
    /* trim trailing whitespace */
    while (out.len && (out.p[out.len - 1] == ' ' || out.p[out.len - 1] == '\n' ||
                       out.p[out.len - 1] == '\t'))
        out.p[--out.len] = 0;
    free(b.p);
    free(html);
    return out.p;
}

char *template_render(const char *tmpl, const FieldSet *fields,
                      int is_answer, const char *frontside, char **sound_out) {
    if (sound_out) *sound_out = NULL;
    if (!tmpl) { char *e = malloc(1); e[0] = 0; return e; }
    Sb b; sb_init(&b);
    render_range(&b, tmpl, tmpl + strlen(tmpl), fields, is_answer, frontside);
    return html_to_text(b.p, sound_out);
}

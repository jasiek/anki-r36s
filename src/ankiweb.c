#include "ankiweb.h"
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SVC "https://ankiweb.net/svc/shared"

/* ---- tiny protobuf wire reader ------------------------------------------- */
typedef struct { const unsigned char *p, *end; } Pb;

static int pb_varint(Pb *b, unsigned long long *out) {
    unsigned long long r = 0; int s = 0;
    while (b->p < b->end) {
        unsigned char x = *b->p++;
        r |= (unsigned long long)(x & 0x7f) << s;
        if (!(x & 0x80)) { *out = r; return 0; }
        s += 7;
        if (s > 63) return -1;
    }
    return -1;
}

/* Read one field header; returns 0 and sets field and wire, or -1 at end. */
static int pb_key(Pb *b, int *field, int *wire) {
    if (b->p >= b->end) return -1;
    unsigned long long k;
    if (pb_varint(b, &k)) return -1;
    *field = (int)(k >> 3);
    *wire = (int)(k & 7);
    return 0;
}

/* Skip a field of the given wire type. */
static int pb_skip(Pb *b, int wire) {
    unsigned long long v;
    switch (wire) {
        case 0: return pb_varint(b, &v);
        case 1: if (b->end - b->p < 8) return -1; b->p += 8; return 0;
        case 5: if (b->end - b->p < 4) return -1; b->p += 4; return 0;
        case 2:
            if (pb_varint(b, &v)) return -1;
            if ((unsigned long long)(b->end - b->p) < v) return -1;
            b->p += v; return 0;
        default: return -1;
    }
}

/* Parse one Deck sub-message [p,end). */
static int parse_deck(const unsigned char *p, const unsigned char *end, AwDeck *d) {
    Pb b = { p, end };
    memset(d, 0, sizeof *d);
    int field, wire;
    while (pb_key(&b, &field, &wire) == 0) {
        if (wire == 0) {
            unsigned long long v;
            if (pb_varint(&b, &v)) return -1;
            switch (field) {
                case 1: d->id = (long long)v; break;
                case 3: d->notes = (int)v; break;
                case 4: d->rating = (int)v; break;
                case 5: d->updated = (long long)v; break;
                default: break;
            }
        } else if (wire == 2) {
            unsigned long long len;
            if (pb_varint(&b, &len)) return -1;
            if ((unsigned long long)(b.end - b.p) < len) return -1;
            if (field == 2 && !d->title) {
                d->title = malloc(len + 1);
                memcpy(d->title, b.p, len);
                d->title[len] = 0;
            }
            b.p += len;
        } else if (pb_skip(&b, wire)) {
            return -1;
        }
    }
    return 0;
}

int ankiweb_search(const char *query, int max, AwResults *out,
                   char *errbuf, int errlen) {
    memset(out, 0, sizeof *out);
    char *q = net_url_escape(query ? query : "");
    if (!q) { if (errbuf) snprintf(errbuf, errlen, "out of memory"); return -1; }
    char url[1024];
    snprintf(url, sizeof url, "%s/list-decks?search=%s", SVC, q);
    free(q);

    char *body = NULL; size_t n = 0; long st = 0;
    /* test hook: ANKI_SEARCH_FILE serves a captured protobuf response offline */
    const char *fixture = getenv("ANKI_SEARCH_FILE");
    if (fixture && *fixture) {
        FILE *f = fopen(fixture, "rb");
        if (f) {
            fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
            body = malloc(sz + 1); n = fread(body, 1, sz, f); body[n] = 0;
            fclose(f); st = 200;
        }
    }
    if (!body) {
        char neterr[256] = {0};
        if (net_get(url, &body, &n, &st, neterr, sizeof neterr) != 0) {
            if (errbuf) snprintf(errbuf, errlen, "network error: %s", neterr);
            return -1;
        }
    }
    if (st != 200) {
        if (errbuf) snprintf(errbuf, errlen, "server returned %ld%s%.*s", st,
                             n ? ": " : "", n > 100 ? 100 : (int)n, body ? body : "");
        free(body);
        return -1;
    }

    /* top level: repeated field 1 (LEN) = Deck */
    Pb b = { (const unsigned char *)body, (const unsigned char *)body + n };
    int cap = 0, field, wire;
    while (pb_key(&b, &field, &wire) == 0) {
        if (field == 1 && wire == 2) {
            unsigned long long len;
            if (pb_varint(&b, &len)) break;
            if ((unsigned long long)(b.end - b.p) < len) break;
            if (out->n < max) {
                if (out->n == cap) { cap = cap ? cap * 2 : 32;
                    out->items = realloc(out->items, cap * sizeof(AwDeck)); }
                if (parse_deck(b.p, b.p + len, &out->items[out->n]) == 0 &&
                    out->items[out->n].title)
                    out->n++;
            } else {
                out->truncated = 1;
            }
            b.p += len;
        } else if (pb_skip(&b, wire)) {
            break;
        }
    }
    free(body);
    return 0;
}

void awresults_free(AwResults *r) {
    for (int i = 0; i < r->n; i++) free(r->items[i].title);
    free(r->items);
    memset(r, 0, sizeof *r);
}

int ankiweb_download(long long id, long long now_unixsec, const char *dest_path,
                     char *errbuf, int errlen) {
    char url[512];
    snprintf(url, sizeof url, "%s/download-deck/%lld?t=%lld", SVC, id, now_unixsec);

    char *body = NULL; size_t n = 0; long st = 0;
    char neterr[256] = {0};
    if (net_get(url, &body, &n, &st, neterr, sizeof neterr) != 0) {
        if (errbuf) snprintf(errbuf, errlen, "network error: %s", neterr);
        return -1;
    }
    /* A real package is a zip: it must start with the "PK" local-file magic. */
    int is_zip = (n > 4 && body[0] == 'P' && body[1] == 'K');
    if (st != 200 || !is_zip) {
        /* surface the server's plain-text message (quota / login notice) */
        char msg[200] = {0};
        int m = (int)(n < sizeof(msg) - 1 ? n : sizeof(msg) - 1);
        if (body) memcpy(msg, body, m);
        for (int i = 0; i < m; i++) if (msg[i] == '\n' || msg[i] == '\r') msg[i] = ' ';
        if (errbuf) {
            if (m > 0) snprintf(errbuf, errlen, "%s", msg);
            else snprintf(errbuf, errlen, "download failed (HTTP %ld)", st);
        }
        free(body);
        return -1;
    }
    FILE *f = fopen(dest_path, "wb");
    if (!f) { if (errbuf) snprintf(errbuf, errlen, "cannot write %s", dest_path);
              free(body); return -1; }
    size_t w = fwrite(body, 1, n, f);
    fclose(f);
    free(body);
    if (w != n) { if (errbuf) snprintf(errbuf, errlen, "short write to %s", dest_path);
                  return -1; }
    return 0;
}

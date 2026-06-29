#ifndef ANKIWEB_H
#define ANKIWEB_H

/*
 * Minimal client for AnkiWeb's shared-deck service. This talks to the
 * undocumented endpoints the ankiweb.net website itself uses:
 *
 *   GET /svc/shared/list-decks?search=<q>          -> protobuf list of decks
 *   GET /svc/shared/download-deck/<id>?t=<key>     -> the .apkg bytes
 *
 * Search works anonymously (rate-limited per IP). Download is NOT usable
 * anonymously: the `t` parameter is a per-deck `downloadKey` that AnkiWeb only
 * exposes through its browser SPA's data layer, so ankiweb_download() is kept
 * for a future signed-in flow but is not wired into the UI today (the app shows
 * the deck's ankiweb.net URL to open on a computer instead).
 */

typedef struct {
    long long id;
    char     *title;
    int       notes;     /* number of notes/cards (best effort) */
    int       rating;    /* number of ratings   (best effort)  */
    long long updated;   /* unix time of last update (best effort) */
} AwDeck;

typedef struct {
    AwDeck *items;
    int     n;
    int     truncated;   /* 1 if more results existed than were kept */
} AwResults;

/* Search shared decks. Returns 0 on success (fill `out`), -1 on failure
 * (message in errbuf). `max` caps how many results are kept. */
int  ankiweb_search(const char *query, int max, AwResults *out,
                    char *errbuf, int errlen);
void awresults_free(AwResults *r);

/* Download deck `id` to `dest_path`. `now_unixsec` is the current time (used as
 * the request's cache-busting token). Returns 0 on success; on failure writes
 * the server's message (e.g. the rate-limit notice) to errbuf. */
int  ankiweb_download(long long id, long long now_unixsec, const char *dest_path,
                      char *errbuf, int errlen);

#endif /* ANKIWEB_H */

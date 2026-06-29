#include "net.h"
#include <curl/curl.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define USER_AGENT "anki-r36s/1.0 (+https://portmaster.games)"

int net_init(void) {
    return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK ? 0 : -1;
}

void net_cleanup(void) { curl_global_cleanup(); }

typedef struct { char *p; size_t len, cap; } Buf;

static size_t on_data(void *ptr, size_t size, size_t nmemb, void *ud) {
    Buf *b = ud;
    size_t n = size * nmemb;
    if (b->len + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap : 4096;
        while (b->len + n + 1 > nc) nc *= 2;
        char *np = realloc(b->p, nc);
        if (!np) return 0;          /* abort transfer */
        b->p = np; b->cap = nc;
    }
    memcpy(b->p + b->len, ptr, n);
    b->len += n;
    b->p[b->len] = 0;
    return n;
}

int net_get(const char *url, char **out, size_t *outlen, long *http_status,
            char *errbuf, int errlen) {
    if (out) *out = NULL;
    if (outlen) *outlen = 0;
    if (http_status) *http_status = 0;

    CURL *c = curl_easy_init();
    if (!c) { if (errbuf) snprintf(errbuf, errlen, "curl init failed"); return -1; }

    Buf b = {0};
    char curlerr[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &b);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, USER_AGENT);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 45L);
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");  /* allow gzip */
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, curlerr);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    const char *cacert = getenv("ANKI_CACERT");
    if (cacert && *cacert) curl_easy_setopt(c, CURLOPT_CAINFO, cacert);

    CURLcode rc = curl_easy_perform(c);
    if (rc != CURLE_OK) {
        if (errbuf) snprintf(errbuf, errlen, "%s",
                             curlerr[0] ? curlerr : curl_easy_strerror(rc));
        free(b.p);
        curl_easy_cleanup(c);
        return -1;
    }
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(c);

    if (http_status) *http_status = status;
    if (out) *out = b.p; else free(b.p);
    if (outlen) *outlen = b.len;
    return 0;
}

char *net_url_escape(const char *s) {
    CURL *c = curl_easy_init();
    char *e = curl_easy_escape(c, s, 0);
    char *r = e ? strdup(e) : NULL;
    if (e) curl_free(e);
    if (c) curl_easy_cleanup(c);
    return r;
}

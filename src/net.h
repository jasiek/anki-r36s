#ifndef NET_H
#define NET_H

#include <stddef.h>

/* One-time global init / teardown (wraps curl_global_init). */
int  net_init(void);
void net_cleanup(void);

/*
 * HTTP GET `url` into a freshly-malloc'd buffer (caller frees *out).
 * Returns 0 if the request completed (any HTTP status); the status code is
 * written to *http_status and the body is always captured (so callers can read
 * an error page). Returns -1 on a transport-level failure, with a message in
 * errbuf. If the env var ANKI_CACERT is set it is used as the CA bundle.
 */
int net_get(const char *url, char **out, size_t *outlen, long *http_status,
            char *errbuf, int errlen);

/* URL-encode `s` for use in a query string. Caller frees. */
char *net_url_escape(const char *s);

#endif /* NET_H */

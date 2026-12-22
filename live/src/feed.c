#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "feed.h"

struct Feed { HINTERNET session, conn; char *buf; size_t cap, len; };

double now_ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return 1000.0 * (double)t.QuadPart / (double)f.QuadPart;
}

static Feed *open_host(const wchar_t *host)
{
    Feed *f = calloc(1, sizeof *f);
    if (!f) return NULL;
    f->session = WinHttpOpen(L"Mozilla/5.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    if (f->session) {
        DWORD gz = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(f->session, WINHTTP_OPTION_DECOMPRESSION, &gz, sizeof gz);
        WinHttpSetTimeouts(f->session, 5000, 5000, 5000, 10000);
        f->conn = WinHttpConnect(f->session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    }
    if (!f->conn) { feed_close(f); return NULL; }
    return f;
}

Feed *feed_open(void) { return open_host(L"query1.finance.yahoo.com"); }

void feed_close(Feed *f)
{
    if (!f) return;
    if (f->conn) WinHttpCloseHandle(f->conn);
    if (f->session) WinHttpCloseHandle(f->session);
    free(f->buf);
    free(f);
}

static int http_get(Feed *f, const wchar_t *path)
{
    int result = -1;
    size_t len = 0;
    DWORD status = 0, sz = sizeof status, got;
    HINTERNET q = WinHttpOpenRequest(f->conn, L"GET", path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE);
    if (!q) return -1;
    if (!WinHttpSendRequest(q, NULL, 0, NULL, 0, 0, 0) || !WinHttpReceiveResponse(q, NULL)) goto done;
    WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &sz, NULL);
    /* Read to the end even on an error status so the connection can be reused. */
    for (;;) {
        if (f->cap - len < 65536) {
            size_t cap = f->cap ? f->cap * 2 : 1 << 20;
            char *b = cap > (64u << 20) ? NULL : realloc(f->buf, cap);
            if (!b) goto done;
            f->buf = b; f->cap = cap;
        }
        if (!WinHttpReadData(q, f->buf + len, (DWORD)(f->cap - len - 1), &got)) goto done;
        if (!got) break;
        len += got;
    }
    f->buf[len] = 0;
    f->len = len;
    result = status == 200 ? 0 : (int)status;
done:
    WinHttpCloseHandle(q);
    return result;
}

/* ---- parsing: a targeted scan of Yahoo's fixed response shape ---- */

static double num_after(const char *s, const char *key)
{
    const char *p = strstr(s, key);
    return p ? strtod(p + strlen(key), NULL) : 0;
}

/* Next value of a JSON number array, or 0 for null; leaves *p on the next one. */
static double next_value(const char **p)
{
    char *e;
    double v = 0;
    if (!*p) return 0;
    if (!strncmp(*p, "null", 4)) *p += 4;
    else { v = strtod(*p, &e); *p = e; }
    *p += **p == ',';
    return v;
}

int chart_parse(const char *json, int bar_seconds, Chart *c)
{
    static const char *const keys[4] = { "\"open\":[", "\"high\":[", "\"low\":[", "\"volume\":[" };
    const char *col[4] = {0};
    c->n = 0;
    c->name[0] = 0;
    c->price = num_after(json, "\"regularMarketPrice\":");
    c->change_pct = num_after(json, "\"regularMarketChangePercent\":");
    c->price_time = (long long)num_after(json, "\"regularMarketTime\":");
    const char *p = strstr(json, "\"shortName\":\"");
    if (p) {
        p += 13;
        size_t i = 0;
        while (*p && *p != '"' && i < sizeof c->name - 1) {
            char ch = *p++;
            if (ch == '\\' && *p == 'u' && strlen(p) > 4) {       /* & is & */
                char hex[5] = { p[1], p[2], p[3], p[4], 0 };
                long u = strtol(hex, NULL, 16);
                ch = u >= 32 && u < 127 ? (char)u : '?';
                p += 5;
            } else if (ch == '\\' && *p) ch = *p++;
            c->name[i++] = (unsigned char)ch < 32 ? ' ' : ch;
        }
        c->name[i] = 0;
    }
    const char *t = strstr(json, "\"timestamp\":["), *q = strstr(json, "\"close\":[");
    if (!t || !q || c->price <= 0) return -1;
    t += 13; q += 9;
    for (int k = 0; c->full && k < 4; k++) {
        col[k] = strstr(json, keys[k]);
        if (!col[k]) return -1;
        col[k] += strlen(keys[k]);
    }
    while (*t && *t != ']' && *q && *q != ']') {
        char *te, *qe;
        long long ts = strtoll(t, &te, 10);
        double v = 0, x[4] = {0};
        for (int k = 0; c->full && k < 4; k++) x[k] = next_value(&col[k]);
        if (te == t) return -1;
        if (!strncmp(q, "null", 4)) qe = (char *)q + 4;
        else { v = strtod(q, &qe); if (qe == q) return -1; }
        /* Yahoo appends the live quote as an unaligned bar, and the bar that
         * contains it is still forming. Keep only bars that have closed. */
        int closed = bar_seconds >= 86400 || (ts % bar_seconds == 0 && ts + bar_seconds <= c->price_time);
        if (v > 0 && closed && c->n < MAX_BARS && (!c->n || ts > c->t[c->n - 1])) {
            c->t[c->n] = ts;
            if (c->full) {
                c->o[c->n] = x[0]; c->h[c->n] = x[1]; c->l[c->n] = x[2]; c->v[c->n] = x[3];
            }
            c->c[c->n++] = v;
        }
        t = te + (*te == ',');
        q = qe + (*qe == ',');
    }
    return 0;
}

int feed_chart(Feed *f, const char *symbol, const char *range, const char *interval,
               Chart *out, double *net_ms, double *parse_ms)
{
    char esc[64];
    wchar_t path[256];
    size_t k = 0;
    for (const char *s = symbol; *s && k < sizeof esc - 4; s++) {
        if (*s == '^') { memcpy(esc + k, "%5E", 3); k += 3; }
        else esc[k++] = *s;
    }
    esc[k] = 0;
    swprintf(path, 256, L"/v8/finance/chart/%hs?interval=%hs&range=%hs", esc, interval, range);
    double t0 = now_ms();
    int rc = http_get(f, path);
    double t1 = now_ms();
    if (net_ms) *net_ms = t1 - t0;
    if (rc) return rc;
    rc = chart_parse(f->buf, strcmp(interval, "1d") ? 60 : 86400, out);
    if (parse_ms) *parse_ms = now_ms() - t1;
    return rc;
}

int feed_download(const char *host, const char *path, char **out, size_t *len)
{
    wchar_t h[128], p[256];
    *out = NULL;
    if (swprintf(h, 128, L"%hs", host) < 0 || swprintf(p, 256, L"%hs", path) < 0) return -1;
    Feed *f = open_host(h);
    if (!f) return -1;
    int rc = http_get(f, p);
    if (!rc) {
        *out = f->buf;
        *len = f->len;
        f->buf = NULL;
    }
    feed_close(f);
    return rc;
}

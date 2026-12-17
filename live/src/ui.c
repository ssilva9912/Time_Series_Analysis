#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"

#define STATE_CAP (256 * 1024)

static const UiApi *api;
static int ui_port;

static void send_all(SOCKET s, const char *b, size_t n)
{
    while (n) {
        int k = send(s, b, n > 65536 ? 65536 : (int)n, 0);
        if (k <= 0) return;
        b += k;
        n -= k;
    }
}

static void reply(SOCKET s, const char *status, const char *type, const char *body, size_t n)
{
    char h[512];
    int k = snprintf(h, sizeof h,
        "HTTP/1.1 %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %zu\r\n"
        "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n"
        "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; "
        "script-src 'unsafe-inline'; connect-src 'self'; img-src data:; frame-ancestors 'none'\r\n\r\n",
        status, type, n);
    send_all(s, h, k);
    send_all(s, body, n);
}

static void reply_text(SOCKET s, const char *status, const char *msg)
{
    reply(s, status, "text/plain", msg, strlen(msg));
}

static int hex(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10
         : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Reads ?symbol=... from the request target. */
static void query_symbol(const char *q, char *out, size_t cap)
{
    size_t n = 0;
    q = strstr(q, "?symbol=");
    for (q = q ? q + 8 : ""; *q && *q != '&' && n < cap - 1; q++) {
        if (*q == '%' && hex(q[1]) >= 0 && hex(q[2]) >= 0) {
            out[n++] = (char)(hex(q[1]) * 16 + hex(q[2]));
            q += 2;
        } else out[n++] = *q;
    }
    out[n] = 0;
}

/* Only pages we served may talk to us: checking Host stops other sites that point
 * their own name at 127.0.0.1. */
static int host_ok(const char *req)
{
    char a[64], b[64];
    snprintf(a, sizeof a, "\r\nHost: 127.0.0.1:%d\r\n", ui_port);
    snprintf(b, sizeof b, "\r\nHost: localhost:%d\r\n", ui_port);
    return strstr(req, a) || strstr(req, b);
}

static unsigned __stdcall handle(void *arg)
{
    SOCKET s = (SOCKET)(uintptr_t)arg;
    char req[8192], method[8], target[256], sym[32];
    int n = 0, k;
    DWORD timeout = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof timeout);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof timeout);
    req[0] = 0;
    while (n < (int)sizeof req - 1 && (k = recv(s, req + n, sizeof req - 1 - n, 0)) > 0) {
        n += k;
        req[n] = 0;
        if (strstr(req, "\r\n\r\n")) break;
    }
    if (!strstr(req, "\r\n\r\n") || sscanf(req, "%7s %255s", method, target) != 2) goto done;
    if (!host_ok(req)) { reply_text(s, "403 Forbidden", "Wrong host."); goto done; }
    query_symbol(target, sym, sizeof sym);

    if (!strcmp(method, "GET") && !strcmp(target, "/")) {
        HRSRC r = FindResourceA(NULL, "PAGE", (LPCSTR)RT_RCDATA);
        HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
        if (g) reply(s, "200 OK", "text/html", LockResource(g), SizeofResource(NULL, r));
        else reply_text(s, "500 Internal Server Error", "The page is missing from this build.");
    } else if (!strcmp(method, "GET") && !strncmp(target, "/api/state", 10)) {
        char *buf = malloc(STATE_CAP);
        if (buf) reply(s, "200 OK", "application/json", buf, api->state(sym, buf, STATE_CAP));
        free(buf);
    } else if (!strcmp(method, "POST") && strstr(req, "\r\nX-TSA: 1\r\n")) {
        /* Another site cannot send a custom header here without our permission. */
        const char *err = NULL;
        if (!strncmp(target, "/api/add?", 9)) err = api->add(sym);
        else if (!strncmp(target, "/api/remove?", 12)) api->remove(sym);
        else { reply_text(s, "404 Not Found", "Not found."); goto done; }
        reply_text(s, err ? "400 Bad Request" : "200 OK", err ? err : "ok");
    } else reply_text(s, "404 Not Found", "Not found.");
done:
    shutdown(s, SD_SEND);
    closesocket(s);
    return 0;
}

int ui_serve(int port, int open_browser, const UiApi *a, volatile long *stop)
{
    WSADATA wsa;
    char url[64];
    BOOL yes = TRUE;
    struct sockaddr_in addr = {0};
    api = a;
    ui_port = port;
    if (WSAStartup(MAKEWORD(2, 2), &wsa)) return 1;
    SOCKET ls = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&yes, sizeof yes);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);     /* this computer only */
    if (ls == INVALID_SOCKET || bind(ls, (struct sockaddr *)&addr, sizeof addr) || listen(ls, 16)) {
        printf("Port %d is not available. Is the dashboard already running? Try --port %d.\n", port, port + 1);
        WSACleanup();
        return 1;
    }
    snprintf(url, sizeof url, "http://127.0.0.1:%d/", port);
    printf("Dashboard: %s\nCtrl+C to quit.\n", url);
    fflush(stdout);
    if (open_browser) ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
    while (!*stop) {
        fd_set fds;
        struct timeval tv = { 0, 250000 };
        FD_ZERO(&fds);
        FD_SET(ls, &fds);
        if (select(0, &fds, NULL, NULL, &tv) <= 0) continue;
        SOCKET s = accept(ls, NULL, NULL);
        if (s == INVALID_SOCKET) continue;
        HANDLE th = (HANDLE)_beginthreadex(NULL, 0, handle, (void *)(uintptr_t)s, 0, NULL);
        if (th) CloseHandle(th);
        else closesocket(s);
    }
    closesocket(ls);
    return 0;
}

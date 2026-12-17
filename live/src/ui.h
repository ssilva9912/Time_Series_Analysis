/* Local dashboard: a tiny HTTP server on 127.0.0.1 that serves one page and its data. */
#ifndef UI_H
#define UI_H
#include <stddef.h>

typedef struct {
    /* Writes JSON for all symbols, with chart data for the selected one. Returns its length. */
    size_t (*state)(const char *selected, char *buf, size_t cap);
    const char *(*add)(const char *symbol);     /* NULL on success, else a message */
    void (*remove)(const char *symbol);
} UiApi;

/* Runs until *stop is set. Returns 0, or 1 if the port could not be opened. */
int ui_serve(int port, int open_browser, const UiApi *api, volatile long *stop);
#endif

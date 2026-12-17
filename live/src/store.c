#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "store.h"

#define HEADER "time,open,high,low,close,volume"

int store_load(const char *path, Bar **out)
{
    char line[256];
    int n = 0, cap = 0;
    Bar *b = NULL;
    *out = NULL;
    FILE *f = fopen(path, "r");
    if (!f) return errno == ENOENT ? 0 : -1;
    if (!fgets(line, sizeof line, f) || strncmp(line, HEADER, strlen(HEADER))) goto bad;
    while (fgets(line, sizeof line, f)) {
        Bar x;
        char end;
        if (n == cap) {
            cap = cap ? cap * 2 : 16384;
            Bar *nb = realloc(b, cap * sizeof *b);
            if (!nb) goto bad;
            b = nb;
        }
        if (sscanf(line, "%lld,%lf,%lf,%lf,%lf,%lf%c", &x.t, &x.o, &x.h, &x.l, &x.c, &x.v, &end) != 7 ||
            end != '\n' || !(x.c > 0) || (n && x.t <= b[n - 1].t)) goto bad;
        b[n++] = x;
    }
    if (ferror(f)) goto bad;
    fclose(f);
    *out = b;
    return n;
bad:
    fclose(f);
    free(b);
    return -1;
}

static int put(FILE *f, const Bar *b)
{
    return fprintf(f, "%lld,%.9g,%.9g,%.9g,%.9g,%.0f\n", b->t, b->o, b->h, b->l, b->c, b->v) > 0;
}

int store_merge(const char *path, const Bar *add, int n, int *total, int *differs)
{
    char tmp[MAX_PATH + 8];
    Bar *old;
    int m = store_load(path, &old), i = 0, j = 0, added = 0, ok;
    *total = m;
    *differs = 0;
    if (m < 0) return -1;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) { free(old); return -1; }
    ok = fprintf(f, HEADER "\n") > 0;
    while (ok && (i < m || j < n)) {
        if (j == n || (i < m && old[i].t < add[j].t)) ok = put(f, &old[i++]);
        else if (i == m || add[j].t < old[i].t) { ok = put(f, &add[j++]); added++; }
        else {
            *differs += fabs(old[i].c / add[j].c - 1) > 1e-6;
            ok = put(f, &old[i++]);
            j++;
        }
    }
    free(old);
    if (fclose(f)) ok = 0;
    if (ok && added) ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    else remove(tmp);
    if (!ok) { remove(tmp); return -1; }
    *total = m + added;
    return added;
}

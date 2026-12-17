/* Minute bars on disk: one CSV per symbol, sorted, one row per minute. */
#ifndef STORE_H
#define STORE_H

typedef struct { long long t; double o, h, l, c, v; } Bar;   /* t: bar open, unix seconds */

/* Reads a whole file. Returns the bar count, 0 if there is no file yet, or -1 if
 * it cannot be read or is damaged. The caller frees *out. */
int store_load(const char *path, Bar **out);

/* Adds the bars that path does not have yet, filling holes as well as appending.
 * Stored bars are never changed; *differs counts closes that no longer match.
 * The file is replaced in one step, so a crash cannot leave half a file.
 * Returns the number added, or -1 on failure with the file left as it was. */
int store_merge(const char *path, const Bar *add, int n, int *total, int *differs);
#endif

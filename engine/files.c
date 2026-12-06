/* files.c - listing content files (files.h). */
#include "files.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#endif

enum { MAX_FILES = 4096 };
static char *s_name[MAX_FILES];
static int   s_names;

char *eng_trim(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    for (char *e = s + strlen(s); e > s && isspace((unsigned char)e[-1]); *--e = 0) {}
    return s;
}

static void add(const char *name, const char *ext)
{
    size_t n = strlen(name), m = strlen(ext);
    if (n <= m || strcmp(name + n - m, ext) || s_names >= MAX_FILES) return;
    char *copy = malloc(n + 1);
    if (copy) s_name[s_names++] = memcpy(copy, name, n + 1);
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

void eng_each_file(const char *dir, const char *ext, void (*fn)(const char *path))
{
    char path[1024];
    s_names = 0;
#if defined(_WIN32)
    WIN32_FIND_DATAA fd;
    snprintf(path, sizeof path, "%s/*%s", dir, ext);
    HANDLE h = FindFirstFileA(path, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do add(fd.cFileName, ext); while (FindNextFileA(h, &fd));
        FindClose(h);
    }
#else
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d))) add(e->d_name, ext);
    if (d) closedir(d);
#endif
    qsort(s_name, (size_t)s_names, sizeof s_name[0], by_name);
    for (int i = 0; i < s_names; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, s_name[i]);
        free(s_name[i]);
        fn(path);
    }
}

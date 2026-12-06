/* files.h - what every loader of content files shares. */
#pragma once
#include <stdbool.h>

/* Calls fn for each file of `dir` whose name ends with `ext` (".team"), in the
 * order of their names, whatever the operating system lists. */
void  eng_each_file(const char *dir, const char *ext, void (*fn)(const char *path));
char *eng_trim(char *s);                                /* without the spaces around it, in place */

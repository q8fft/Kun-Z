/* progress.c - a content tournament left half way (it has no passwords).
 *
 *   --saves DIR    where they are kept; the game with a window keeps them in `saves`
 *                  beside itself, the headless one keeps none without this option
 *
 * DIR/<tournament key>.save is text: the round to play, the player's team, and a
 * league's table (league.c). It is written when a round begins, after the first, and
 * goes when the tournament is over. The title menu offers it (setup.c).
 */
#include "kunz_extras.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir(p, 0777)
#endif

static char s_dir[1024];
static bool s_set;

bool progress_dir(const char *dir)
{
    s_set = true;
    return snprintf(s_dir, sizeof s_dir, "%s", dir) < (int)sizeof s_dir;
}

static bool path(char *out, size_t size, const char *key)
{
#if defined(KUNZ_WINDOWED) && defined(_WIN32)
    if (!s_set) {
        char *exe = NULL;
        s_set = true;
        if (!_get_pgmptr(&exe) && exe) {
            snprintf(s_dir, sizeof s_dir, "%s", exe);
            char *end = strrchr(s_dir, '\\');
            snprintf(end ? end + 1 : s_dir, 8, "saves");
        }
    }
#endif
    return s_dir[0] && snprintf(out, size, "%s/%s.save", s_dir, key) < (int)size;
}

void progress_save(const char *key, int round, const char *team)
{
    char p[1100];
    if (!path(p, sizeof p, key)) return;
    make_dir(s_dir);
    FILE *f = fopen(p, "w");
    if (!f) { fprintf(stderr, "saves: cannot write %s\n", p); return; }
    fprintf(f, "round %d\nteam %s\n", round + 1, team[0] ? team : "-");
    if (league_on()) league_write(f);
    fclose(f);
}

void progress_clear(const char *key)
{
    char p[1100];
    if (path(p, sizeof p, key)) remove(p);
}

/* The round to go on with (from 0), or 0 when there is none. With `table`, a league's
 * numbers are read into the table that stands. */
int progress_load(const char *key, int rounds, char team[32], bool table)
{
    char p[1100];
    int round = 0;
    FILE *f = path(p, sizeof p, key) ? fopen(p, "r") : NULL;
    if (!f) return 0;
    if (fscanf(f, "round %d team %31s ", &round, team) != 2 || round < 2 || round > rounds) round = 1;
    else if (!strcmp(team, "-")) team[0] = 0;
    if (table && round > 1 && !league_read(f, round - 1)) round = 1;
    fclose(f);
    return round - 1;
}

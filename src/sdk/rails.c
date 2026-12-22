/* What the game's map files say of the world, for rail.*, place.* and item.*: the rails its records follow (a dragon's
   way, a patrol's, a trolley's), its named places, and what its chests hold and its stands sell, from
   <data>/zonai/rails.txt, places.txt and finds.txt (tools/gen/world.py, from the player's own installed game). As authored: whether something is on its rail now, only the running game knows.
   Read once as the SDK installs, never changed after: any thread. */
#include "sdk_int.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
    ID = 24,  /* a rail's: up to 20 digits */
    ROW = 160 /* a point's line at most */
};

typedef struct {
    const char *id, *actors; /* into the file's text: actors " A B " */
    int closed, first, points;
} Rail;

typedef struct {
    const char *id, *kind, *name; /* into the file's text */
    float at[3];
} Place;

static Rail *rail;
static const char **point; /* the points' lines, rail after rail */
static Place *place;
static const char **find, **rank, **start; /* finds.txt's lines, without their "I ", "R " and "Q " */
static int nrails, npoints, nplaces, nfinds, nranks, nstarts;

static int lines_of(const char *t) {
    int n = 1;
    for (; *t; t++) {
        n += *t == '\n';
    }
    return n;
}

/* "R <id> <0|1> <actor> ...": 1, or 0 when it is not one */
static int add_rail(char *line, Rail *r) {
    char *id = line + 2;
    char *closed = strchr(id, ' ');
    if (!closed || closed - id >= ID || (closed[1] != '0' && closed[1] != '1') || closed[2] != ' ') {
        return 0;
    }
    *closed = 0;
    *r = (Rail){.id = id, .actors = closed + 3, .closed = closed[1] == '1', .first = npoints};
    return 1;
}

/* three numbers, or nine */
static int point_line(const char *line) {
    int n = 0;
    while (*line) {
        char *end = NULL;
        const float v = strtof(line, &end);
        if (end == line || (*end && *end != ' ') || !isfinite(v)) {
            return 0;
        }
        n++;
        line = *end ? end + 1 : end;
    }
    return n == 3 || n == 9;
}

int rails_load(const char *path) {
    char *t = zn_file_text(path, 0); /* (kept: the names and rows point into it; one an install) */
    nrails = npoints = 0;
    if (!t) {
        return -1;
    }
    const size_t most = (size_t)lines_of(t);
    rail = calloc(most, sizeof *rail);
    point = calloc(most, sizeof *point);
    int whole = rail && point;
    for (char *save = NULL, *line = strtok_r(t, "\n", &save); line && whole; line = strtok_r(NULL, "\n", &save)) {
        if (line[0] == 'R' && line[1] == ' ') {
            whole = add_rail(line, &rail[nrails]);
            nrails += whole;
        } else {
            whole = nrails > 0 && strlen(line) < ROW && point_line(line);
            if (whole) {
                point[npoints++] = line;
                rail[nrails - 1].points++;
            }
        }
    }
    if (!whole) { /* not ours, or cut short: none rather than half */
        nrails = npoints = 0;
    }
    return whole ? nrails : -1;
}

int places_load(const char *path) {
    char *t = zn_file_text(path, 0);
    nplaces = 0;
    if (!t) {
        return -1;
    }
    place = calloc((size_t)lines_of(t), sizeof *place);
    int whole = place != NULL;
    for (char *save = NULL, *line = strtok_r(t, "\n", &save); line && whole; line = strtok_r(NULL, "\n", &save)) {
        char *f[6] = {line};
        int n = 1;
        for (char *p = line; *p && n < 6; p++) {
            if (*p == '\t') {
                *p = 0;
                f[n++] = p + 1;
            }
        }
        whole = n == 6 && strlen(f[0]) < SDK_NAME && strlen(f[1]) < SDK_NAME && strlen(f[5]) < SDK_LINE;
        if (whole) {
            Place *q = &place[nplaces++];
            *q = (Place){.id = f[0], .kind = f[1], .name = f[5]};
            for (int k = 0; k < 3; k++) {
                q->at[k] = strtof(f[2 + k], NULL);
                whole &= isfinite(q->at[k]) != 0;
            }
        }
    }
    if (!whole) {
        nplaces = 0;
    }
    return whole ? nplaces : -1;
}

int finds_load(const char *path) {
    char *t = zn_file_text(path, 0);
    nfinds = nranks = nstarts = 0;
    if (!t) {
        return -1;
    }
    const size_t most = (size_t)lines_of(t);
    find = calloc(most, sizeof *find);
    rank = calloc(most, sizeof *rank);
    start = calloc(most, sizeof *start);
    int whole = find && rank && start;
    for (char *save = NULL, *line = strtok_r(t, "\n", &save); line && whole; line = strtok_r(NULL, "\n", &save)) {
        whole = line[0] && strchr("IRQ", line[0]) && line[1] == ' ' && strlen(line) < ROW * 2;
        if (whole && line[0] == 'I') {
            find[nfinds++] = line + 2;
        } else if (whole && line[0] == 'R') {
            rank[nranks++] = line + 2;
        } else if (whole) {
            start[nstarts++] = line + 2;
        }
    }
    if (!whole) {
        nfinds = nranks = nstarts = 0;
    }
    return whole ? nfinds : -1;
}

/* ---- the natives ---- */
/* rows put on a page as long as they fit: 1, or 0 when this one does not */
static int row_in(char *rows, size_t *used, const char *row) {
    const size_t n = strlen(row);
    if (*used + n + 2 > SDK_TEXT) {
        return 0;
    }
    memcpy(rows + *used, row, n);
    rows[*used + n] = '\n';
    *used += n + 1;
    rows[*used] = 0;
    return 1;
}

int sdk_item_places(const char *item, int first, int *next, char *rows) {
    const size_t n = item ? strlen(item) : 0;
    const int open = n && item[n - 1] == '*'; /* "Armor_*": all that begin so */
    size_t used = 0;
    rows[0] = 0;
    *next = -1;
    for (int i = first; n && first >= 0 && i < nfinds; i++) {
        if (strncmp(find[i], item, open ? n - 1 : n) != 0 || (!open && find[i][n] != ' ')) {
            continue;
        }
        if (!row_in(rows, &used, find[i])) {
            *next = i;
            break;
        }
    }
    return used > 0;
}

int sdk_item_ranks(const char *item, char *rows) {
    const size_t n = item ? strlen(item) : 0;
    size_t used = 0;
    rows[0] = 0;
    for (int i = 0; n && i < nranks; i++) {
        for (const char *p = rank[i]; (p = strstr(p, item)) != NULL; p += n) {
            if ((p == rank[i] || p[-1] == ' ') && (!p[n] || p[n] == ' ') && row_in(rows, &used, rank[i])) {
                for (char *c = rows; *c; c++) {
                    *c = *c == ' ' ? '\n' : *c; /* one a line */
                }
                return 1;
            }
        }
    }
    return 0;
}

static int names_actor(const Rail *r, const char *actor) {
    const size_t n = strlen(actor);
    for (const char *p = r->actors; n && (p = strstr(p, actor)) != NULL; p += n) {
        if ((p == r->actors || p[-1] == ' ') && (!p[n] || p[n] == ' ')) {
            return 1;
        }
    }
    return 0;
}

static const Rail *rail_named(const char *id) {
    for (int i = 0; id && i < nrails; i++) {
        if (strcmp(rail[i].id, id) == 0) {
            return &rail[i];
        }
    }
    return NULL;
}

int sdk_rail_find(const char *actor, int index, char *id, int *points, int *closed) {
    id[0] = 0;
    *points = *closed = 0;
    for (int i = 0; actor && index >= 0 && i < nrails; i++) {
        if (names_actor(&rail[i], actor) && !index--) {
            snprintf(id, SDK_NAME, "%s", rail[i].id);
            *points = rail[i].points;
            *closed = rail[i].closed;
            return 1;
        }
    }
    return 0;
}

int sdk_rail_points(const char *id, int first, int *next, char *rows) {
    const Rail *r = rail_named(id);
    size_t used = 0;
    rows[0] = 0;
    *next = -1;
    if (!r || first < 0 || first >= r->points) {
        return 0;
    }
    int i = first;
    for (; i < r->points; i++) {
        if (!row_in(rows, &used, point[r->first + i])) {
            break;
        }
    }
    *next = i < r->points ? i : -1;
    return 1;
}

static int place_out(const Place *q, char *id, float *at, char *name) {
    snprintf(id, SDK_NAME, "%s", q->id);
    memcpy(at, q->at, sizeof q->at);
    snprintf(name, SDK_LINE, "%s", q->name);
    return 1;
}

int sdk_place_near(const char *kind, const float *xyz, float radius, char *id, float *at, char *name) {
    const Place *best = NULL;
    float least = radius;
    id[0] = name[0] = 0;
    at[0] = at[1] = at[2] = NAN;
    for (int i = 0; kind && i < nplaces; i++) {
        const float d = hypotf(place[i].at[0] - xyz[0], place[i].at[2] - xyz[2]);
        if ((!*kind || strcmp(place[i].kind, kind) == 0) && d <= least && (!best || d < least)) {
            best = &place[i];
            least = d;
        }
    }
    return best ? place_out(best, id, at, name) : 0;
}

int sdk_place_find(const char *id, char *kind, float *at, char *name) {
    kind[0] = name[0] = 0;
    at[0] = at[1] = at[2] = NAN;
    for (int i = 0; id && i < nplaces; i++) {
        if (strcmp(place[i].id, id) == 0) {
            char same[SDK_NAME];
            snprintf(kind, SDK_NAME, "%s", place[i].kind);
            return place_out(&place[i], same, at, name);
        }
    }
    return 0;
}

int sdk_quest_start(const char *id, char *who, float *at, int *layer) {
    const size_t n = id ? strlen(id) : 0;
    who[0] = 0;
    *layer = 0;
    at[0] = at[1] = at[2] = NAN;
    for (int i = 0; n && i < nstarts; i++) {
        if (strncmp(start[i], id, n) == 0 && start[i][n] == ' ') { /* "<quest> <who> x y z layer" */
            return sscanf(start[i] + n, " %63s %f %f %f %d", who, &at[0], &at[1], &at[2], layer) == 5;
        }
    }
    return 0;
}

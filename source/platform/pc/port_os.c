// port_os.h's folder listing, the same on every system.
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "port_os.h"

struct PortDir {
    struct PortDirent *names;
    int n, at;
};

static int by_name(const void *a, const void *b) {
    const char *x = ((const struct PortDirent *)a)->d_name, *y = ((const struct PortDirent *)b)->d_name;
    int c = strcasecmp(x, y);
    return c ? c : strcmp(x, y);
}

PortDir *port_opendir(const char *dir) {
    DIR *d = opendir(dir);
    struct dirent *e;
    PortDir *p;
    int cap = 0;
    if (!d)
        return NULL;
    p = calloc(1, sizeof(*p));
    while (p && (e = readdir(d))) {
        if (p->n == cap) {
            struct PortDirent *more = realloc(p->names, (size_t)(cap = cap ? cap * 2 : 32) * sizeof(*more));
            if (!more)
                break;
            p->names = more;
        }
        if ((p->names[p->n].d_name = strdup(e->d_name)))
            p->n++;
    }
    closedir(d);
    if (p && p->n)
        qsort(p->names, p->n, sizeof(p->names[0]), by_name);
    return p;
}

struct PortDirent *port_readdir(PortDir *d) {
    return d->at < d->n ? &d->names[d->at++] : NULL;
}

void port_rewinddir(PortDir *d) {
    d->at = 0;
}

void port_closedir(PortDir *d) {
    while (d->n)
        free(d->names[--d->n].d_name);
    free(d->names);
    free(d);
}

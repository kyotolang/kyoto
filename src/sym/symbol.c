#include <internal/sym/symbol.h>

#include <stdlib.h>
#include <string.h>

#include <internal/global/global.h>
#include <internal/util/util.h>

int findglob(char *s) {
    for (int i = 0; i < Globs; i++) {
        if (*s == *Gsym[i].name && !strcmp(s, Gsym[i].name))
            return i;
    }
    return -1;
}

int newglob(void) {
    int p;

    if ((p = Globs++) >= NSYMBOLS) {
        fatalf("too many global symbols: %d", Globs);
    }

    return p;
}

int addglob(char *name) {
    int y;

    if ((y = findglob(name)) != -1)
        return y;

    y = newglob();
    Gsym[y].name = strdup(name);
    return y;
}

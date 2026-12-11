#ifndef NOILCONF_MAIN_H
#define NOILCONF_MAIN_H

#include <stddef.h>

#define DEFAULT_CONFIG "/etc/noil/conf/index.conf"

struct packages {
	char **names;
	size_t count;
};

/* Read the index and all includes before making any package changes. */
void read_config(const char *path, struct packages *packages);

#endif

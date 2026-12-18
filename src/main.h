#ifndef NOILCONF_MAIN_H
#define NOILCONF_MAIN_H

#include <stddef.h>
#include "settings.h"

#define DEFAULT_CONFIG "/etc/noil/conf/index.conf"

struct packages {
	struct settings settings;
	char **names;
	size_t count;
	const char *explain;
	char *origin;
	size_t line, column;
	int verbose, format, json;
};

int valid_package(const char *name);

/* Read the index and all includes before making any package changes. */
void read_config(const char *path, struct packages *packages);

#endif

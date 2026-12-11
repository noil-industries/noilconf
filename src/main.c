#define _POSIX_C_SOURCE 200809L
#include "main.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void usage(FILE *out)
{
	fputs("Usage: noilconf [check|apply] [FILE]\n"
	      "  check  Validate the configuration and list its packages (default).\n"
	      "  apply  Install the requested packages with noilpm.\n"
	      "Default file: " DEFAULT_CONFIG "\n", out);
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "--help")) {
		usage(stdout);
		return 0;
	}
	const char *action = argc > 1 ? argv[1] : "check";
	int apply = !strcmp(action, "apply");
	if (argc > 3 || (!apply && strcmp(action, "check"))) {
		usage(stderr);
		return 2;
	}

	struct packages packages = {0};
	read_config(argc == 3 ? argv[2] : DEFAULT_CONFIG, &packages);
	if (apply && packages.count) {
		char **args = calloc(packages.count + 3, sizeof(*args));
		if (!args) {
			perror("noilconf: allocating arguments");
			return 1;
		}
		args[0] = "noilpm";
		args[1] = "ensure";
		memcpy(args + 2, packages.names, packages.count * sizeof(*args));
		execvp(args[0], args);
		fprintf(stderr, "noilconf: running noilpm: %s\n", strerror(errno));
		free(args);
		return 1;
	}
	for (size_t i = 0; i < packages.count; i++) {
		puts(packages.names[i]);
		free(packages.names[i]);
	}
	free(packages.names);
	return fflush(stdout) == EOF || ferror(stdout);
}

#define _POSIX_C_SOURCE 200809L
#include "main.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define VERSION "0.5.0-dev"

static void usage(FILE *out)
{
	fputs("Usage: noilconf [OPTIONS] [COMMAND [FILE]]\n"
	      "       noilconf [OPTIONS] explain PACKAGE [FILE]\n"
	      "  check    Validate packages and system settings (default)\n"
	      "  fmt      Print a formatted copy of the selected file\n"
	      "  plan     Preview package and system changes\n"
	      "  status   Compare packages and saved settings\n"
	      "  apply    Install missing packages and save settings\n"
	      "  init     Create a starter file without overwriting one\n"
	      "  explain  Show where a package was first requested\n"
	      "      --json     JSON for check, explain, plan or status\n"
	      "  -v, --verbose  Trace files and actions on stderr\n"
	      "  -q, --quiet    Suppress normal output, keep errors\n"
	      "  -h, --help     Show this help\n"
	      "      --version  Show the version\n"
	      "Default file: " DEFAULT_CONFIG "\n"
	      "Exit: 0 success, 1 error, 2 usage, 3 unmet request or no match.\n", out);
}

static int init_config(const char *path)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
	if (fd < 0) {
		fprintf(stderr, "noilconf: %s: %s\n", path, strerror(errno));
		return 1;
	}
	FILE *file = fdopen(fd, "w");
	if (!file) {
		perror("noilconf: opening starter file");
		close(fd);
		unlink(path);
		return 1;
	}
	int result = fputs("# Run noilconf check before applying changes.\n"
		"VERSION = 1\nPACKAGES = [\n    \"nano\",\n    \"vim\",\n]\n\n"
		"# INCLUDE_OPTIONAL \"profiles/work.conf\"\n", file);
	if (fclose(file) != 0 || result == EOF) {
		fprintf(stderr, "noilconf: could not write %s\n", path);
		unlink(path);
		return 1;
	}
	printf("Created %s\n", path);
	return 0;
}

int run_pm(const char *action, const struct packages *packages)
{
	const char *command = !strcmp(action, "apply") ? "ensure" : action;
	if (!packages->count && !strcmp(command, "ensure"))
		return 0;
	char **args = calloc(packages->count + 4, sizeof(*args));
	if (!args) {
		perror("noilconf: allocating arguments");
		return 1;
	}
	args[0] = "noilpm";
	args[1] = (char *)command;
	size_t offset = 2;
	if (packages->json)
		args[offset++] = "--json";
	memcpy(args + offset, packages->names, packages->count * sizeof(*args));
	if (packages->verbose)
		fprintf(stderr, "noilconf: running noilpm %s\n", command);
	execvp(args[0], args);
	fprintf(stderr, "noilconf: running noilpm %s: %s\n", command, strerror(errno));
	free(args);
	return 1;
}

void json_string(const char *text)
{
	putchar('"');
	for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
		if (*p == '"' || *p == '\\')
			putchar('\\');
		if (*p < 32)
			printf("\\u%04x", (unsigned)*p);
		else
			putchar(*p);
	}
	putchar('"');
}

static int execute(const char *action, const char *path, struct packages *packages)
{
	if (!strcmp(action, "init")) {
		if (packages->verbose)
			fprintf(stderr, "noilconf: creating %s\n", path);
		return init_config(path);
	}
	read_config(path, packages);
	if (packages->verbose)
		fprintf(stderr, "noilconf: %zu distinct packages\n", packages->count);
	if (packages->format)
		return 0;
	if (!strcmp(action, "check")) {
		if (packages->json)
			fputs("{\"version\":1,\"packages\":[", stdout);
		for (size_t i = 0; i < packages->count; i++) {
			if (packages->json) {
				if (i)
					putchar(',');
				json_string(packages->names[i]);
			} else {
				puts(packages->names[i]);
			}
		}
		if (packages->json)
			putchar(']');
		if (packages->settings.enabled) {
			if (packages->json)
				fputs(",\"system\":", stdout);
			print_settings(&packages->settings, packages->json);
		}
		if (packages->json)
			puts("}");
		return 0;
	}
	if (packages->explain) {
		if (!packages->origin) {
			fprintf(stderr, "noilconf: %s is not requested\n", packages->explain);
			return 3;
		}
		if (packages->json) {
			fputs("{\"package\":", stdout);
			json_string(packages->explain);
			fputs(",\"file\":", stdout);
			json_string(packages->origin);
			printf(",\"line\":%zu,\"column\":%zu}\n", packages->line, packages->column);
			return 0;
		}
		printf("%s %s:%zu:%zu\n", packages->explain, packages->origin,
			packages->line, packages->column);
		return 0;
	}
	if (packages->settings.enabled)
		return system_action(action, packages);
	return run_pm(action, packages);
}

int main(int argc, char **argv)
{
	if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
		usage(stdout);
		return 0;
	}
	if (argc == 2 && !strcmp(argv[1], "--version")) {
		puts("noilconf " VERSION);
		return 0;
	}

	struct packages packages = {0};
	const char *args[3];
	int count = 0, quiet = 0, options = 1;
	for (int i = 1; i < argc; i++) {
		const char *arg = argv[i];
		if (options && !strcmp(arg, "--"))
			options = 0;
		else if (options && !strcmp(arg, "--json"))
			packages.json = 1;
		else if (options && (!strcmp(arg, "-v") || !strcmp(arg, "--verbose")))
			packages.verbose = 1;
		else if (options && (!strcmp(arg, "-q") || !strcmp(arg, "--quiet")))
			quiet = 1;
		else if ((options && *arg == '-') || count == 3)
			goto invalid;
		else
			args[count++] = arg;
	}
	if (quiet && (packages.verbose || packages.json))
		goto invalid;
	const char *action = count ? args[0] : "check";
	packages.format = !strcmp(action, "fmt");
	if (packages.json && (packages.format || !strcmp(action, "apply") || !strcmp(action, "init")))
		goto invalid;
	int file = 1;
	if (!strcmp(action, "explain")) {
		if (count < 2 || !valid_package(args[1]))
			goto invalid;
		packages.explain = args[1];
		file = 2;
	} else if (count > 2 || (!packages.format && strcmp(action, "check") && strcmp(action, "apply") &&
		   strcmp(action, "init") && strcmp(action, "plan") && strcmp(action, "status"))) {
		goto invalid;
	}
	const char *path = count > file ? args[file] : DEFAULT_CONFIG;
	if (quiet && !freopen("/dev/null", "w", stdout)) {
		perror("noilconf: suppressing output");
		return 1;
	}
	int result = execute(action, path, &packages);
	for (size_t i = 0; i < packages.count; i++)
		free(packages.names[i]);
	free(packages.names);
	free(packages.origin);
	free_settings(&packages.settings);
	if (fflush(stdout) == EOF || ferror(stdout))
		return 1;
	return result;

invalid:
	usage(stderr);
	return 2;
}

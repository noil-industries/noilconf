#define _POSIX_C_SOURCE 200809L
#include "main.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct source {
	const char *path;
	size_t line;
	struct stat file;
	const struct source *parent;
};

static void error(const struct source *source, const char *message)
{
	fprintf(stderr, "noilconf: %s:%zu: %s\n", source->path, source->line,
		message);
	exit(EXIT_FAILURE);
}

static void file_error(const char *path)
{
	fprintf(stderr, "noilconf: %s: %s\n", path, strerror(errno));
	exit(EXIT_FAILURE);
}

static char *skip_space(char *s)
{
	while (isspace((unsigned char)*s))
		s++;
	return s;
}

static void add_package(const struct source *source, struct packages *packages,
	char *name)
{
	const char *first = "abcdefghijklmnopqrstuvwxyz0123456789";
	const char *allowed = "abcdefghijklmnopqrstuvwxyz0123456789.+_-";
	name = skip_space(name);
	size_t len = strlen(name);
	while (len && isspace((unsigned char)name[len - 1]))
		name[--len] = '\0';
	if (!len || len > 80 || !strchr(first, *name) || name[strspn(name, allowed)])
		error(source, "invalid package name");
	for (size_t i = 0; i < packages->count; i++)
		if (!strcmp(packages->names[i], name))
			return;
	char **names = realloc(packages->names, (packages->count + 1) * sizeof(*names));
	if (!names || !(names[packages->count] = strdup(name)))
		file_error("allocating package list");
	packages->names = names;
	packages->count++;
}

static void parse_packages(const struct source *source, struct packages *packages,
	char *value)
{
	if (!*skip_space(value))
		return;
	char *comma;
	do {
		comma = strchr(value, ',');
		if (comma)
			*comma = '\0';
		add_package(source, packages, value);
		if (comma)
			value = comma + 1;
	} while (comma);
}

static void read_file(struct source *source, struct packages *packages);

static void include_file(struct source *source, struct packages *packages,
	const char *name)
{
	if (!*name)
		error(source, "empty INCLUDE path");
	const char *slash = strrchr(source->path, '/');
	size_t prefix = *name != '/' && slash ? (size_t)(slash + 1 - source->path) : 0;
	char *path = malloc(prefix + strlen(name) + 1);
	if (!path)
		file_error("allocating include path");
	memcpy(path, source->path, prefix);
	strcpy(path + prefix, name);
	struct source child = { .path = path, .parent = source };
	read_file(&child, packages);
	free(path);
}

static void parse_line(struct source *source, struct packages *packages, char *line)
{
	char *s = skip_space(line);
	if (!*s || *s == '#')
		return;
	int include = !strncmp(s, "INCLUDE", 7) && isspace((unsigned char)s[7]);
	if (include) {
		s = skip_space(s + 7);
	} else if (!strncmp(s, "PACKAGES", 8)) {
		s = skip_space(s + 8);
		if (*s != '=')
			error(source, "expected '=' after PACKAGES");
		s = skip_space(s + 1);
	} else {
		error(source, "expected PACKAGES or INCLUDE");
	}
	if (*s != '"')
		error(source, "expected a double-quoted value");
	char *value = s + 1;
	char *end = strchr(value, '"');
	if (!end)
		error(source, "missing closing quote");
	*end = '\0';
	s = skip_space(end + 1);
	if (*s && *s != '#')
		error(source, "unexpected text after quoted value");
	if (include)
		include_file(source, packages, value);
	else
		parse_packages(source, packages, value);
}

static void read_file(struct source *source, struct packages *packages)
{
	int fd = open(source->path, O_RDONLY | O_NONBLOCK);
	if (fd < 0 || fstat(fd, &source->file) < 0)
		file_error(source->path);
	if (!S_ISREG(source->file.st_mode))
		error(source, "expected a regular configuration file");
	unsigned depth = 0;
	for (const struct source *p = source->parent; p; p = p->parent) {
		if (p->file.st_dev == source->file.st_dev && p->file.st_ino == source->file.st_ino)
			error(source->parent, "INCLUDE cycle");
		if (++depth >= 64)
			error(source->parent, "INCLUDE nesting exceeds 64 files");
	}
	FILE *file = fdopen(fd, "r");
	if (!file)
		file_error(source->path);
	char *line = NULL;
	size_t capacity = 0;
	ssize_t n;
	while ((n = getline(&line, &capacity, file)) >= 0) {
		source->line++;
		if (memchr(line, '\0', (size_t)n))
			error(source, "unexpected NUL byte");
		parse_line(source, packages, line);
	}
	if (!feof(file) || ferror(file) || fclose(file) != 0)
		file_error(source->path);
	free(line);
}

void read_config(const char *path, struct packages *packages)
{
	struct source source = { .path = path };
	read_file(&source, packages);
}

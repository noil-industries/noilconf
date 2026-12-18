#define _POSIX_C_SOURCE 200809L
#include "main.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
	MAX_LINE = 65536,
	MAX_BYTES = 4 * 1024 * 1024,
	MAX_FILES = 1024,
	MAX_DEPTH = 64,
	MAX_PACKAGES = 4096
};

struct parser {
	struct packages *packages;
	const char *seen[2 * MAX_PACKAGES];
	char line[MAX_LINE + 1];
	size_t bytes, files, root_bytes;
	FILE *formatted;
};

struct source {
	const char *path;
	size_t line, column;
	int optional, directive;
	enum key key;
	enum { OUTSIDE, ITEM, SEPARATOR } array;
	size_t opening_line, opening_column;
	char *text;
	struct stat file;
	const struct source *parent;
};

static void print_text(const char *text, size_t limit)
{
	for (size_t i = 0; text[i]; i++) {
		if (i == limit) {
			fputs("...", stderr);
			break;
		}
		unsigned char c = (unsigned char)text[i];
		if (c < 32 || c == 127)
			fprintf(stderr, "\\x%02x", (unsigned)c);
		else
			fputc(c, stderr);
	}
}

static void location(const struct source *source)
{
	print_text(source->path, SIZE_MAX);
	if (source->line)
		fprintf(stderr, ":%zu:%zu", source->line, source->column);
}

static void error(const struct source *source, const char *message, const char *value)
{
	fputs("noilconf: ", stderr);
	location(source);
	fprintf(stderr, ": %s", message);
	if (value) {
		fputs(" '", stderr);
		print_text(value, 96);
		fputc('\'', stderr);
	}
	fputc('\n', stderr);
	for (const struct source *p = source->parent; p; p = p->parent) {
		fputs("  included from ", stderr);
		location(p);
		fputc('\n', stderr);
	}
	exit(EXIT_FAILURE);
}

static void syntax(struct source *source, const char *at, const char *message)
{
	source->column = (size_t)(at - source->text) + 1;
	error(source, message, at);
}

static char *skip_space(char *s)
{
	while (isspace((unsigned char)*s))
		s++;
	return s;
}

int valid_package(const char *name)
{
	const char *first = "abcdefghijklmnopqrstuvwxyz0123456789";
	const char *allowed = "abcdefghijklmnopqrstuvwxyz0123456789.+_-";
	return *name && strlen(name) <= 80 && strchr(first, *name) &&
		!name[strspn(name, allowed)];
}

static void add_package(struct source *source, struct parser *parser, char *name)
{
	name = skip_space(name);
	size_t len = strlen(name);
	while (len && isspace((unsigned char)name[len - 1]))
		name[--len] = '\0';
	if (!valid_package(name))
		syntax(source, name, "invalid package name");

	/* FNV-1a with linear probing. The table is at most half full. */
	uint32_t hash = 2166136261u;
	for (size_t i = 0; i < len; i++)
		hash = (hash ^ (unsigned char)name[i]) * 16777619u;
	size_t slots = sizeof(parser->seen) / sizeof(parser->seen[0]);
	size_t slot = hash % slots;
	while (parser->seen[slot]) {
		if (!strcmp(parser->seen[slot], name))
			return;
		slot = (slot + 1) % slots;
	}
	struct packages *packages = parser->packages;
	if (packages->count == MAX_PACKAGES)
		syntax(source, name, "more than 4096 distinct packages");
	char *copy = strdup(name);
	if (!copy)
		error(source, strerror(errno), NULL);
	if (packages->explain && !strcmp(packages->explain, name)) {
		packages->origin = strdup(source->path);
		if (!packages->origin)
			error(source, strerror(errno), NULL);
		packages->line = source->line;
		packages->column = (size_t)(name - source->text) + 1;
	}
	parser->seen[slot] = copy;
	packages->names[packages->count++] = copy;
}

static void parse_packages(struct source *source, struct parser *parser, char *value,
	FILE *out)
{
	if (!*skip_space(value))
		return;
	char *comma;
	do {
		comma = strchr(value, ',');
		if (comma)
			*comma = '\0';
		add_package(source, parser, value);
		if (out)
			fprintf(out, "%s%s", skip_space(value), comma ? ", " : "");
		if (comma)
			value = comma + 1;
	} while (comma);
}

static void read_file(struct source *source, struct parser *parser);

static void include_file(struct source *source, struct parser *parser,
	const char *name, int optional)
{
	if (!*name)
		syntax(source, name, "empty INCLUDE path");
	const char *slash = strrchr(source->path, '/');
	size_t prefix = *name != '/' && slash ? (size_t)(slash + 1 - source->path) : 0;
	char *path = malloc(prefix + strlen(name) + 1);
	if (!path)
		error(source, strerror(errno), NULL);
	memcpy(path, source->path, prefix);
	strcpy(path + prefix, name);
	struct source child = { .path = path, .parent = source, .optional = optional };
	read_file(&child, parser);
	free(path);
}

static void finish_line(struct source *source, FILE *out, char *s)
{
	s = skip_space(s);
	if (*s && *s != '#')
		syntax(source, s, "unexpected text after value");
	if (out)
		fprintf(out, "%s%s\n", *s ? " " : "", s);
}

static void setting_value(struct source *source, struct parser *parser, char *value)
{
	const char *why = add_setting(&parser->packages->settings, source->key, value);
	if (why)
		syntax(source, value, why);
}

/* The comma and closing bracket may arrive on a later physical line. */
static void parse_array(struct source *source, struct parser *parser, char *s,
	FILE *out, int wrote)
{
	for (;;) {
		s = skip_space(s);
		if (!*s || *s == '#') {
			if (wrote)
				finish_line(source, out, s);
			else if (out && *s)
				fprintf(out, "    %s\n", s);
			return;
		}
		if (*s == ']') {
			source->array = OUTSIDE;
			if (out)
				fputs(wrote ? "\n]" : "]", out);
			finish_line(source, out, s + 1);
			return;
		}
		if (source->array == SEPARATOR) {
			if (*s != ',')
				syntax(source, s, "expected ',' or ']'");
			source->array = ITEM;
			s++;
			continue;
		}
		if (*s != '"')
			syntax(source, s, "expected a quoted array item");
		s++;
		char *end = strchr(s, '"');
		if (!end)
			syntax(source, s - 1, "missing closing quote");
		*end = '\0';
		if (source->key == KEY_COUNT) {
			if (!valid_package(s))
				syntax(source, s, "invalid package name");
			add_package(source, parser, s);
		} else {
			setting_value(source, parser, s);
		}
		if (out)
			fprintf(out, "%s    \"%s\",", wrote ? "\n" : "", s);
		wrote = 1;
		source->array = SEPARATOR;
		s = end + 1;
	}
}

static void parse_line(struct source *source, struct parser *parser)
{
	FILE *out = source->parent ? NULL : parser->formatted;
	char *s = skip_space(source->text);
	if (!*s || *s == '#') {
		if (out)
			fprintf(out, "%s%s\n", *s && source->array ? "    " : "", s);
		return;
	}
	if (source->array != OUTSIDE) {
		parse_array(source, parser, s, out, 0);
		return;
	}
	source->column = (size_t)(s - source->text) + 1;
	source->key = KEY_COUNT;
	size_t word = strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ_");
	for (int k = 0; k < KEY_COUNT; k++) {
		if (strlen(keys[k]) == word && !strncmp(keys[k], s, word)) {
			source->key = k;
			parser->packages->settings.enabled = 1;
			parser->packages->settings.fields[k].present = 1;
			break;
		}
	}
	const char *key = source->key == KEY_COUNT ? "PACKAGES" : keys[source->key];
	int optional = !strncmp(s, "INCLUDE_OPTIONAL", 16) && isspace((unsigned char)s[16]);
	int include = optional || (!strncmp(s, "INCLUDE", 7) && isspace((unsigned char)s[7]));
	int version = !strncmp(s, "VERSION", 7);
	if (version && source->directive)
		syntax(source, s, "VERSION must be the first directive");
	source->directive = 1;
	if (include) {
		s = skip_space(s + (optional ? 16 : 7));
	} else if (version || !strncmp(s, key, strlen(key))) {
		s = skip_space(s + (version ? 7 : strlen(key)));
		if (*s != '=')
			syntax(source, s, "expected '=' after directive");
		s = skip_space(s + 1);
		if (version) {
			if (*s != '1' || (s[1] && !isspace((unsigned char)s[1]) && s[1] != '#'))
				syntax(source, s, "unsupported configuration version");
			if (out)
				fputs("VERSION = 1", out);
			finish_line(source, out, s + 1);
			return;
		}
		if (*s == '[') {
			if (source->key < SERVICES)
				syntax(source, s, "expected a double-quoted string");
			source->array = ITEM;
			source->opening_line = source->line;
			source->opening_column = (size_t)(s - source->text) + 1;
			if (out)
				fprintf(out, "%s = [", key);
			parse_array(source, parser, s + 1, out, 1);
			return;
		}
		if (source->key >= SERVICES && source->key < KEY_COUNT)
			syntax(source, s, "expected an array");
	} else {
		syntax(source, s, "unknown directive");
	}
	if (*s != '"')
		syntax(source, s, "expected a double-quoted value");
	char *value = s + 1;
	char *end = strchr(value, '"');
	if (!end)
		syntax(source, s, "missing closing quote");
	*end = '\0';
	s = skip_space(end + 1);
	if (*s && *s != '#')
		syntax(source, s, "unexpected text after quoted value");
	if (include) {
		if (out)
			fprintf(out, "%s \"%s\"", optional ? "INCLUDE_OPTIONAL" : "INCLUDE", value);
		finish_line(source, out, s);
		include_file(source, parser, value, optional);
	} else if (source->key != KEY_COUNT) {
		setting_value(source, parser, value);
		if (out)
			fprintf(out, "%s = \"%s\"", key, value);
		finish_line(source, out, s);
	} else {
		if (out)
			fputs("PACKAGES = \"", out);
		parse_packages(source, parser, value, out);
		if (out)
			fputc('"', out);
		finish_line(source, out, s);
	}
}

static void read_file(struct source *source, struct parser *parser)
{
	unsigned depth = 0;
	for (const struct source *p = source->parent; p; p = p->parent)
		if (++depth >= MAX_DEPTH)
			error(source->parent, "INCLUDE nesting exceeds 64 files", source->path);
	if (++parser->files > MAX_FILES)
		error(source->parent, "more than 1024 configuration files", source->path);
	if (parser->packages->verbose) {
		fputs("noilconf: reading ", stderr);
		location(source);
		fputc('\n', stderr);
	}
	int fd = open(source->path, O_RDONLY | O_NONBLOCK);
	if (fd < 0 && source->optional && errno == ENOENT)
		return;
	if (fd < 0 || fstat(fd, &source->file) < 0)
		error(source, strerror(errno), NULL);
	if (!S_ISREG(source->file.st_mode))
		error(source, "expected a regular configuration file", NULL);
	for (const struct source *p = source->parent; p; p = p->parent)
		if (p->file.st_dev == source->file.st_dev && p->file.st_ino == source->file.st_ino)
			error(source->parent, "INCLUDE cycle", source->path);

	FILE *file = fdopen(fd, "r");
	if (!file)
		error(source, strerror(errno), NULL);
	/* INCLUDE copies its path and consumes the entire line before recursing. */
	source->text = parser->line;
	size_t len = 0;
	int c;
	while ((c = getc(file)) != EOF) {
		if (!source->parent)
			parser->root_bytes++;
		if (!len)
			source->line++;
		source->column = len + 1;
		if (++parser->bytes > MAX_BYTES)
			error(source, "configuration exceeds 4 MiB", NULL);
		if (!c)
			error(source, "unexpected NUL byte", NULL);
		if (c == '\n') {
			source->text[len] = '\0';
			parse_line(source, parser);
			len = 0;
		} else {
			if (len == MAX_LINE)
				error(source, "line exceeds 65536 bytes", NULL);
			source->text[len++] = (char)c;
		}
	}
	if (ferror(file) || fclose(file) != 0)
		error(source, strerror(errno), NULL);
	if (len) {
		source->text[len] = '\0';
		parse_line(source, parser);
	}
	if (source->array != OUTSIDE) {
		source->line = source->opening_line;
		source->column = source->opening_column;
		error(source, "missing closing ']'", NULL);
	}
}

void read_config(const char *path, struct packages *packages)
{
	struct source source = { .path = path };
	struct parser *parser = calloc(1, sizeof(*parser));
	packages->names = calloc(MAX_PACKAGES, sizeof(*packages->names));
	if (!parser || !packages->names)
		error(&source, "cannot allocate package list", NULL);
	parser->packages = packages;
	/* Delay output until the entire include tree has passed validation. */
	char *text = NULL;
	size_t length = 0;
	if (packages->format) {
		parser->formatted = open_memstream(&text, &length);
		if (!parser->formatted)
			error(&source, strerror(errno), NULL);
	}
	read_file(&source, parser);
	const char *why = validate_settings(&packages->settings);
	if (why) {
		source.line = 0;
		error(&source, why, NULL);
	}
	if (parser->formatted) {
		if (ferror(parser->formatted) || fclose(parser->formatted))
			error(&source, "cannot format configuration", NULL);
		if (length + (parser->bytes - parser->root_bytes) > MAX_BYTES)
			error(&source, "formatted configuration exceeds 4 MiB", NULL);
		size_t start = 0;
		for (size_t i = 0; i < length; i++) {
			if (text[i] == '\n')
				start = i + 1;
			else if (i - start >= MAX_LINE)
				error(&source, "formatted line exceeds 65536 bytes", NULL);
		}
		if (length && fwrite(text, 1, length, stdout) != length)
			error(&source, "cannot write configuration", NULL);
		free(text);
	}
	free(parser);
}

#define _POSIX_C_SOURCE 200809L
#include "settings.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const keys[KEY_COUNT] = {
	"HOSTNAME", "TIMEZONE", "LOCALE", "KEYBOARD", "NETWORK", "INTERFACE",
	"ADDRESS", "GATEWAY", "DNS", "SERVICES", "GROUPS", "USERS", "ENVIRONMENT"
};

static int token(const char *s, const char *extras)
{
	for (; *s; s++)
		if (!isalnum((unsigned char)*s) && !strchr(extras, *s))
			return 0;
	return 1;
}

static int ipv4(const char *s)
{
	struct in_addr ip;
	return inet_pton(AF_INET, s, &ip) == 1;
}

static int account(const char *s, size_t n)
{
	return n && n <= 32 && islower((unsigned char)*s) &&
		!(n == 4 && (!strncmp(s, "root", n) || !strncmp(s, "alpm", n))) &&
		strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789_-") == n;
}

static int address(const char *s)
{
	const char *slash = strchr(s, '/');
	char ip[INET_ADDRSTRLEN];
	if (!slash || slash - s >= (int)sizeof(ip) || !slash[1] ||
	    strlen(slash + 1) > 2 || strspn(slash + 1, "0123456789") != strlen(slash + 1))
		return 0;
	memcpy(ip, s, slash - s);
	ip[slash - s] = 0;
	return ipv4(ip) && atoi(slash + 1) <= 32;
}

static int valid(enum key key, const char *s)
{
	size_t n = strlen(s);
	if (!n || n > 1024)
		return 0;
	for (size_t i = 0; i < n; i++)
		if (iscntrl((unsigned char)s[i]))
			return 0;
	switch (key) {
	case HOST:
		return n <= 63 && token(s, "-.") && isalnum((unsigned char)*s) &&
			isalnum((unsigned char)s[n - 1]) && !strstr(s, "..") &&
			!strstr(s, ".-") && !strstr(s, "-.");
	case ZONE:
		return n <= 128 && isalpha((unsigned char)*s) && token(s, "_+-/") &&
			!strstr(s, "//") && s[n - 1] != '/';
	case LOCALE:
		return n <= 64 && isalpha((unsigned char)*s) && token(s, "_.-@");
	case KEYBOARD:
		return !strcmp(s, "us") || !strcmp(s, "gb") || !strcmp(s, "de") ||
			!strcmp(s, "fr") || !strcmp(s, "es") || !strcmp(s, "it");
	case NETWORK:
		return !strcmp(s, "dhcp") || !strcmp(s, "static") || !strcmp(s, "off");
	case INTERFACE:
		return n <= 15 && isalnum((unsigned char)*s) && token(s, "_.-") && strcmp(s, "lo");
	case ADDRESS:
		return address(s);
	case GATEWAY:
	case DNS:
		return ipv4(s);
	case SERVICES:
		return !strcmp(s, "network") || !strcmp(s, "syslog") || !strcmp(s, "cron");
	case GROUPS:
		return account(s, n);
	case USERS: {
		size_t len = strcspn(s, ":");
		return account(s, len) && (len == n || account(s + len + 1, n - len - 1));
	}
	case ENVIRONMENT: {
		size_t len = strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
		return isupper((unsigned char)*s) && len <= 64 && s[len] == '=' &&
			strncmp(s, "LANG=", 5) && strncmp(s, "TZ=", 3);
	}
	default:
		return 0;
	}
}

const char *add_setting(struct settings *settings, enum key key, const char *value)
{
	struct setting *field = &settings->fields[key];
	if (!valid(key, value))
		return "invalid system setting";
	for (size_t i = 0; i < field->count; i++) {
		if (!strcmp(field->values[i], value))
			return NULL;
		if (key == USERS && strcspn(field->values[i], ":") == strcspn(value, ":") &&
		    !strncmp(field->values[i], value, strcspn(value, ":")))
			return "conflicting primary groups";
		if (key < SERVICES || (key == ENVIRONMENT &&
		    !strncmp(field->values[i], value, strcspn(value, "=") + 1)))
			return "conflicting system setting";
	}
	if (field->count >= 128)
		return "more than 128 entries in system setting";
	char **items = realloc(field->values, (field->count + 1) * sizeof(*items));
	if (!items)
		return "cannot allocate system setting";
	field->values = items;
	items[field->count] = strdup(value);
	if (!items[field->count])
		return "cannot copy system setting";
	field->count++;
	return NULL;
}

const char *validate_settings(const struct settings *settings)
{
	const struct setting *f = settings->fields;
	int manual = f[NETWORK].count && !strcmp(f[NETWORK].values[0], "static");
	if (manual && !f[ADDRESS].count)
		return "NETWORK static requires ADDRESS with IPv4 prefix";
	if (!manual && (f[ADDRESS].count || f[GATEWAY].count || f[DNS].count))
		return "ADDRESS, GATEWAY and DNS require NETWORK static";
	for (size_t i = 0; i < f[USERS].count; i++) {
		const char *group = strchr(f[USERS].values[i], ':');
		if (!group || !strcmp(group + 1, "users"))
			continue;
		size_t j = 0;
		while (j < f[GROUPS].count && strcmp(group + 1, f[GROUPS].values[j]))
			j++;
		if (j == f[GROUPS].count)
			return "declare the user's primary group in GROUPS";
	}
	return NULL;
}

void free_settings(struct settings *settings)
{
	for (int k = 0; k < KEY_COUNT; k++) {
		struct setting *f = &settings->fields[k];
		for (size_t i = 0; i < f->count; i++)
			free(f->values[i]);
		free(f->values);
	}
}

void print_settings(const struct settings *settings, int json)
{
	const char *sep = "";
	if (json)
		putchar('{');
	for (int k = 0; k < KEY_COUNT; k++) {
		const struct setting *f = &settings->fields[k];
		if (!f->present)
			continue;
		if (json)
			printf("%s\"%s\":", sep, keys[k]);
		else
			printf("%s = ", keys[k]);
		sep = ",";
		if (k >= SERVICES)
			putchar('[');
		for (size_t i = 0; i < f->count; i++) {
			if (i)
				putchar(',');
			json_string(f->values[i]);
		}
		if (k >= SERVICES)
			putchar(']');
		if (!json)
			putchar('\n');
	}
	if (json)
		putchar('}');
}

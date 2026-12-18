#ifndef NOILCONF_SETTINGS_H
#define NOILCONF_SETTINGS_H

#include <stddef.h>

enum key {
	HOST, ZONE, LOCALE, KEYBOARD, NETWORK, INTERFACE, ADDRESS, GATEWAY, DNS,
	SERVICES, GROUPS, USERS, ENVIRONMENT, KEY_COUNT
};

struct setting {
	int present;
	char **values;
	size_t count;
};

struct settings {
	struct setting fields[KEY_COUNT];
	int enabled;
};

extern const char *const keys[KEY_COUNT];
const char *add_setting(struct settings *settings, enum key key, const char *value);
const char *validate_settings(const struct settings *settings);
void free_settings(struct settings *settings);
void print_settings(const struct settings *settings, int json);
void json_string(const char *text);
struct packages;
int system_action(const char *action, const struct packages *packages);
int run_pm(const char *action, const struct packages *packages);

#endif

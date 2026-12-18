#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "main.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void fail(const char *what)
{
	fprintf(stderr, "noilconf: %s: %s\n", what, strerror(errno));
	exit(1);
}

static int directory(int parent, const char *name)
{
	int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		fail(name);
	return fd;
}

/* A literal record per value, never a script. Empty lists have one empty record. */
static char *render(const struct settings *settings)
{
	char *text = NULL;
	size_t length = 0;
	FILE *out = open_memstream(&text, &length);
	if (!out)
		fail("system settings");
	for (int k = 0; k < KEY_COUNT; k++) {
		const struct setting *field = &settings->fields[k];
		if (field->present && !field->count)
			fprintf(out, "%s=\n", keys[k]);
		for (size_t i = 0; i < field->count; i++)
			fprintf(out, "%s=%s\n", keys[k], field->values[i]);
	}
	if (ferror(out) || fclose(out))
		fail("rendering system settings");
	return text;
}

static int matches(int dir, const char *text)
{
	int fd = openat(dir, "system.conf", O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
	if (fd < 0 && errno == ENOENT)
		return 0;
	struct stat st;
	if (fd < 0 || fstat(fd, &st))
		fail("system.conf");
	if (!S_ISREG(st.st_mode)) {
		fprintf(stderr, "noilconf: expected regular system.conf\n");
		exit(1);
	}
	char buf[4096];
	size_t remaining = strlen(text);
	ssize_t n;
	while ((n = read(fd, buf, sizeof(buf))) > 0) {
		if ((size_t)n > remaining || memcmp(buf, text, (size_t)n)) {
			close(fd);
			return 0;
		}
		text += n;
		remaining -= n;
	}
	if (n < 0 || close(fd))
		fail("reading system.conf");
	return !remaining;
}

static int child_result(pid_t pid)
{
	int status;
	if (pid < 0)
		fail("fork");
	while (waitpid(pid, &status, 0) < 0)
		if (errno != EINTR)
			fail("waitpid");
	return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

static int publish(int dir, const char *text, const struct packages *packages, int changed)
{
	char tmp[64];
	snprintf(tmp, sizeof(tmp), ".system.%ld", (long)getpid());
	if (changed) {
		int fd = openat(dir, tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
		if (fd < 0)
			fail("creating system settings");
		FILE *file = fdopen(fd, "w");
		if (!file || fputs(text, file) == EOF || fflush(file) ||
		    fchmod(fd, 0644) || fsync(fd) || fclose(file)) {
			unlinkat(dir, tmp, 0);
			fail("writing system settings");
		}
	}
	if (packages->count) {
		pid_t pid = fork();
		if (!pid)
			_exit(run_pm("apply", packages));
		int code = child_result(pid);
		if (code) {
			if (changed)
				unlinkat(dir, tmp, 0);
			return code;
		}
	}
	if (changed && renameat(dir, tmp, dir, "system.conf")) {
		unlinkat(dir, tmp, 0);
		fail("publishing system settings");
	}
	puts(changed ? "Saved system settings" : "System settings unchanged");
	return 0;
}

static int preview(const char *action, const struct packages *packages, int changed)
{
	int status = !strcmp(action, "status");
	int code = 0;
	FILE *report = NULL;
	if (packages->count) {
		if (packages->json && !(report = tmpfile()))
			fail("package report");
		pid_t pid = fork();
		if (!pid) {
			if (report && dup2(fileno(report), STDOUT_FILENO) < 0)
				fail("capturing package report");
			_exit(run_pm(action, packages));
		}
		code = child_result(pid);
		if (code && code != 3) {
			if (report)
				fclose(report);
			return code;
		}
	}
	if (packages->json) {
		printf("{\"configured\":%s,\"system\":", changed ? "false" : "true");
		print_settings(&packages->settings, 1);
		if (report) {
			rewind(report);
			fputs(",\"packageReport\":", stdout);
			int c;
			while ((c = getc(report)) != EOF)
				putchar(c);
			if (ferror(report) || fclose(report))
				fail("reading package report");
		}
		puts("}");
	} else {
		puts(!changed ? "System settings match" :
			status ? "System settings differ" : "Update system settings");
		print_settings(&packages->settings, 0);
	}
	return status && changed ? 3 : code;
}

int system_action(const char *action, const struct packages *packages)
{
	const char *root = getenv("NOILPM_ROOT");
	if (!root || !*root)
		root = "/";
	int apply = !strcmp(action, "apply");
	int native = !strcmp(root, "/");
	int base = directory(AT_FDCWD, root);
	int etc = directory(base, "etc");
	int dir = directory(etc, "noil");
	if (apply && native && access("/sbin/noil-settings", X_OK))
		fail("NOIL-OS requires /sbin/noil-settings");
	const struct setting *zone = &packages->settings.fields[ZONE];
	if (zone->count) {
		char file[160], magic[4];
		snprintf(file, sizeof(file), "usr/share/zoneinfo/%s", zone->values[0]);
		int fd = openat(base, file, O_RDONLY | O_NONBLOCK);
		if (fd < 0 || read(fd, magic, 4) != 4 || memcmp(magic, "TZif", 4)) {
			fprintf(stderr, "noilconf: unavailable timezone %s\n", zone->values[0]);
			exit(1);
		}
		close(fd);
	}
	close(etc);
	close(base);
	if (flock(dir, apply ? LOCK_EX : LOCK_SH))
		fail("locking system settings");
	char *text = render(&packages->settings);
	int changed = !matches(dir, text);
	int code = apply ? publish(dir, text, packages, changed) :
		preview(action, packages, changed);
	free(text);
	if (apply && !code && native) {
		fflush(stdout);
		pid_t pid = fork();
		if (!pid) {
			execl("/sbin/noil-settings", "noil-settings", "apply", (char *)NULL);
			fail("running noil-settings");
		}
		code = child_result(pid);
	}
	close(dir);
	return code;
}

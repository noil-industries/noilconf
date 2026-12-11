CC = cc
OUTPUT ?= ../build/host-utils
WARNINGS = -std=c99 -Wall -Wextra -Wpedantic
SOURCES = src/main.c src/config.c

.PHONY: all check
all: $(OUTPUT)/noilconf

$(OUTPUT)/noilconf: $(SOURCES) src/main.h Makefile
	mkdir -p "$(OUTPUT)"
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(LDFLAGS) -o "$@" $(SOURCES) $(LDLIBS)

check: all
	bash tests/check.sh "$(abspath $(OUTPUT))/noilconf"

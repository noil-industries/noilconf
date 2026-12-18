CC = cc
OUTPUT ?= ../build/host-utils
WARNINGS = -std=c99 -Wall -Wextra -Wpedantic
SOURCES = src/main.c src/config.c

.PHONY: all check check-parser check-integration
all: $(OUTPUT)/noilconf

$(OUTPUT)/noilconf: $(SOURCES) src/main.h Makefile
	mkdir -p "$(OUTPUT)"
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(LDFLAGS) -o "$@" $(SOURCES) $(LDLIBS)

check: check-parser check-integration

check-parser: all
	bash tests/parser.sh "$(abspath $(OUTPUT))/noilconf"

check-integration: all
	bash tests/integration.sh "$(abspath $(OUTPUT))/noilconf"

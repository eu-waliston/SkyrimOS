CC ?= cc
CPPFLAGS ?= -Isrc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
LDFLAGS ?=

.PHONY: all clean test

all: skyrim-init skyrim-shell

skyrim-init: src/init.c src/skyrim.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ src/init.c $(LDFLAGS)

skyrim-shell: src/shell.c src/commands.c src/skyrim.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ src/shell.c src/commands.c $(LDFLAGS)

clean:
	rm -f skyrim-init skyrim-shell

test: all
	sh tests/integration.sh

CC      = gcc
CFLAGS  = -Wall -Wextra -O2 -static -I src
LDFLAGS = -static

all: skyrim-init skyrim-shell

skyrim-init: src/init.c src/skyrim.h
	$(CC) $(CFLAGS) -o $@ src/init.c $(LDFLAGS)

skyrim-shell: src/shell.c src/commands.c src/skyrim.h
	$(CC) $(CFLAGS) -o $@ src/shell.c src/commands.c $(LDFLAGS)

clean:
	rm -f skyrim-init skyrim-shell

.PHONY: all clean
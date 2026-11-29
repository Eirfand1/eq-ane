CC = gcc
CFLAGS = -O2 -Wall -Wextra -D_GNU_SOURCE $(shell pkg-config --cflags libpipewire-0.3)
LDFLAGS = $(shell pkg-config --libs libpipewire-0.3) -lm -lpthread

DAEMON_SRC = src/main.c src/dsp.c src/pipewire.c src/httpserver.c src/ipc.c src/config.c
CLI_SRC = cli/eq-ctl.c

all: eq-ane eq-ctl

eq-ane: $(DAEMON_SRC)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

eq-ctl: $(CLI_SRC)
	$(CC) $(CFLAGS) -o $@ $^

clean:
	rm -f eq-ane eq-ctl

.PHONY: all clean

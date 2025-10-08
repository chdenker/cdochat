CC = gcc
CFLAGS = -Wall -Wextra -O3 -D_POSIX_C_SOURCE=200809L
LDFLAGS = -pthread

GTK_CFLAGS = $(shell pkg-config --cflags gtk4)
GTK_LIBS = $(shell pkg-config --libs gtk4)

all: server client

debug: CFLAGS = -Wall -Wextra -O0 -D_POSIX_C_SOURCE=200809L -ggdb
debug: all

server: server.c common.c
	$(CC) $(CFLAGS) server.c common.c -o cdochatd $(LDFLAGS)

client: client.c common.c
	$(CC) $(CFLAGS) client.c gui.c common.c -o cdochat $(GTK_CFLAGS) $(GTK_LIBS) $(LDFLAGS)

clean:
	rm -f cdochatd cdochat
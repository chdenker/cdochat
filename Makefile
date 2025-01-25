CC = gcc
CFLAGS = -Wall -Wextra -O3 -D_POSIX_C_SOURCE=200809L
LDFLAGS = -pthread

all: server client

server: server.c common.c
	$(CC) $(CFLAGS) server.c common.c -o server $(LDFLAGS)

client: client.c common.c
	$(CC) $(CFLAGS) client.c common.c -o client

clean:
	rm -f server client
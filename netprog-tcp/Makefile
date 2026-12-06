CC ?= gcc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic -D_POSIX_C_SOURCE=200809L -Icommon

COMMON_SRC := common/netio.c common/protocol.c common/student.c
COMMON_HDR := common/netio.h common/protocol.h common/student.h

.PHONY: all clean test

all: server/server client/client

server/server: server/server.c $(COMMON_SRC) $(COMMON_HDR)
	$(CC) $(CFLAGS) -o $@ server/server.c $(COMMON_SRC)

client/client: client/client.c $(COMMON_SRC) $(COMMON_HDR)
	$(CC) $(CFLAGS) -o $@ client/client.c $(COMMON_SRC)

test: all
	python3 tests/run_tests.py

clean:
	rm -f server/server client/client

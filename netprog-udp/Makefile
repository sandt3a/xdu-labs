CC ?= gcc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS = -Icommon

.PHONY: all clean test

all: server/server client/client

server/server: server/server.c common/udp_proto.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ server/server.c

client/client: client/client.c common/udp_proto.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ client/client.c

test: all
	python3 tests/run_tests.py

clean:
	rm -f server/server client/client tests/checkdata tests/checkdata_wrapper

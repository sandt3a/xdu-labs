CXX ?= g++
CXXFLAGS = -std=c++23 -g -O1 -D_GLIBCXX_DEBUG -fsanitize=address,undefined \
           -Wall -Wextra -Wpedantic
CPPFLAGS = -Icommon

.PHONY: all clean test

all: server/server client/client

server/server: server/server.cpp common/tcp_proto.hpp Makefile
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ $<

client/client: client/client.cpp common/tcp_proto.hpp Makefile
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ $<

test: all
	python3 tests/run_tests.py

clean:
	rm -f server/server client/client

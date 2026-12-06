CXX ?= g++
CXXFLAGS = -std=c++23 -O2 -Wall -Wextra -Wpedantic -Werror
CPPFLAGS = -Icommon

.PHONY: all clean test accept

all: server/server client/client

server/server: server/server.cpp common/udp_proto.hpp
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ $<

client/client: client/client.cpp common/udp_proto.hpp
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ $<

accept: all
	mkdir -p accept
	find accept -mindepth 1 -delete
	cp server/server client/client accept/
	cp -r data accept/data
	@ls -la accept

test: all
	python3 tests/run_tests.py

clean:
	rm -f server/server client/client tests/checkdata tests/checkdata_wrapper

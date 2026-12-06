CXX ?= g++
CXXFLAGS = -std=c++23 -O2 -Wall -Wextra -Wpedantic -Werror
CPPFLAGS = -Icommon

.PHONY: all clean test accept

all: server/server client/client

server/server: server/server.cpp common/udp_proto.hpp
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ server/server.cpp

client/client: client/client.cpp common/udp_proto.hpp
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -o $@ client/client.cpp

accept: all
	rm -rf accept
	mkdir -p accept
	cp server/server client/client accept/
	cp -r data accept/data
	@ls -la accept

test: all
	python3 tests/run_tests.py

clean:
	rm -f server/server client/client tests/checkdata tests/checkdata_wrapper

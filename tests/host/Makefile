# The shared core built for Linux, run against a real PC (see main.cpp).
# Needs: libmbedtls-dev (2.28, as on the Switch), libjansson-dev, zlib1g-dev.
CXX ?= g++
CXXFLAGS ?= -std=gnu++17 -O1 -g -Wall -Wextra -Wno-unused-parameter
CORE := ../../source/core
SRC := $(CORE)/util.cpp $(CORE)/zipio.cpp $(CORE)/net.cpp $(CORE)/protocol.cpp $(CORE)/config.cpp $(CORE)/sync.cpp \
       folder_store.cpp main.cpp

host_test: $(SRC) $(wildcard $(CORE)/*.hpp) folder_store.hpp
	$(CXX) $(CXXFLAGS) -I$(CORE) -I. -o $@ $(SRC) -lmbedtls -lmbedx509 -lmbedcrypto -ljansson -lz

clean:
	rm -f host_test

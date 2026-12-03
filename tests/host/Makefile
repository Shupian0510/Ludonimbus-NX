# The shared core built for Linux.
#   unit_test: everything that needs no PC (run in CI).
#   host_test: two Switches against a real PC (see main.cpp).
# Needs: libmbedtls-dev (2.28, as on the Switch), libjansson-dev, zlib1g-dev.
CXX ?= g++
CXXFLAGS ?= -std=gnu++17 -O1 -g -Wall -Wextra -Wno-unused-parameter
CORE := ../../source/core
COMMON := $(CORE)/util.cpp $(CORE)/zipio.cpp $(CORE)/net.cpp $(CORE)/protocol.cpp $(CORE)/config.cpp $(CORE)/sync.cpp \
          $(CORE)/cloud.cpp $(CORE)/direct.cpp $(CORE)/sealed.cpp $(CORE)/update.cpp folder_store.cpp host_key.cpp
LIBS := -lmbedtls -lmbedx509 -lmbedcrypto -ljansson -lz -lpthread

all: unit_test host_test

unit_test: $(COMMON) unit.cpp $(wildcard $(CORE)/*.hpp) folder_store.hpp
	$(CXX) $(CXXFLAGS) -I$(CORE) -I. -o $@ $(COMMON) unit.cpp $(LIBS)

host_test: $(COMMON) main.cpp $(wildcard $(CORE)/*.hpp) folder_store.hpp
	$(CXX) $(CXXFLAGS) -I$(CORE) -I. -o $@ $(COMMON) main.cpp $(LIBS)

clean:
	rm -f unit_test host_test

.PHONY: all clean

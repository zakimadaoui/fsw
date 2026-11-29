# Convenience wrapper around the CMake preset build.
#
#   make              build everything and run all tests (plain build)
#   make client1      build client1 (and its dependencies) only
#   make client2      build client1 (and its dependencies) only
#   make run-client1  build and run client1
#   make run-client2  build and run client2
#   make test         build everything and run all tests (plain build)
#   make test-asan    run the unit tests under ASan + UBSan + LSan
#   make test-tsan    run the unit tests under TSan + UBSan
#   make check        run the plain, ASan and TSan test suites
#   make clean        remove all build trees and ./bin


CMAKE        ?= cmake
CXX_COMPILER ?= g++-14
CMAKE_FLAGS  ?=
PRESET       ?= default

export CXX := $(CXX_COMPILER)

.PHONY: all configure build client1 run-client1 test test-asan test-tsan check clean

all: test

configure:
	$(CMAKE) --preset $(PRESET) $(CMAKE_FLAGS)

build: configure
	$(CMAKE) --build --preset $(PRESET)

client1: configure
	$(CMAKE) --build --preset $(PRESET) --target client1

run-client1: client1
	./bin/client1

client2: configure
	$(CMAKE) --build --preset $(PRESET) --target client2

run-client2: client2
	./bin/client2

test: build
	ctest --preset $(PRESET)

test-asan:
	$(MAKE) test PRESET=asan

test-tsan:
	$(MAKE) test PRESET=tsan

check: test test-asan test-tsan

clean:
	rm -rf build build-asan build-tsan bin

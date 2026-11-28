# Convenience wrapper around the CMake build.
#
#   make              build everything and run all tests
#   make client1      build client1 (and its dependencies) only
#   make run-client1  build and run client1
#   make test         build everything and run all tests
#   make clean        remove the local build tree and ./bin

CMAKE       ?= cmake
CXX_COMPILER ?= g++-14
BUILD_DIR   ?= build
BUILD_TYPE  ?= Debug
CMAKE_FLAGS ?=

.PHONY: all configure build client1 run-client1 test clean

all: test

configure:
	$(CMAKE) -S . -B $(BUILD_DIR) \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_CXX_COMPILER=$(CXX_COMPILER) \
		$(CMAKE_FLAGS)

build: configure
	$(CMAKE) --build $(BUILD_DIR)

client1: configure
	$(CMAKE) --build $(BUILD_DIR) --target client1

run-client1: client1
	./bin/client1

test: build
	$(CMAKE) --build $(BUILD_DIR) --target proj_tests
	ctest --test-dir $(BUILD_DIR) --output-on-failure

clean:
	rm -rf $(BUILD_DIR) bin

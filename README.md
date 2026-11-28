# FSW Homework

In progress...

## Dependencies

TBA at later stages

For now this is a C++23 project. Requires CMake >= 3.20 and GCC >= 14 (`g++-14`)

## Layout

```
include/tcp_reader/   public headers of the tcp_reader library
include/test/         tiny unit test framework
src/tcp_reader/       library sources
src/client1/          client1 entry point
tests/                unit tests
```

Client binaries are written to `bin/`.

## Build and test

```
make              # build everything and run all tests
make client1      # build client1 only
make run-client1  # build and run client1
make test         # build everything and run all tests
make clean
```

The same works directly through CMake:

```
cmake -S . -B build -DCMAKE_CXX_COMPILER=g++-14
cmake --build build
ctest --test-dir build --output-on-failure
```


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
make              # build everything and run all tests (no sanitizers)
make client1      # build client1 only
make run-client1  # build and run client1
make test         # build everything and run all tests (no sanitizers)
make test-asan    # unit tests under AddressSanitizer + UBSan + LeakSanitizer
make test-tsan    # unit tests under ThreadSanitizer + UBSan
make check        # plain + ASan + TSan suites
make clean        # remove build trees and ./bin
```


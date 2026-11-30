# FSW Homework

This a a project that produces programs `client1` and `client2`.

`client1` connects to a TCP server and prints the latest output data produced on ports 4001, 4002 and 4001 each 100ms as a JSON object. E.g:
```
{"timestamp": 1796019700088, "out1": "2.3", "out2": "1.0", "out3": "--"}
{"timestamp": 1796019700188, "out1": "0.8", "out2": "--", "out3": "--"}
{"timestamp": 1796019700288, "out1": "0.2", "out2": "--", "out3": "0.0"}
{"timestamp": 1796019700388, "out1": "-2.1", "out2": "--", "out3": "--"}
{"timestamp": 1796019700488, "out1": "-3.2", "out2": "-1.0", "out3": "--"}
{"timestamp": 1796019700588, "out1": "-4.2", "out2": "--", "out3": "--"}
```

The data produced by the server on the different ports is samples from a waveform. When no data is produced in the last 100ms, a "--" is shown.

`client2` behaves like `client1`. The main difference is that:
- it produces output at 20ms
- when out3 goes below 3.0 it sends a message to the server to set the amplitude of out1 to 4.0 and its frequency to 2Hz 
- when out3 reaches or goes above 3.0 it sends a message to the server to set the amplitude of out1 to 8.0 and its frequency to 1Hz.

The waveform produced on `out1` when running `client2` looks as follows:
![out1](docs/out1.png)

## Layout

```
include/control_channel/  public headers of the control_channel library
include/tcp_reader/   public headers of the tcp_reader library
include/mock/         test-only loopback TCP server
include/test/         tiny unit test framework
src/control_channel/  control_channel library sources
src/tcp_reader/       library sources
src/mock/             test-only loopback TCP server implementation
src/client1/          client1 entry point
src/client2/          client2 entry point
tests/                unit tests
```

**NOTE**: Client binaries are written to `bin/`.

## Dependencies

This is a C++23 project. It requires: 
- CMake >= 3.20
- GCC >= 14 (`g++-14`)
- build-essential

The scripts in `scripts/` required Python 3 and `matplotlib`. However those are not necessary to build or run `client1` and `client1` required for this project.

A build/test container with all the necessary dependencies to build the required programs and run tests is also provided:

```
make docker   # build the image and open a shell with the repo mounted at /workspace
```

Inside the container run `make`, `make check` or any other build/test instruction in [Build and test](#build-and-test). The container does not include Python; the optional helper scripts must be run on the host instead.

## Note about the server

This repository doesn't include the test server. So, the assumption from this project is that the server is always started first before using the `client1` and `client2` programs.
```
docker run -p 4000:4000/udp -p 4001:4001 -p 4002:4002 -p 4003:4003 fsw-linux-homework
```


## Running the client

By default both clients connect to the server on localhost when run without an argument:

```
./bin/client1
./bin/client2
```

If the test server is reachable on a different IP address, pass it as the first argument:

```
./bin/client1 192.168.1.10
./bin/client2 192.168.1.10
```

## Build and test

```
make              # build everything and run all tests (no sanitizers)
make client1      # build client1 only
make run-client1  # build and run client1
make test         # build everything and run all tests (no sanitizers)
make test-asan    # unit tests under AddressSanitizer + UBSan + LeakSanitizer
make test-tsan    # unit tests under ThreadSanitizer
make check        # plain + ASan + TSan suites
make docker       # build the dev container image and open a shell in it
make clean        # remove build trees and ./bin
```

## High-Level Architecture (How it works ?)

The project is split into two small executables `client1`, `client2` built on top of reusable libraries. The main architectural idea is that *how data is received* is independent of *what is done with it*: `tcp_reader` owns the server connections and produces periodic snapshots, while each client supplies the details (as a callback/functor) on how to consume those snapshots and what to do with them.


At the top level there are four cooperating parts:

- **Data reception (`tcp_reader`)**: one producer thread connects to all three TCP data ports and waits on them together with a single `poll()` loop. It keeps only the most recent value seen per port, so slow consumers never build an unbounded backlog of samples.
- **Snapshot scheduling (`tcp_reader`)**: a separate consumer thread wakes at the interval requested by the client, takes the latest value from each port as one consistent snapshot, and invokes a caller-provided callback. Keeping this thread separate from the producer keeps the responsibilities isolated and a slow callback (printing, network writes) delays the next output tick but does not starve data reception. The mutable state (`TcpReaderState`) is kept separate from the thread orchestration (`TcpReader`), which makes state sharing across both worker threads explicit and safer.
- **Client behaviour (`client1` / `client2`)**: the clients are thin policies over the same reader. `client1` only renders each snapshot as JSON. `client2` reuses the same reader unchanged and supplies a stateful callback that also watches `out3` and reacts to threshold crossings by sending control messages.
- **Control channel (`control_channel`)**: a separate library that models and validates the control protocol. It hides the wire format from the client logic, so `client2` expresses intent ("set this object/property to this value") rather than hand-built packets.

This separation also drives testability: the reader, the control channel, and the client-specific callback can each be exercised independently, with a mock TCP server allowing fine grained control of the TcpReader behavior under test.

![System diagram](docs/architecture.svg)


## Additional design decisions

- Use c++23 which has types like std::expected (for error handling) and std::optional and good ranges support.

- Setup some testing infra (ctest, and a minimal test framework) from the beginning to enable test-driven development. 

- Add options to run tests using different kinds of sanitizers to detect memory leaks, out of bound accesses, undefind behavior and deadlocks early on.

- Use strict compiler flags for all builds. This ensures good coding practices are enfored by the compiler and allows catching different kinds of errors at compile time. It also provides a decent harness for AI-assisted development. 

- Error handling:
    - exeptions are disabled through compiler flags. 
    - Errors are propagated by using std::expected as return value for each function that can fail.
    - Errors can be fatal and non-fatal.
        - non fatal errors means we can easily recover from. For example, when receiving invalid or unexpected data from a socket the packet/value is dropped and the program continues. Improvement would be to increment statistics counters (not implemented)
        - fatal errors are always propagated all the way to the program entry, which reports the specific error to STDERR and exits with non-zero value. The requirement of not printing to STDOUT is taken literally, hence printing to STDERR does not violate that.

- Implement a MockServer for for enabling easier testing of client related functionality

- Task 2 does not give the object and property values for frequency and amplitude. So, one way to determine was using brute force. A python script `scripts/bruteforce.py` in compbination with running the server with this command `docker run -p 4000:4000/udp -p 4001:4001 -p 4002:4002 -p 4003:4003 fsw-linux-homework | grep -v "o such"`. Provides all missing information

- Control messages are constructed through a `ControlMessage::Builder` which validates the fields provided before constructing the message, keeping invalid wire data unrepresentable.

- Allow server ip address to be specified as optional argument in case the server does not run on the same host

## Answers

Q: What are the frequencies, amplitues and shapes you see on the server outputs?
- On port 4001: the frequency is 0.5 Hz, Peak amplitude is 5 (10 Peak-to-Peak), shape is Sinusoidale
- On port 4002: the frequency is 0.25 Hz, Peak amplitude is 5 (10 Peak-to-Peak), shape is Triangular
- On port 4003: the frequency is variable (~0.111 to ~0.5 Hz), Peak amplitude is 5, shape is Square

An visualization script can be used to view the waveforms and approximate frequency calculated at runtime. 
```bash
# on one terminal
docker run -p 4000:4000/udp -p 4001:4001 -p 4002:4002 -p 4003:4003 fsw-linux-homework
# on another terminal
python3 scripts/plot_tcp.py 4001 --host 127.0.0.1 --window 30 # window in seconds
```

Q: How do you know the solution is correct?
The behaviours required by the task are covered by automated tests, most of which run against a loopback mock server so they are deterministic.

Extensive unit tests for each functional requirement:

- **Snapshot serialization** (`tests/test_serialization.cpp`): snapshots with and without data are rendered exactly as the expected JSON.
- **TCP client behaviour against a mock server** (`tests/test_tcp_reader.cpp`): payloads from all three ports are parsed correctly and the most recent value per port is reported; malformed payloads are ignored; a peer closing the connection surfaces a runtime error; connection failure and invalid configuration are reported.
- **Callback thread deadline** (`tests/test_tcp_reader.cpp`): callbacks are delivered at the configured rate while data keeps flowing, proving the consumer thread does not drift or starve under load.
- **Reader state isolation** (`tests/test_tcp_reader_state.cpp`): the most recent value per port is retained, consumed exactly once per snapshot, malformed/empty lines are ignored, text is preserved exactly as it comes from the server.
- **Threshold detection** (`tests/test_snapshot_consumer.cpp`): crossing `out3` below/above 3.0 emits exactly the expected control writes, including only on crossings rather than every tick.
- **Control channel message serialization** (`tests/test_control_message.cpp`): read/write messages serialize to the exact expected bytes, the builder rejects invalid combinations (a read with a value, a write without one, missing mandatory fields), and the wire format is validated before construction.
- **UDP message sending** (`tests/test_snapshot_consumer.cpp`): messages are sent to the server's UDP control port and `sendto` failures and a closed socket are reported as errors against a simple loopback UDP server.

The suite is also run under AddressSanitizer + UndefinedBehaviorSanitizer + LeakSanitizer and ThreadSanitizer via `make check`, which catches memory errors, leaks, undefined behaviour and data races that functional tests would miss.

The tests are run as a Github action and their status can be seen at https://github.com/zakimadaoui/fsw/actions/runs

**Visualization scripts:** `scripts/plot_tcp.py` plots the live server outputs and computes the approximate frequency at runtime, which is how the waveform shapes and frequencies in the [Answers](#answers) above were confirmed.

**End-to-end manual tests:** the clients are run against the real server (`./bin/client1`, `./bin/client2`) to confirm the JSON stream at 100ms/20ms, the `out1` waveform produced by `client2` (see `docs/out1.png`), and that control messages actually change the server's amplitude/frequency.

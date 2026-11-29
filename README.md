# FSW Homework

In progress...

## Dependencies

TBA at later stages

For now this is a C++23 project. Requires CMake >= 3.20 and GCC >= 14 (`g++-14`)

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

## Answers

Q: What are the frequencies, amplitues and shapes you see on the server outputs?
On port 4001: the frequency is 0.5 Hz, Peak amplitude is 5 (10 Peak-to-Peak), shape is Sinusoidale
On port 4002: the frequency is 0.25 Hz, Peak amplitude is 5 (10 Peak-to-Peak), shape is Triangular
On port 4003: the frequency is variable (~0.111 to ~0.5 Hz), Peak amplitude is 5, shape is Square

An visualization script can be used to view the waveforms and approximate frequency calculated at runtime. 
```bash
# on one terminal
docker run -p 4000:4000/udp -p 4001:4001 -p 4002:4002 -p 4003:4003 fsw-linux-homework
# on another terminal
python3 scripts/plot_tcp.py 4001 --host 127.0.0.1 --window 30 # window in seconds
```

## Design decisions
- Use c++23 which has types like std::expected and std::optional and good ranges support.

- Setup some testing infra, with possibility to use some sanitizers. Also use strict compiler flags for builds. This provides a decent harness for AI-assisted development. 

- tcp_reader library, contains shared logic for reading from mutltiple tcp ports and performing an action on the most recent reads each interval. Used for both task 1 and 2.
    - Split to 4 actors/tasks
    - 3 producer threads, they connect to one of the server's TCP ports, read values, and keep track (produce) of the latest output value.
    - One consumer thread that runs at intervals specified by the user. Consumes the most recent output from each thread and collect to a snapshot and triggers a callback that consumes the snapshot. Callback implementation can decide to print, send message to server ..etc. 
    - Isolate state handling (TcpReaderState) from thread orchestration (TcpReader), allowing safer state sharing accross worker threads.

- Implement a MockServer for for enabling easier testing of client related functionality

- Task 2 does not give the object and property values for frequency and amplitude. So, one way to determine was using brute force. A python script `scripts/bruteforce.py` in compbination with running the server with this command `docker run -p 4000:4000/udp -p 4001:4001 -p 4002:4002 -p 4003:4003 fsw-linux-homework | grep -v "o such"`. Provides all missing information

- Control channel protocol is contained in a `control_channel` library which provides a ControlMessage type which can be constructed using a ControlMessage::Builder. The build will validate the fields provided to build the message before constructing the ControlMessage instance.

- Client2 reuses the same `tcp_reader` library, the callback this time is implemented as a stateful functor which also monitor the value of out3 going below/above a threashold and react to it by sending messages to the server's UDP 4000 port.
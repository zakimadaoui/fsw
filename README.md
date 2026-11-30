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

## Design decisions
- Use c++23 which has types like std::expected and std::optional and good ranges support.

- Setup some testing infra, with possibility to use some sanitizers.

- Use strict compiler flags for all builds. This provides a decent harness for AI-assisted development. 

- tcp_reader library, contains shared logic for reading from mutltiple tcp ports and performing an action on the most recent reads each interval. Used for both task 1 and 2.
    - Split to 2 actors/tasks
    - One producer thread connects to all three of the server's TCP ports and uses a single `poll()` loop to wait for data on any of them. It keeps track of (produces) the latest data it read from each socket.
    - One consumer thread that runs at intervals specified by the user. Consumes the most recent output from each port and collects it into a snapshot. Then it triggers a callback that consumes the snapshot. Callback implementation can decide to print, send message to server ..etc. Keeping the callback on its own thread means a slow callback cannot starve data reception. 
    - Isolate state handling (TcpReaderState) from thread orchestration (TcpReader), allowing safer state sharing accross worker threads.

- Implement a MockServer for for enabling easier testing of client related functionality

- Task 2 does not give the object and property values for frequency and amplitude. So, one way to determine was using brute force. A python script `scripts/bruteforce.py` in compbination with running the server with this command `docker run -p 4000:4000/udp -p 4001:4001 -p 4002:4002 -p 4003:4003 fsw-linux-homework | grep -v "o such"`. Provides all missing information

- Control channel protocol is contained in a `control_channel` library which provides a ControlMessage type which can be constructed using a ControlMessage::Builder. The build will validate the fields provided to build the message before constructing the ControlMessage instance.

- Client2 reuses the same `tcp_reader` library, the callback this time is implemented as a stateful functor which also monitor the value of out3 going below/above a threashold and react to it by sending messages to the server's UDP 4000 port.

- Allow server ip address to be specified as optional argument in case the server does not run on the same host
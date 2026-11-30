cmake_minimum_required(VERSION 3.20)

project(fsw_task
    VERSION 0.1.0
    LANGUAGES CXX
)

# ---------------------------------------------------------------------------
# Global settings
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # For inspection


# ---------------------------------------------------------------------------
# Shared build options for libraries and binaries
# ---------------------------------------------------------------------------
add_library(project_options INTERFACE)

target_compile_features(project_options INTERFACE cxx_std_23)

target_compile_options(project_options INTERFACE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
    -Wshadow
    -Wconversion
    -Wcast-qual
    -Wcast-align
    -Wformat=2
    -Wundef
    -Wdouble-promotion
    -Wwrite-strings
    -Wold-style-cast
    -Wnon-virtual-dtor
    -Wzero-as-null-pointer-constant
    -Wmissing-declarations
    -Wswitch-enum
    -fno-exceptions
    -fstack-protector-strong
)

target_link_options(project_options INTERFACE -fstack-protector-strong)

# ---------------------------------------------------------------------------
# Sanitizers
# ---------------------------------------------------------------------------
# Opt-in. Presets in CMakePresets.json select the supported combinations:
#   default -> none, asan -> address;undefined, tsan -> thread
set(SANITIZERS "" CACHE STRING
    "Sanitizers to enable, e.g. 'address;undefined' or 'thread'")

add_library(project_sanitizers INTERFACE)

if(SANITIZERS)
    # The compiler expects a comma-separated list.
    string(JOIN "," _sanitizer_list ${SANITIZERS})

    target_compile_options(project_sanitizers INTERFACE
        -fsanitize=${_sanitizer_list}
        -fno-sanitize-recover=all # makes the test fail instead of only printing a diagnostic.
        -fno-omit-frame-pointer
        -g
    )
    target_link_options(project_sanitizers INTERFACE
        -fsanitize=${_sanitizer_list}
    )
endif()

# Optional command prefix for test executables (e.g. "setarch;-R").
set(TEST_WRAPPER "" CACHE STRING
    "Optional prefix command used to invoke test executables")

# ---------------------------------------------------------------------------
# Libraries
# ---------------------------------------------------------------------------
find_package(Threads REQUIRED)

add_library(tcp_reader STATIC
    src/tcp_reader/tcp_reader.cpp
    src/tcp_reader/tcp_reader_state.cpp
)
target_include_directories(tcp_reader PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(tcp_reader
    PUBLIC Threads::Threads
    PRIVATE project_options project_sanitizers
)

add_library(control_channel STATIC
    src/control_channel/control_message.cpp
)
target_include_directories(control_channel PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(control_channel PRIVATE project_options project_sanitizers)

# Task 2 consumer: turns TcpReader snapshots into control-channel writes.
add_library(snapshot_consumer STATIC
    src/client2/snapshot_consumer.cpp
)
target_include_directories(snapshot_consumer PUBLIC "${CMAKE_SOURCE_DIR}/src/client2")
target_link_libraries(snapshot_consumer
    PUBLIC tcp_reader control_channel
    PRIVATE project_options project_sanitizers
)

# Test-only helper: a small loopback TCP server used by the unit tests.
add_library(mock_server STATIC
    src/mock/mock_server.cpp
)
target_include_directories(mock_server PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(mock_server PRIVATE project_options project_sanitizers)

# ---------------------------------------------------------------------------
# Binaries
# ---------------------------------------------------------------------------
# Instrumented builds keep their binaries inside their own build tree
# the ./bin folder in the sources is for plain builds only
if(SANITIZERS)
    set(CLIENT_OUTPUT_DIR "${CMAKE_BINARY_DIR}/bin")
else()
    set(CLIENT_OUTPUT_DIR "${CMAKE_SOURCE_DIR}/bin")
endif()

add_executable(client1 src/client1/main.cpp)
target_link_libraries(client1 PRIVATE tcp_reader project_options project_sanitizers)
set_target_properties(client1 PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CLIENT_OUTPUT_DIR}"
)

add_executable(client2 src/client2/main.cpp)
target_link_libraries(client2 PRIVATE snapshot_consumer project_options project_sanitizers)
set_target_properties(client2 PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CLIENT_OUTPUT_DIR}"
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
enable_testing()

add_executable(proj_tests
    tests/main.cpp
    tests/test_control_message.cpp
    tests/test_serialization.cpp
    tests/test_tcp_reader.cpp
    tests/test_tcp_reader_state.cpp
    tests/test_snapshot_consumer.cpp
)
target_include_directories(proj_tests
    PRIVATE
        "${CMAKE_SOURCE_DIR}/include"
        "${CMAKE_SOURCE_DIR}/src/tcp_reader"
)
target_link_libraries(proj_tests
    PRIVATE control_channel tcp_reader snapshot_consumer mock_server project_options project_sanitizers
)

if(TEST_WRAPPER)
    add_test(NAME proj_tests COMMAND ${TEST_WRAPPER} $<TARGET_FILE:proj_tests>)
else()
    add_test(NAME proj_tests COMMAND proj_tests)
endif()

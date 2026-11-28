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
# Libraries
# ---------------------------------------------------------------------------
add_library(tcp_reader STATIC
    src/tcp_reader/tcp_reader.cpp
)
target_include_directories(tcp_reader PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(tcp_reader PRIVATE project_options)

# ---------------------------------------------------------------------------
# Binaries
# ---------------------------------------------------------------------------
add_executable(client1 src/client1/main.cpp)
target_link_libraries(client1 PRIVATE tcp_reader project_options)
set_target_properties(client1 PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin"
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
enable_testing()

add_executable(proj_tests
    tests/main.cpp
    tests/test_tcp_reader.cpp
)
target_include_directories(proj_tests PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(proj_tests PRIVATE tcp_reader project_options)

add_test(NAME proj_tests COMMAND proj_tests)

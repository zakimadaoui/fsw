#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <sys/types.h>

namespace tcp_reader {
    constexpr int max_ports = 3;
class TcpReader {
public:
    TcpReader() noexcept = default;
    ~TcpReader();

    TcpReader(const TcpReader&) = delete;
    TcpReader& operator=(const TcpReader&) = delete;

    TcpReader(TcpReader&& other) noexcept;
    TcpReader& operator=(TcpReader&& other) noexcept;

};

} // namespace tcp_reader

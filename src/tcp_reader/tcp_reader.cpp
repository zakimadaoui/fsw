#include "tcp_reader/tcp_reader.hpp"

namespace tcp_reader
{

    TcpReader::~TcpReader()
    {
    }

    TcpReader::TcpReader(TcpReader &&other) noexcept
    {
        (void)other;
    }

    TcpReader &TcpReader::operator=(TcpReader &&other) noexcept
    {
        (void)other;
        return *this;
    }

} // namespace tcp_reader

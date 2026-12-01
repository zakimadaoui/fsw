#include <print>
#include <chrono>
#include <cstdio>
#include <string>

#include "tcp_reader/tcp_reader.hpp"

using namespace std::chrono_literals;

int main(int argc, char *argv[])
{
    const std::string ip_address =
        argc > 1 ? argv[1] : std::string{tcp_reader::default_ip_address};

    tcp_reader::TcpReader reader(100ms,
                                 [](const tcp_reader::CombinedOutputs &snapshot)
                                 {
                                     std::println("{}", snapshot.to_json());
                                     std::fflush(stdout);
                                 },
                                 ip_address);

    auto res = reader.start();
    if (!res.has_value())
    {
        std::println(stderr, "Failed to start client: {}", res.error());
        return 1;
    }

    reader.wait();

    if (reader.runtime_errors().empty())
    {
        return 0;
    }
    else
    {
        std::println(stderr, "Exiting due to fata errors:");
        for (auto e : reader.runtime_errors())
        {
            std::println(stderr, "Fatal error: {}", e);
        }
        return 1;
    }
}

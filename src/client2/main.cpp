#include <chrono>
#include <functional>
#include <print>
#include <string>

#include "snapshot_consumer.hpp"
#include "tcp_reader/tcp_reader.hpp"

using namespace std::chrono_literals;

int main(int argc, char *argv[])
{
    const std::string ip_address =
        argc > 1 ? argv[1] : std::string{tcp_reader::default_ip_address};

    auto consumer = SnapshotConsumer::create(ip_address);
    if (!consumer.has_value())
    {
        std::println(stderr,
                     "Failed to create SnapshotConsumer: {}",
                     consumer.error());
        return 1;
    }

    tcp_reader::TcpReader reader(20ms,
                                 std::ref(consumer.value()),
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

    std::println(stderr, "Exiting due to fatal errors:");
    for (const auto &error : reader.runtime_errors())
    {
        std::println(stderr, "Fatal error: {}", error);
    }
    return 1;
}

#include <print>
#include <chrono>

#include "tcp_reader/tcp_reader.hpp"

int main()
{

    tcp_reader::TcpReader reader(std::chrono::milliseconds(100), [](const tcp_reader::CombinedOutputs &snapshot)
                                 { std::println("{}", snapshot.to_json()); });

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

#include "tcp_reader/tcp_reader.hpp"

#include "mock/mock_server.hpp"
#include "test/test_framework.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    using namespace std::chrono_literals;
    using mock::MockServer;

    struct Collector {
        void operator()(const tcp_reader::CombinedOutputs &output)
        {
            const std::lock_guard lock(mutex);
            outputs.push_back(output);
        }

        [[nodiscard]] std::vector<tcp_reader::CombinedOutputs> snapshot()
        {
            const std::lock_guard lock(mutex);
            return outputs;
        }

        [[nodiscard]] std::size_t count()
        {
            const std::lock_guard lock(mutex);
            return outputs.size();
        }

        std::mutex mutex;
        std::vector<tcp_reader::CombinedOutputs> outputs;
    };

    template <typename Predicate>
    bool wait_for(Predicate predicate,
                  std::chrono::milliseconds timeout = 3s)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline) {
            if (predicate()) {
                return true;
            }
            std::this_thread::sleep_for(1ms);
        }
        return predicate();
    }

    tcp_reader::TcpReader::Ports ports_of(const MockServer &first,
                                          const MockServer &second,
                                          const MockServer &third)
    {
        return {first.port(), second.port(), third.port()};
    }
} // namespace

TEST_CASE(parses_payloads_and_reports_most_recent_value)
{
    MockServer first;
    MockServer second;
    MockServer third;
    ASSERT(first.valid() && second.valid() && third.valid());

    Collector collector;
    tcp_reader::TcpReader reader(30ms,
                                 std::ref(collector),
                                 ports_of(first, second, third));

    const auto started = reader.start();
    ASSERT_MSG(started.has_value(), started.error().c_str());

    ASSERT(first.accept_one());
    ASSERT(second.accept_one());
    ASSERT(third.accept_one());

    // Several values in one window: only the most recent one must be reported.
    ASSERT(first.send_text("1.0\n2.0\n-5.0\n"));
    ASSERT(second.send_text("7.0\n"));
    ASSERT(third.send_text("3.0\n"));

    ASSERT(wait_for([&collector] { return collector.count() >= 3; }));

    reader.stop();

    const auto received = collector.snapshot();
    bool saw_all_values = false;
    for (const auto &output : received) {
        if (output.out1.has_value() && output.out2.has_value() &&
            output.out3.has_value()) {
            saw_all_values = true;
            ASSERT(output.out1->parsed == -5.0);
            ASSERT(output.out1->text == "-5.0");
            ASSERT(output.out2->parsed == 7.0);
            ASSERT(output.out2->text == "7.0");
            ASSERT(output.out3->parsed == 3.0);
            ASSERT(output.out3->text == "3.0");
            ASSERT(output.timestamp_ms > 0);
        }
    }

    ASSERT_MSG(saw_all_values, "all three ports should be present in one tick");

    // Values are consumed by each tick; a later tick without traffic must
    // report all three channels as missing.
    bool saw_empty_tick = false;
    for (const auto &output : received) {
        if (!output.out1.has_value() && !output.out2.has_value() &&
            !output.out3.has_value()) {
            saw_empty_tick = true;
            ASSERT(output.to_json().find("\"--\"") != std::string::npos);
        }
    }
    ASSERT(saw_empty_tick);

    ASSERT(reader.runtime_errors().empty());
    ASSERT(!reader.running());
}

TEST_CASE(ignores_malformed_payloads)
{
    MockServer first;
    MockServer second;
    MockServer third;
    ASSERT(first.valid() && second.valid() && third.valid());

    Collector collector;
    tcp_reader::TcpReader reader(20ms,
                                 std::ref(collector),
                                 ports_of(first, second, third));

    const auto started = reader.start();
    ASSERT_MSG(started.has_value(), started.error().c_str());

    ASSERT(first.accept_one());
    ASSERT(second.accept_one());
    ASSERT(third.accept_one());

    ASSERT(first.send_text("not-a-number\n"));
    ASSERT(first.send_text("4.5\n"));

    ASSERT(wait_for(
        [&collector]
        {
            for (const auto &output : collector.snapshot()) {
                if (output.out1.has_value()) {
                    return true;
                }
            }
            return false;
        }));

    reader.stop();

    const auto received = collector.snapshot();
    bool saw_value = false;
    for (const auto &output : received) {
        if (output.out1.has_value()) {
            saw_value = true;
            ASSERT(output.out1->parsed == 4.5);
            ASSERT(output.out1->text == "4.5");
        }
    }
    ASSERT(saw_value);
    ASSERT(reader.runtime_errors().empty());
}

TEST_CASE(records_runtime_error_when_peer_closes_connection)
{
    MockServer first;
    MockServer second;
    MockServer third;
    ASSERT(first.valid() && second.valid() && third.valid());

    Collector collector;
    tcp_reader::TcpReader reader(20ms,
                                 std::ref(collector),
                                 ports_of(first, second, third));

    const auto started = reader.start();
    ASSERT_MSG(started.has_value(), started.error().c_str());

    ASSERT(first.accept_one());
    ASSERT(second.accept_one());
    ASSERT(third.accept_one());

    second.close_client();

    ASSERT(wait_for([&reader] { return !reader.runtime_errors().empty(); }));
    reader.stop();

    const auto errors = reader.runtime_errors();
    ASSERT(!errors.empty());
    ASSERT(errors.front().find("connection closed") != std::string::npos);
    ASSERT(errors.front().find(std::to_string(second.port())) !=
           std::string::npos);
    ASSERT(!reader.running());
}

TEST_CASE(start_reports_connection_failure)
{
    std::uint16_t closed_port = 0;
    {
        MockServer server;
        ASSERT(server.valid());
        closed_port = server.port();
    }

    Collector collector;
    const tcp_reader::TcpReader::Ports ports{
        closed_port, closed_port, closed_port};
    tcp_reader::TcpReader reader(20ms, std::ref(collector), ports);

    const auto started = reader.start();
    ASSERT(!started.has_value());
    ASSERT(started.error().find("connect() failed") != std::string::npos);
    ASSERT(!reader.running());
}

TEST_CASE(rejects_invalid_configuration)
{
    Collector collector;
    const tcp_reader::TcpReader::Ports ports{4001, 4002, 4003};

    {
        tcp_reader::TcpReader reader(0ms, std::ref(collector), ports);
        const auto started = reader.start();
        ASSERT(!started.has_value());
        ASSERT(started.error().find("period") != std::string::npos);
    }

    {
        tcp_reader::TcpReader reader(10ms,
                                     tcp_reader::TcpReader::Callback{},
                                     ports);
        const auto started = reader.start();
        ASSERT(!started.has_value());
        ASSERT(started.error().find("callback") != std::string::npos);
    }
}

TEST_CASE(stop_is_idempotent_and_reader_is_restartable)
{
    MockServer first;
    MockServer second;
    MockServer third;
    ASSERT(first.valid() && second.valid() && third.valid());

    Collector collector;
    tcp_reader::TcpReader reader(20ms,
                                 std::ref(collector),
                                 ports_of(first, second, third));

    const auto first_start = reader.start();
    ASSERT_MSG(first_start.has_value(), first_start.error().c_str());
    ASSERT(first.accept_one());
    ASSERT(second.accept_one());
    ASSERT(third.accept_one());

    reader.stop();
    reader.stop();
    ASSERT(!reader.running());

    const auto second_start = reader.start();
    ASSERT_MSG(second_start.has_value(), second_start.error().c_str());
    ASSERT(first.accept_one());
    ASSERT(second.accept_one());
    ASSERT(third.accept_one());
    ASSERT(reader.running());

    reader.stop();
    ASSERT(!reader.running());
}

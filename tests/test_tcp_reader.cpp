#include "tcp_reader/tcp_reader.hpp"

#include "mock/mock_server.hpp"
#include "test/test_framework.hpp"

#include <atomic>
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

    struct Collector
    {
        using Clock = std::chrono::steady_clock;

        void operator()(const tcp_reader::CombinedOutputs &output)
        {
            const std::lock_guard lock(mutex);
            outputs.push_back(output);
            callback_times.push_back(Clock::now());
        }

        [[nodiscard]] std::vector<tcp_reader::CombinedOutputs> snapshot()
        {
            const std::lock_guard lock(mutex);
            return outputs;
        }

        [[nodiscard]] std::vector<Clock::time_point> timestamps()
        {
            const std::lock_guard lock(mutex);
            return callback_times;
        }

        [[nodiscard]] std::size_t count()
        {
            const std::lock_guard lock(mutex);
            return outputs.size();
        }

        std::mutex mutex;
        std::vector<tcp_reader::CombinedOutputs> outputs;
        std::vector<Clock::time_point> callback_times;
    };

    template <typename Predicate>
    bool wait_for(Predicate predicate,
                  std::chrono::milliseconds timeout = 3s)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (predicate())
            {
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

    ASSERT(wait_for([&collector]
                    { return collector.count() >= 3; }));

    reader.stop();

    const auto received = collector.snapshot();
    bool saw_all_values = false;
    for (const auto &output : received)
    {
        if (output.out1.has_value() && output.out2.has_value() &&
            output.out3.has_value())
        {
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
    for (const auto &output : received)
    {
        if (!output.out1.has_value() && !output.out2.has_value() &&
            !output.out3.has_value())
        {
            saw_empty_tick = true;
            ASSERT(output.to_json().find("\"--\"") != std::string::npos);
        }
    }
    ASSERT(saw_empty_tick);

    ASSERT(reader.runtime_errors().empty());
    ASSERT(!reader.running());
}

TEST_CASE(delivers_callbacks_at_configured_rate_while_data_is_flowing)
{
    MockServer first;
    MockServer second;
    MockServer third;
    ASSERT(first.valid() && second.valid() && third.valid());

    Collector collector;
    constexpr std::chrono::milliseconds period{50};
    constexpr auto run_for = 800ms;

    tcp_reader::TcpReader reader(period,
                                 std::ref(collector),
                                 ports_of(first, second, third));

    const auto epoch_before = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::system_clock::now().time_since_epoch())
                                  .count();

    const auto started = reader.start();
    ASSERT_MSG(started.has_value(), started.error().c_str());

    ASSERT(first.accept_one());
    ASSERT(second.accept_one());
    ASSERT(third.accept_one());

    // Keep all three ports busy for the whole measurement window. Continuous
    // traffic must not starve, bunch up, or add extra callback invocations.
    std::atomic<bool> keep_sending{true};
    std::thread sender(
        [&]
        {
            while (keep_sending.load())
            {
                (void)first.send_text("1.0\n");
                (void)second.send_text("2.0\n");
                (void)third.send_text("3.0\n");
                std::this_thread::sleep_for(1ms);
            }
        });

    std::this_thread::sleep_for(run_for);
    keep_sending.store(false);
    sender.join();
    reader.stop();

    const auto epoch_after = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::system_clock::now().time_since_epoch())
                                 .count();

    const auto times = collector.timestamps();
    const auto received = collector.snapshot();

    // 800ms / 50ms == ~16 callbacks. Be tolerant of scheduler jitter, but
    // still catch a reader that fires once, never, or at the wrong rate.
    ASSERT_MSG((times.size() >= 15 && times.size() < 17),
               "expected roughly 16 callbacks, got " +
                   std::to_string(times.size()));

    const double span_ms = std::chrono::duration<double, std::milli>(
                               times.back() - times.front())
                               .count();
    const double mean_interval_ms = span_ms / static_cast<double>(times.size() - 1);
    ASSERT_MSG(mean_interval_ms >= 45 && mean_interval_ms <= 55,
               "mean callback interval was " +
                   std::to_string(mean_interval_ms) + "ms, expected ~50ms");

    // The callback must not stall for a long time while data is arriving.
    for (std::size_t i = 1; i < times.size(); ++i)
    {
        const auto gap = std::chrono::duration_cast<std::chrono::milliseconds>(
                             times[i] - times[i - 1])
                             .count();
        ASSERT_MSG(gap < 250,
                   "callback gap of " + std::to_string(gap) + "ms");
    }

    // Data was actually flowing, and the timestamps are Unix epoch millis.
    std::size_t ticks_with_data = 0;
    for (const auto &output : received)
    {
        if (output.out1.has_value() && output.out2.has_value() &&
            output.out3.has_value())
        {
            ++ticks_with_data;
        }
        ASSERT(output.timestamp_ms >= static_cast<std::uint64_t>(epoch_before));
        ASSERT(output.timestamp_ms <= static_cast<std::uint64_t>(epoch_after));
    }
    ASSERT_MSG(ticks_with_data == received.size(),
               "all ticks should carry data while the ports are 100% busy");

    ASSERT(reader.runtime_errors().empty());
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
            for (const auto &output : collector.snapshot())
            {
                if (output.out1.has_value())
                {
                    return true;
                }
            }
            return false;
        }));

    reader.stop();

    const auto received = collector.snapshot();
    bool saw_value = false;
    for (const auto &output : received)
    {
        if (output.out1.has_value())
        {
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

    ASSERT(wait_for([&reader]
                    { return !reader.runtime_errors().empty(); }));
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

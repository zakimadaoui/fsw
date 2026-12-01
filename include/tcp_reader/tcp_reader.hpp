#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <netinet/in.h>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace tcp_reader
{
    constexpr int max_ports = 3;

    // Default server address
    inline constexpr std::string_view default_ip_address = "127.0.0.1";

    // Parses an IPv4 address. E.g ("10.0.0.15").
    [[nodiscard]] std::expected<in_addr, std::string>
    parse_ipv4_address(std::string_view text);

    namespace detail
    {
        class TcpReaderState;
    } // namespace detail

    // Snapshot of the three server outputs
    struct CombinedOutputs
    {
        // Valid value received from server's TCP port.
        struct Value
        {
            double parsed;
            std::string text;
        };

        std::uint64_t timestamp_ms;
        std::optional<Value> out1;
        std::optional<Value> out2;
        std::optional<Value> out3;

        // Serializes to a single-line JSON object. Missing values are represented by "--".
        // e.g.{"timestamp": 1709286246830, "out1": "-4.8", "out2": "8.0", "out3": "--"}
        [[nodiscard]] std::string to_json() const;
    };

    class TcpReader
    {
    public:
        // Invoked on the reader's callback thread once per period.
        //
        // The callback must not call `stop()` or `wait()` on the reader that
        // owns it; both join the callback thread and would deadlock on itself.
        using Callback = std::function<void(const CombinedOutputs &)>;
        using Ports = std::array<std::uint16_t, max_ports>;

        // Instantiates a `TcpReader` which reads from `Ports` and triggers a callback
        // at fixed intervals with a snapshot of the read values.
        //
        // `callback_period` is the fixed-rate period at which the `callback` is triggered.
        //  Use start() to start the background threads that read from ports 4001,4002,4003
        TcpReader(std::chrono::milliseconds callback_period, Callback callback);

        // Same as above, but connects to `ip_address` instead of loopback.
        TcpReader(std::chrono::milliseconds callback_period,
                  Callback callback,
                  std::string ip_address);

        // Instantiates a `TcpReader` which reads from `Ports` and triggers a callback
        // at fixed intervals with a snapshot of the read values.
        //
        // `callback_period` is the fixed-rate period at which the `callback` is triggered.
        //  Use start() to start the background threads that read from `ports`
        TcpReader(std::chrono::milliseconds callback_period,
                  Callback callback,
                  Ports ports);

        // Same as above, but connects to `ip_address` instead of loopback.
        TcpReader(std::chrono::milliseconds callback_period,
                  Callback callback,
                  Ports ports,
                  std::string ip_address);

        ~TcpReader();

        TcpReader(const TcpReader &) = delete;
        TcpReader &operator=(const TcpReader &) = delete;
        TcpReader(TcpReader &&) = delete;
        TcpReader &operator=(TcpReader &&) = delete;

        // Connects to all the TCP ports specified during construction,
        // then starts one thread that polls all connections and one thread
        // which executes a callback at a given interval
        //
        // This function returns with an error in the case of a failure to to connect
        // to any of the TCP ports.
        //
        // Callback timing: the callback runs on a fixed-rate schedule derived from
        // a steady clock. The execution time of the callback counts towards the
        // wait for the next tick.
        [[nodiscard]] std::expected<void, std::string> start();

        // Requests all threads to stop, wakes blocked socket reads, and joins every join handler.
        //
        // Must never be called from inside the callback. `stop()` joins the
        // callback thread, so calling it from the callback would attempt to
        // join the calling thread itself, which deadlocks.
        void stop();
        void wait();

        // Runtime ( post start() ) failures such as a peer closing a connection.
        [[nodiscard]] std::vector<std::string> runtime_errors() const;

        // Tells whether the backround threads have been started or no
        [[nodiscard]] bool running() const;

    private:
        // Shared with the worker threads. Kept behind a shared_ptr so the
        // threads never capture the TcpReader instance itself.
        std::shared_ptr<detail::TcpReaderState> state_;

        // Every std::thread owned by the class.
        std::vector<std::thread> join_handlers_;

        // Guards start()/stop() and the thread list lifecycle.
        mutable std::mutex lifecycle_mutex_;

        // Keeps track whether the reader is already running
        std::atomic<bool> running_{false};
    };

} // namespace tcp_reader

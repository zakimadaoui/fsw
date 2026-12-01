#pragma once

#include "tcp_reader/tcp_reader.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tcp_reader::detail
{
    // State of a TcpReader which can be easily shared (using shared_ptr) across multiple threads
    // TcpReader distributes clones of a shared_ptr of this state to multiple worker threads.
    class TcpReaderState
    {
    public:
        using Clock = std::chrono::steady_clock;
        using Value = CombinedOutputs::Value;
        using ValueSlot = std::optional<Value>;

        TcpReaderState(std::chrono::milliseconds callback_period,
                       TcpReader::Callback callback,
                       TcpReader::Ports ports,
                       std::string ip_address = std::string{default_ip_address});
        ~TcpReaderState();

        TcpReaderState(const TcpReaderState &) = delete;
        TcpReaderState &operator=(const TcpReaderState &) = delete;

        // Prepares the state for a fresh run. The caller must have joined all
        // worker threads from any previous run.
        void prepare_start(const std::array<int, max_ports> &sockets);
        // close all sockets provided using `prepare_start()`
        void close_sockets();

        // simple getters

        [[nodiscard]] std::chrono::milliseconds callback_period() const;
        // Server port and connected socket for the port at `index`.
        // Returns an error if `index` is not in [0, max_ports).
        [[nodiscard]] std::expected<std::uint16_t, std::string>
        port(std::size_t index) const;
        [[nodiscard]] std::expected<int, std::string>
        socket(std::size_t index) const;
        [[nodiscard]] std::string ip_address() const;
        [[nodiscard]] bool has_callback() const;

        // Whether the user has explicitly requested stopping all background threads of a `TcpReader` or a fatal error
        // has occured and a stop request has been issued.
        [[nodiscard]] bool stop_requested() const;
        // Request stopping all the background threads of a `TcpReader`
        void request_stop();

        // Blocks until deadline or a stop request. Returns true if stopped.
        [[nodiscard]] bool wait_until(Clock::time_point deadline);

        void invoke_callback(const CombinedOutputs &outputs) const;

        // Processes a line received from the server.
        // The line will be parsed to a double. If the parsing succeeds, the parsed value will be recorded to `latest_values`.
        // Returns an error if `index` is out of range. Malformed or empty lines are silently ignored.
        [[nodiscard]] std::expected<void, std::string>
        handle_line(std::size_t index, std::string_view line);

        // Creates a snapshot of the most recent recevied values from all server ports
        [[nodiscard]] CombinedOutputs take_snapshot();

        // Use to record a fatal runtime error that can't be propagated directly from a function.
        // For e.g when encountring and error while running a background thread.
        //
        // Since errors reported using this function are considered fatal, this function will immediately issue
        // a stop request using `request_stop()` after the error has been recorded.
        void record_runtime_error(std::string message);

        // Returns all the errors recorded using `record_runtime_error()`
        [[nodiscard]] std::vector<std::string> errors() const;

    private:
        // Validates that `index` is in [0, max_ports) and returns it.
        // An out-of-range index is a hard error: silently wrapping it would
        // corrupt another port's data.
        [[nodiscard]] static std::expected<std::size_t, std::string>
        checked_index(std::size_t index);
        [[nodiscard]] static std::uint64_t now_ms();

        std::chrono::milliseconds callback_period_;
        TcpReader::Callback callback_;
        TcpReader::Ports ports_;
        std::string ip_address_;

        // socket file descriptors
        std::array<int, max_ports> sockets_{-1, -1, -1};

        std::atomic<bool> stop_requested_{false};

        // Most recent value per port, replaced by readers and consumed/reset by
        // the callback thread.
        mutable std::mutex values_mutex_;
        std::array<ValueSlot, max_ports> latest_values_{};

        mutable std::mutex errors_mutex_;
        std::vector<std::string> runtime_errors_;

        // Used to interrupt the callback thread's timed wait on stop().
        mutable std::mutex callback_mutex_;
        std::condition_variable callback_cv_;
    };

} // namespace tcp_reader::detail

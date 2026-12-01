#include "tcp_reader_state.hpp"

#include <charconv>
#include <chrono>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace tcp_reader::detail
{
    TcpReaderState::TcpReaderState(std::chrono::milliseconds callback_period,
                                   TcpReader::Callback callback,
                                   TcpReader::Ports ports,
                                   std::string ip_address)
        : callback_period_(callback_period),
          callback_(std::move(callback)),
          ports_(ports),
          ip_address_(std::move(ip_address))
    {
    }

    TcpReaderState::~TcpReaderState()
    {
        close_sockets();
    }

    void TcpReaderState::prepare_start(
        const std::array<int, max_ports> &sockets)
    {
        close_sockets();

        {
            const std::lock_guard lock(errors_mutex_);
            runtime_errors_.clear();
        }
        {
            const std::lock_guard lock(values_mutex_);
            latest_values_ = {};
        }

        stop_requested_.store(false);
        sockets_ = sockets;
    }

    void TcpReaderState::close_sockets()
    {
        for (int &socket : sockets_)
        {
            if (socket >= 0)
            {
                ::close(socket);
                socket = -1;
            }
        }
    }

    std::chrono::milliseconds
    TcpReaderState::callback_period() const
    {
        return callback_period_;
    }

    std::expected<std::uint16_t, std::string>
    TcpReaderState::port(std::size_t index) const
    {
        const auto checked = checked_index(index);
        if (!checked)
        {
            return std::unexpected(checked.error());
        }
        return ports_[*checked];
    }

    std::expected<int, std::string>
    TcpReaderState::socket(std::size_t index) const
    {
        const auto checked = checked_index(index);
        if (!checked)
        {
            return std::unexpected(checked.error());
        }
        return sockets_[*checked];
    }

    std::string TcpReaderState::ip_address() const
    {
        return ip_address_;
    }

    bool TcpReaderState::has_callback() const
    {
        return static_cast<bool>(callback_);
    }

    bool TcpReaderState::stop_requested() const
    {
        return stop_requested_.load();
    }

    void TcpReaderState::request_stop()
    {
        stop_requested_.store(true);

        // shutdown() wakes threads blocked in recv() without closing the file
        // descriptor out from under them.
        for (const int socket : sockets_)
        {
            if (socket >= 0)
            {
                ::shutdown(socket, SHUT_RDWR);
            }
        }

        callback_cv_.notify_all();
    }

    bool TcpReaderState::wait_until(Clock::time_point deadline)
    {
        std::unique_lock lock(callback_mutex_);
        return callback_cv_.wait_until(lock, deadline, [this]
                                       { return stop_requested_.load(); });
    }

    void TcpReaderState::invoke_callback(
        const CombinedOutputs &outputs) const
    {
        callback_(outputs);
    }

    std::expected<void, std::string>
    TcpReaderState::handle_line(std::size_t index, std::string_view line)
    {
        const auto checked = checked_index(index);
        if (!checked)
        {
            return std::unexpected(checked.error());
        }

        if (line.empty())
        {
            return {};
        }

        double parsed = 0.0;
        const char *const begin = line.data();
        const char *const end = begin + line.size();
        const auto result = std::from_chars(begin, end, parsed);

        // A malformed packet is not fatal. So in this case we just ignore it
        if (result.ec != std::errc{} || result.ptr != end)
        {
            return {};
        }

        Value value{parsed, std::string(line)};
        const std::lock_guard lock(values_mutex_);
        latest_values_[*checked] = std::move(value);
        return {};
    }

    CombinedOutputs TcpReaderState::take_snapshot()
    {
        CombinedOutputs outputs;
        outputs.timestamp_ms = now_ms();

        const std::lock_guard lock(values_mutex_);
        outputs.out1 = std::move(latest_values_[0]);
        outputs.out2 = std::move(latest_values_[1]);
        outputs.out3 = std::move(latest_values_[2]);
        latest_values_[0].reset();
        latest_values_[1].reset();
        latest_values_[2].reset();

        return outputs;
    }

    void TcpReaderState::record_runtime_error(std::string message)
    {
        {
            const std::lock_guard lock(errors_mutex_);
            runtime_errors_.push_back(std::move(message));
        }
        request_stop();
    }

    std::vector<std::string> TcpReaderState::errors() const
    {
        const std::lock_guard lock(errors_mutex_);
        return runtime_errors_;
    }

    std::expected<std::size_t, std::string>
    TcpReaderState::checked_index(std::size_t index)
    {
        if (index >= static_cast<std::size_t>(max_ports))
        {
            return std::unexpected(
                std::format("port index {} is out of range [0, {})",
                            index,
                            max_ports));
        }
        return index;
    }

    std::uint64_t TcpReaderState::now_ms()
    {
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        const auto millis =
            std::chrono::duration_cast<std::chrono::milliseconds>(now);
        return static_cast<std::uint64_t>(millis.count());
    }

} // namespace tcp_reader::detail

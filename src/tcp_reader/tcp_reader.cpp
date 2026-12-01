#include "tcp_reader/tcp_reader.hpp"

#include "tcp_reader_state.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace tcp_reader
{
    namespace
    {
        constexpr std::size_t max_receive_bytes = 1024;
        // upper bound to how much receive buffer grows
        constexpr std::size_t max_receive_buffer_size = 1024 * 1024; // 1 MiB

        [[nodiscard]] std::string error_message(int error_code)
        {
            return std::error_code(error_code, std::generic_category())
                .message();
        }

        [[nodiscard]] std::expected<int, std::string>
        connect_socket(std::uint16_t port, const in_addr &ip_address)
        {
            const int socket = ::socket(AF_INET, SOCK_STREAM, 0);
            if (socket < 0)
            {
                return std::unexpected(
                    std::format("port {}: socket() failed: {}",
                                port,
                                error_message(errno)));
            }

            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = htons(port);
            address.sin_addr = ip_address;

            if (::connect(socket,
                          reinterpret_cast<const sockaddr *>(&address),
                          static_cast<socklen_t>(sizeof(address))) < 0)
            {
                const int error_code = errno;
                ::close(socket);
                return std::unexpected(
                    std::format("port {}: connect() failed: {}",
                                port,
                                error_message(error_code)));
            }

            return socket;
        }

        [[nodiscard]] std::expected<void, std::string> process_buffer(
            const std::shared_ptr<detail::TcpReaderState> &state,
            std::size_t index,
            std::string &buffer)
        {
            const std::size_t last_newline = buffer.rfind('\n');
            if (last_newline == std::string::npos)
            {
                return {};
            }

            // Only the most recent complete line matters for the next snapshot.
            // Any earlier complete lines are discarded without being parsed.
            const std::size_t previous_newline =
                last_newline == 0 ? std::string::npos
                                  : buffer.rfind('\n', last_newline - 1);
            const std::size_t line_start =
                previous_newline == std::string::npos
                    ? 0
                    : previous_newline + 1;

            if (line_start < last_newline)
            {
                const auto handled = state->handle_line(
                    index,
                    std::string_view(buffer).substr(line_start,
                                                    last_newline - line_start));
                if (!handled)
                {
                    return std::unexpected(handled.error());
                }
            }

            // All complete lines have been consumed; keep only the trailing
            // partial line (if any).
            buffer.erase(0, last_newline + 1);
            return {};
        }

        // Receives whatever is currently available on one port and records any
        // complete lines into the shared state. Returns false on a fatal error,
        // which has already been recorded. State-access errors are returned to
        // the caller so they can be reported as fatal.
        [[nodiscard]] std::expected<bool, std::string> receive_available(
            const std::shared_ptr<detail::TcpReaderState> &state,
            std::size_t index,
            std::string &buffer,
            std::array<char, max_receive_bytes> &chunk)
        {
            const auto port = state->port(index);
            if (!port)
            {
                return std::unexpected(port.error());
            }

            const auto socket = state->socket(index);
            if (!socket)
            {
                return std::unexpected(socket.error());
            }

            const ssize_t received =
                ::recv(*socket, chunk.data(), chunk.size(), 0);

            if (received > 0)
            {
                buffer.append(chunk.data(), static_cast<std::size_t>(received));

                const auto processed = process_buffer(state, index, buffer);
                if (!processed)
                {
                    return std::unexpected(processed.error());
                }

                // The buffer only holds an incomplete trailing line. If that
                // single line grows past the cap, drop it instead of letting
                // the receive buffer grow without bound.
                if (buffer.size() > max_receive_buffer_size)
                {
                    buffer.clear();
                }
                return true;
            }

            if (received == 0)
            {
                // Peer closed the connection. If a stop was requested this is
                // the expected wake-up from shutdown().
                if (!state->stop_requested())
                {
                    state->record_runtime_error(std::format(
                        "port {}: connection closed by peer",
                        *port));
                }
                return false;
            }

            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
            {
                return true;
            }

            if (!state->stop_requested())
            {
                state->record_runtime_error(
                    std::format("port {}: recv() failed: {}",
                                *port,
                                error_message(errno)));
            }
            return false;
        }

        // Single producer thread: waits for any of the TCP connections to
        // become readable and drains the ready ones into the shared state.
        void poll_loop(std::shared_ptr<detail::TcpReaderState> state)
        {
            std::array<pollfd, max_ports> fds{};
            std::array<std::uint16_t, max_ports> ports{};
            for (std::size_t i = 0; i < max_ports; ++i)
            {
                const auto socket = state->socket(i);
                if (!socket)
                {
                    state->record_runtime_error(socket.error());
                    return;
                }

                const auto port = state->port(i);
                if (!port)
                {
                    state->record_runtime_error(port.error());
                    return;
                }

                fds[i].fd = *socket;
                fds[i].events = POLLIN;
                fds[i].revents = 0;
                ports[i] = *port;
            }

            std::array<std::string, max_ports> buffers{};
            std::array<char, max_receive_bytes> chunk{};

            while (!state->stop_requested())
            {
                const int ready = ::poll(fds.data(),
                                         static_cast<nfds_t>(fds.size()),
                                         -1);
                if (ready < 0)
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }
                    if (!state->stop_requested())
                    {
                        state->record_runtime_error(
                            std::format("poll() failed: {}",
                                        error_message(errno)));
                    }
                    return;
                }

                if (ready == 0)
                {
                    continue;
                }

                for (std::size_t i = 0; i < fds.size(); ++i)
                {
                    const short revents = fds[i].revents;
                    if (revents == 0)
                    {
                        continue;
                    }

                    if ((revents & POLLNVAL) != 0)
                    {
                        if (!state->stop_requested())
                        {
                            state->record_runtime_error(std::format(
                                "port {}: poll() reported an invalid socket",
                                ports[i]));
                        }
                        return;
                    }

                    // A hang-up is only final once recv() drains the remaining
                    // buffered data and returns 0.
                    if ((revents & (POLLIN | POLLHUP | POLLERR)) != 0)
                    {
                        const auto received = receive_available(
                            state, i, buffers[i], chunk);
                        if (!received)
                        {
                            state->record_runtime_error(received.error());
                            return;
                        }
                        if (!*received)
                        {
                            return;
                        }
                    }
                }
            }
        }

        void callback_loop(std::shared_ptr<detail::TcpReaderState> state)
        {
            using Clock = detail::TcpReaderState::Clock;

            auto next_deadline = Clock::now() + state->callback_period();

            while (!state->stop_requested())
            {
                if (state->wait_until(next_deadline))
                {
                    break;
                }

                const CombinedOutputs outputs = state->take_snapshot();
                state->invoke_callback(outputs);

                // the callback's own execution time is part of the period.
                const auto period = state->callback_period();
                next_deadline += period;
            }
        }
    } // namespace

    std::expected<in_addr, std::string>
    parse_ipv4_address(std::string_view text)
    {
        in_addr ip_address{};
        const std::string value{text};
        if (::inet_pton(AF_INET, value.c_str(), &ip_address) != 1)
        {
            return std::unexpected(
                std::format("invalid IPv4 address: '{}'", text));
        }
        return ip_address;
    }

    std::string CombinedOutputs::to_json() const
    {
        const auto render = [](const std::optional<Value> &value) -> std::string
        {
            if (!value.has_value())
            {
                return "\"--\"";
            }
            // `text` is a validated numeric token, so it needs no escaping.
            return std::format("\"{}\"", value->text);
        };

        return std::format(
            R"({{"timestamp": {}, "out1": {}, "out2": {}, "out3": {}}})",
            timestamp_ms,
            render(out1),
            render(out2),
            render(out3));
    }

    TcpReader::TcpReader(std::chrono::milliseconds callback_period,
                         Callback callback)
        : TcpReader(callback_period,
                    std::move(callback),
                    Ports{static_cast<std::uint16_t>(4001),
                          static_cast<std::uint16_t>(4002),
                          static_cast<std::uint16_t>(4003)},
                    std::string{default_ip_address})
    {
    }

    TcpReader::TcpReader(std::chrono::milliseconds callback_period,
                         Callback callback,
                         std::string ip_address)
        : TcpReader(callback_period,
                    std::move(callback),
                    Ports{static_cast<std::uint16_t>(4001),
                          static_cast<std::uint16_t>(4002),
                          static_cast<std::uint16_t>(4003)},
                    std::move(ip_address))
    {
    }

    TcpReader::TcpReader(std::chrono::milliseconds callback_period,
                         Callback callback,
                         Ports ports)
        : TcpReader(callback_period,
                    std::move(callback),
                    ports,
                    std::string{default_ip_address})
    {
    }

    TcpReader::TcpReader(std::chrono::milliseconds callback_period,
                         Callback callback,
                         Ports ports,
                         std::string ip_address)
        : state_(std::make_shared<detail::TcpReaderState>(
              callback_period,
              std::move(callback),
              ports,
              std::move(ip_address)))
    {
    }

    TcpReader::~TcpReader()
    {
        this->wait();
    }

    std::expected<void, std::string> TcpReader::start()
    {
        const std::lock_guard lock(lifecycle_mutex_);

        if (running_.load())
        {
            return std::unexpected(
                "TcpReader::start(): reader is already running");
        }
        if (state_->callback_period().count() <= 0)
        {
            return std::unexpected(
                "TcpReader::start(): callback period must be positive");
        }
        if (!state_->has_callback())
        {
            return std::unexpected(
                "TcpReader::start(): callback must not be empty");
        }

        const auto ip_address = parse_ipv4_address(state_->ip_address());
        if (!ip_address.has_value())
        {
            return std::unexpected(ip_address.error());
        }

        // Establish every connection before any thread is started so that
        // connection errors can be returned synchronously to the caller.
        std::array<int, max_ports> connected{-1, -1, -1};
        for (std::size_t i = 0; i < connected.size(); ++i)
        {
            const auto port = state_->port(i);
            if (!port.has_value())
            {
                for (const int socket : connected)
                {
                    if (socket >= 0)
                    {
                        ::close(socket);
                    }
                }
                return std::unexpected(port.error());
            }

            const auto result = connect_socket(*port, *ip_address);
            if (!result.has_value())
            {
                for (const int socket : connected)
                {
                    if (socket >= 0)
                    {
                        ::close(socket);
                    }
                }
                return std::unexpected(result.error());
            }
            connected[i] = *result;
        }

        state_->prepare_start(connected);
        running_.store(true);

        // One producer thread polls all the TCP connections; the callback runs
        // on its own thread so slow callbacks never stall data reception.
        join_handlers_.emplace_back(poll_loop, state_);
        join_handlers_.emplace_back(callback_loop, state_);

        return {};
    }

    void TcpReader::stop()
    {
        const std::lock_guard lock(lifecycle_mutex_);

        if (!join_handlers_.empty())
        {
            state_->request_stop();
            for (std::thread &thread : join_handlers_)
            {
                if (thread.joinable())
                {
                    thread.join();
                }
            }
            join_handlers_.clear();
        }

        state_->close_sockets();
        running_.store(false);
    }

    void TcpReader::wait()
    {
        const std::lock_guard lock(lifecycle_mutex_);
        
        // Wait until all the worker threads finish
        for (std::thread &thread : join_handlers_)
        {
            if (thread.joinable())
            {
                thread.join();
            }
        }
        join_handlers_.clear();

        state_->close_sockets();
    }

    std::vector<std::string> TcpReader::runtime_errors() const
    {
        return state_->errors();
    }

    bool TcpReader::running() const
    {
        return running_.load();
    }

} // namespace tcp_reader

#include "snapshot_consumer.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <print>
#include <string>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

#include "control_channel/control_message.hpp"

namespace
{
    constexpr double threshold = 3.0;

    constexpr std::uint16_t above_frequency = 1000;
    constexpr std::uint16_t above_amplitude = 8000;
    constexpr std::uint16_t below_frequency = 2000;
    constexpr std::uint16_t below_amplitude = 4000;

    [[nodiscard]] std::string error_message(int error_code)
    {
        return std::error_code(error_code, std::generic_category()).message();
    }

    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string>
    build_write_message(const char *label,
                        control_channel::Object object,
                        control_channel::Property property,
                        std::uint16_t value)
    {
        auto bytes = control_channel::ControlMessage::builder()
                         .write()
                         .object(object)
                         .property(property)
                         .value(value)
                         .serialize();

        if (!bytes)
        {
            return std::unexpected(std::string{"failed to build "} + label +
                                   " message: " + bytes.error());
        }
        return bytes;
    }
} // namespace

std::expected<SnapshotConsumer, std::string>
SnapshotConsumer::create(std::string ip_address, std::uint16_t control_port)
{
    const auto server_ip = tcp_reader::parse_ipv4_address(ip_address);
    if (!server_ip.has_value())
    {
        return std::unexpected(server_ip.error());
    }

    auto above_freq = build_write_message("above-frequency",
                                         control_channel::Object::sine,
                                         control_channel::Property::frequency,
                                         above_frequency);
    if (!above_freq)
    {
        return std::unexpected(above_freq.error());
    }

    auto above_ampl = build_write_message("above-amplitude",
                                         control_channel::Object::sine,
                                         control_channel::Property::amplitude,
                                         above_amplitude);
    if (!above_ampl)
    {
        return std::unexpected(above_ampl.error());
    }

    auto below_freq = build_write_message("below-frequency",
                                         control_channel::Object::sine,
                                         control_channel::Property::frequency,
                                         below_frequency);
    if (!below_freq)
    {
        return std::unexpected(below_freq.error());
    }

    auto below_ampl = build_write_message("below-amplitude",
                                         control_channel::Object::sine,
                                         control_channel::Property::amplitude,
                                         below_amplitude);
    if (!below_ampl)
    {
        return std::unexpected(below_ampl.error());
    }

    const int socket_fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (socket_fd < 0)
    {
        return std::unexpected("failed to create UDP socket: " +
                               error_message(errno));
    }

    return SnapshotConsumer{socket_fd,
                            *server_ip,
                            control_port,
                            std::move(*above_freq),
                            std::move(*above_ampl),
                            std::move(*below_freq),
                            std::move(*below_ampl)};
}

SnapshotConsumer::SnapshotConsumer(int socket_fd,
                                   in_addr server_ip,
                                   std::uint16_t control_port,
                                   std::vector<std::uint8_t> above_freq,
                                   std::vector<std::uint8_t> above_ampl,
                                   std::vector<std::uint8_t> below_freq,
                                   std::vector<std::uint8_t> below_ampl)
    : above_freq_(std::move(above_freq)),
      above_ampl_(std::move(above_ampl)),
      below_freq_(std::move(below_freq)),
      below_ampl_(std::move(below_ampl)),
      socket_fd_(socket_fd)
{
    server_address_.sin_family = AF_INET;
    server_address_.sin_port = htons(control_port);
    server_address_.sin_addr = server_ip;
}

SnapshotConsumer::~SnapshotConsumer()
{
    if (socket_fd_ >= 0)
    {
        ::close(socket_fd_);
    }
}

SnapshotConsumer::SnapshotConsumer(SnapshotConsumer &&other)
    : last_out3_(other.last_out3_),
      above_freq_(std::move(other.above_freq_)),
      above_ampl_(std::move(other.above_ampl_)),
      below_freq_(std::move(other.below_freq_)),
      below_ampl_(std::move(other.below_ampl_)),
      socket_fd_(std::exchange(other.socket_fd_, -1)),
      server_address_(other.server_address_)
{
}

SnapshotConsumer &SnapshotConsumer::operator=(SnapshotConsumer &&other)
{
    if (this != &other)
    {
        if (socket_fd_ >= 0)
        {
            ::close(socket_fd_);
        }

        last_out3_ = other.last_out3_;
        above_freq_ = std::move(other.above_freq_);
        above_ampl_ = std::move(other.above_ampl_);
        below_freq_ = std::move(other.below_freq_);
        below_ampl_ = std::move(other.below_ampl_);
        socket_fd_ = std::exchange(other.socket_fd_, -1);
        server_address_ = other.server_address_;
    }
    return *this;
}

bool SnapshotConsumer::send_udp_message(
    const std::vector<std::uint8_t> &message)
{
    if (socket_fd_ < 0)
    {
        return false;
    }

    const ssize_t sent = ::sendto(
        socket_fd_,
        message.data(),
        message.size(),
        0,
        reinterpret_cast<const sockaddr *>(&server_address_),
        static_cast<socklen_t>(sizeof(server_address_)));

    if (sent < 0)
    {
        std::println(stderr,
                     "Failed to send UDP message: {}",
                     error_message(errno));
        return false;
    }

    if (static_cast<std::size_t>(sent) != message.size())
    {
        std::println(stderr,
                     "Sent only {} of {} UDP bytes",
                     sent,
                     message.size());
        return false;
    }

    return true;
}

void SnapshotConsumer::operator()(const tcp_reader::CombinedOutputs &snapshot)
{
    std::println("{}", snapshot.to_json());
    std::fflush(stdout);
    if (!snapshot.out3.has_value())
    {
        return;
    }

    // Send control messages only on transitions.
    if (last_out3_ < threshold && snapshot.out3.value().parsed >= threshold)
    {
        const bool frequency_sent = send_udp_message(above_freq_);
        const bool amplitude_sent = send_udp_message(above_ampl_);
        if (!frequency_sent || !amplitude_sent)
        {
            std::println(stderr, "Failed to send above control messages");
        }
    }
    else if (last_out3_ >= threshold && snapshot.out3.value().parsed < threshold)
    {
        const bool frequency_sent = send_udp_message(below_freq_);
        const bool amplitude_sent = send_udp_message(below_ampl_);
        if (!frequency_sent || !amplitude_sent)
        {
            std::println(stderr, "Failed to send below control messages");
        }
    }

    last_out3_ = snapshot.out3.value().parsed;
}

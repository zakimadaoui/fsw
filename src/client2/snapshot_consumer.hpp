#pragma once

#include <cstdint>
#include <expected>
#include <netinet/in.h>
#include <string>
#include <vector>

#include "tcp_reader/tcp_reader.hpp"

// Consumes TcpReader snapshots. Prints each snapshot and sends the configured
// control messages to the server's UDP control channel when output 3 crosses
// the threshold.
class SnapshotConsumer
{
public:
    inline static constexpr std::uint16_t default_control_port = 4000;

    // Pre-builds the control messages to send when crossing threashold and opens the UDP socket.
    // Returns an error if either step fails.
    //
    // `control_port` defaults to UDP port 4000
    [[nodiscard]] static std::expected<SnapshotConsumer, std::string>
    create(std::string ip_address = std::string{tcp_reader::default_ip_address},
           std::uint16_t control_port = default_control_port);

    ~SnapshotConsumer();

    SnapshotConsumer(const SnapshotConsumer &) = delete;
    SnapshotConsumer &operator=(const SnapshotConsumer &) = delete;

    SnapshotConsumer(SnapshotConsumer &&other);
    SnapshotConsumer &operator=(SnapshotConsumer &&other);

    // Sends the complete message as a single UDP datagram to the control
    // server. Returns false if the socket is not open or the
    // datagram could not be sent in full.
    [[nodiscard]] bool send_udp_message(const std::vector<std::uint8_t> &message);

    void operator()(const tcp_reader::CombinedOutputs &snapshot);

private:
    SnapshotConsumer(int socket_fd,
                     in_addr server_ip,
                     std::uint16_t control_port,
                     std::vector<std::uint8_t> above_freq,
                     std::vector<std::uint8_t> above_ampl,
                     std::vector<std::uint8_t> below_freq,
                     std::vector<std::uint8_t> below_ampl);

    double last_out3_ = 0.0;
    std::vector<std::uint8_t> above_freq_;
    std::vector<std::uint8_t> above_ampl_;
    std::vector<std::uint8_t> below_freq_;
    std::vector<std::uint8_t> below_ampl_;
    int socket_fd_{-1};
    sockaddr_in server_address_{};
};

#include "snapshot_consumer.hpp"

#include "test/test_framework.hpp"

#include <arpa/inet.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <netinet/in.h>
#include <optional>
#include <string>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace
{
    using tcp_reader::CombinedOutputs;

    // Expected wire format of the four control writes.
    const std::vector<std::uint8_t> above_frequency_bytes{
        0x00, 0x02, 0x00, 0x01, 0x00, 0xFF, 0x03, 0xE8}; // 1000 Hz
    const std::vector<std::uint8_t> above_amplitude_bytes{
        0x00, 0x02, 0x00, 0x01, 0x00, 0xAA, 0x1F, 0x40}; // 8000
    const std::vector<std::uint8_t> below_frequency_bytes{
        0x00, 0x02, 0x00, 0x01, 0x00, 0xFF, 0x07, 0xD0}; // 2000 Hz (2 Hz)
    const std::vector<std::uint8_t> below_amplitude_bytes{
        0x00, 0x02, 0x00, 0x01, 0x00, 0xAA, 0x0F, 0xA0}; // 4000

    CombinedOutputs output3(double value)
    {
        CombinedOutputs outputs;
        outputs.timestamp_ms = 1709286246830ULL;
        outputs.out3 = CombinedOutputs::Value{value, std::to_string(value)};
        return outputs;
    }

    CombinedOutputs without_output3()
    {
        CombinedOutputs outputs;
        outputs.timestamp_ms = 1709286246830ULL;
        return outputs;
    }

    class UdpReceiver
    {
    public:
        UdpReceiver()
        {
            fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
            if (fd_ < 0)
            {
                return;
            }

            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = 0; // ask the kernel for an ephemeral port
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

            if (::bind(fd_,
                       reinterpret_cast<const sockaddr *>(&address),
                       static_cast<socklen_t>(sizeof(address))) < 0)
            {
                ::close(fd_);
                fd_ = -1;
                return;
            }

            // get the port number assigned by the kernel
            socklen_t length = static_cast<socklen_t>(sizeof(address));
            if (::getsockname(fd_,
                              reinterpret_cast<sockaddr *>(&address),
                              &length) < 0)
            {
                ::close(fd_);
                fd_ = -1;
                return;
            }
            port_ = ntohs(address.sin_port);

            timeval timeout{};
            timeout.tv_sec = 0;
            timeout.tv_usec = 100000; // 100ms
            (void)::setsockopt(fd_,
                               SOL_SOCKET,
                               SO_RCVTIMEO,
                               &timeout,
                               static_cast<socklen_t>(sizeof(timeout)));
        }

        ~UdpReceiver()
        {
            if (fd_ >= 0)
            {
                ::close(fd_);
            }
        }

        UdpReceiver(const UdpReceiver &) = delete;
        UdpReceiver &operator=(const UdpReceiver &) = delete;

        [[nodiscard]] bool valid() const
        {
            return fd_ >= 0;
        }

        [[nodiscard]] std::uint16_t port() const
        {
            return port_;
        }

        // Returns the next datagram, or nullopt when nothing arrives before the
        // receive timeout.
        [[nodiscard]] std::optional<std::vector<std::uint8_t>> receive()
        {
            std::array<std::uint8_t, 64> buffer{};
            const ssize_t received =
                ::recv(fd_, buffer.data(), buffer.size(), 0);
            if (received < 0)
            {
                return std::nullopt;
            }

            return std::vector<std::uint8_t>(
                buffer.begin(),
                buffer.begin() + static_cast<std::ptrdiff_t>(received));
        }

    private:
        int fd_{-1};
        std::uint16_t port_{};
    };
} // namespace

TEST_CASE(snapshot_consumer_create_rejects_malformed_address)
{
    const auto invalid =
        SnapshotConsumer::create("999.999.999.999", 4000);
    ASSERT(!invalid.has_value());
    ASSERT(invalid.error().find("invalid IPv4 address") != std::string::npos);

    const auto empty = SnapshotConsumer::create("", 4000);
    ASSERT(!empty.has_value());
    ASSERT(empty.error().find("invalid IPv4 address") != std::string::npos);
}

TEST_CASE(snapshot_consumer_send_reports_sendto_failure)
{
    // A broadcast destination without SO_BROADCAST makes sendto() fail with
    // EACCES, exercising the real sendto() error path.
    auto consumer =
        SnapshotConsumer::create("255.255.255.255", 4000);
    ASSERT_MSG(consumer.has_value(), consumer.error().c_str());

    ASSERT(!consumer->send_udp_message(above_frequency_bytes));
}

TEST_CASE(snapshot_consumer_sends_control_writes_on_threshold_crossings)
{
    UdpReceiver receiver;
    ASSERT(receiver.valid());

    auto consumer =
        SnapshotConsumer::create("127.0.0.1", receiver.port());
    ASSERT_MSG(consumer.has_value(), consumer.error().c_str());

    // Start below the threshold: last_out3_ is 0.0, so this is not a crossing.
    (*consumer)(output3(2.9));
    ASSERT(!receiver.receive().has_value());

    // 3.0 is inclusive: crossing upwards sends frequency + amplitude writes.
    (*consumer)(output3(3.0));
    const auto above_frequency = receiver.receive();
    const auto above_amplitude = receiver.receive();
    ASSERT(above_frequency.has_value());
    ASSERT(*above_frequency == above_frequency_bytes);
    ASSERT(above_amplitude.has_value());
    ASSERT(*above_amplitude == above_amplitude_bytes);

    // Remaining above the threshold must not repeat the writes.
    (*consumer)(output3(4.5));
    ASSERT(!receiver.receive().has_value());

    // Crossing back down (strictly below 3.0) sends the other pair.
    (*consumer)(output3(2.9));
    const auto below_frequency = receiver.receive();
    const auto below_amplitude = receiver.receive();
    ASSERT(below_frequency.has_value());
    ASSERT(*below_frequency == below_frequency_bytes);
    ASSERT(below_amplitude.has_value());
    ASSERT(*below_amplitude == below_amplitude_bytes);

    // And remaining below must not repeat them either.
    (*consumer)(output3(0.0));
    ASSERT(!receiver.receive().has_value());
}

TEST_CASE(snapshot_consumer_send_reports_closed_socket)
{
    UdpReceiver receiver;
    ASSERT(receiver.valid());

    auto consumer =
        SnapshotConsumer::create("127.0.0.1", receiver.port());
    ASSERT_MSG(consumer.has_value(), consumer.error().c_str());

    // Moving out leaves `consumer` owning no socket, which must be reported
    // instead of silently dropping the datagram.
    SnapshotConsumer moved = std::move(*consumer);
    ASSERT(!consumer->send_udp_message(above_frequency_bytes));

    (*consumer)(output3(3.0));
    ASSERT(!receiver.receive().has_value());
}

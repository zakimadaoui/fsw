#pragma once

#include <cstdint>
#include <string_view>

namespace mock
{
    // Minimal loopback TCP server used to exercise TcpReader deterministically.
    class MockServer
    {
    public:
        MockServer();
        ~MockServer();

        MockServer(const MockServer &) = delete;
        MockServer &operator=(const MockServer &) = delete;

        [[nodiscard]] bool valid() const;
        [[nodiscard]] std::uint16_t port() const;

        bool accept_one();
        bool send_text(std::string_view text);
        void close_client();

    private:
        void close_listener();

        int listener_{-1};
        int client_{-1};
        std::uint16_t port_{};
    };

} // namespace mock

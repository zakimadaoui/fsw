#include "mock/mock_server.hpp"

#include <arpa/inet.h>
#include <cstddef>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace mock
{
    MockServer::MockServer()
    {
        listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listener_ < 0)
        {
            return;
        }

        int reuse = 1;
        (void)::setsockopt(listener_,
                           SOL_SOCKET,
                           SO_REUSEADDR,
                           &reuse,
                           static_cast<socklen_t>(sizeof(reuse)));

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = 0; // ask the kernel for a free port
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

        if (::bind(listener_,
                   reinterpret_cast<const sockaddr *>(&address),
                   static_cast<socklen_t>(sizeof(address))) < 0)
        {
            close_listener();
            return;
        }

        if (::listen(listener_, 4) < 0)
        {
            close_listener();
            return;
        }

        socklen_t length = static_cast<socklen_t>(sizeof(address));
        if (::getsockname(listener_,
                          reinterpret_cast<sockaddr *>(&address),
                          &length) < 0)
        {
            close_listener();
            return;
        }
        port_ = ntohs(address.sin_port);
    }

    MockServer::~MockServer()
    {
        close_client();
        close_listener();
    }

    bool MockServer::valid() const
    {
        return listener_ >= 0;
    }

    std::uint16_t MockServer::port() const
    {
        return port_;
    }

    bool MockServer::accept_one()
    {
        close_client();
        client_ = ::accept(listener_, nullptr, nullptr);
        return client_ >= 0;
    }

    bool MockServer::send_text(std::string_view text)
    {
        if (client_ < 0)
        {
            return false;
        }

        std::size_t sent = 0;
        while (sent < text.size())
        {
            const ssize_t written =
                ::send(client_,
                       text.data() + sent,
                       text.size() - sent,
                       MSG_NOSIGNAL);
            if (written <= 0)
            {
                return false;
            }
            sent += static_cast<std::size_t>(written);
        }
        return true;
    }

    void MockServer::close_client()
    {
        if (client_ >= 0)
        {
            ::shutdown(client_, SHUT_RDWR);
            ::close(client_);
            client_ = -1;
        }
    }

    void MockServer::close_listener()
    {
        if (listener_ >= 0)
        {
            ::close(listener_);
            listener_ = -1;
        }
    }

} // namespace mock

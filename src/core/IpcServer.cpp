#include "core/IpcServer.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace ho {

IpcServer::~IpcServer() {
    stop();
}

std::string IpcServer::defaultSocketPath() {
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    const char* his = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
    std::string dir = (runtime && *runtime) ? std::string(runtime) : std::string("/tmp");
    if (his && *his) {
        return dir + "/hypr-overview-" + std::string(his) + ".sock";
    }
    return dir + "/hypr-overview.sock";
}

bool IpcServer::start(const std::string& socketPath, Handler handler) {
    stop();
    socketPath_ = socketPath;
    handler_ = std::move(handler);

    if (socketPath_.size() >= sizeof(sockaddr_un::sun_path)) {
        return false;
    }

    // Remove stale socket if no live server responds
    ::unlink(socketPath_.c_str());

    serverFd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (serverFd_ < 0) return false;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socketPath_.c_str(), sizeof(addr.sun_path) - 1);

    if (::bind(serverFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(serverFd_);
        serverFd_ = -1;
        return false;
    }

    ::chmod(socketPath_.c_str(), 0600);

    if (::listen(serverFd_, 16) < 0) {
        ::close(serverFd_);
        serverFd_ = -1;
        ::unlink(socketPath_.c_str());
        return false;
    }

    return true;
}

void IpcServer::stop() {
    if (serverFd_ >= 0) {
        ::close(serverFd_);
        serverFd_ = -1;
    }
    if (!socketPath_.empty()) {
        ::unlink(socketPath_.c_str());
        socketPath_.clear();
    }
}

void IpcServer::acceptPending() {
    if (serverFd_ < 0) return;

    while (true) {
        int clientFd = ::accept4(serverFd_, nullptr, nullptr, SOCK_CLOEXEC);
        if (clientFd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            break;
        }

        // Read line-delimited request with short timeout so a slow client cannot stall the loop
        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = 250000; // 250 ms
        ::setsockopt(clientFd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(clientFd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        std::string request;
        char buf[4096];
        constexpr size_t kMaxRequestBytes = 256 * 1024;
        while (request.size() < kMaxRequestBytes) {
            ssize_t n = ::read(clientFd, buf, sizeof(buf));
            if (n <= 0) break;
            request.append(buf, static_cast<size_t>(n));
            if (request.find('\n') != std::string::npos) break;
        }

        // Strip trailing newline / CR
        while (!request.empty() && (request.back() == '\n' || request.back() == '\r')) {
            request.pop_back();
        }

        std::string cmd;
        std::string payload;
        size_t sp = request.find(' ');
        if (sp == std::string::npos) {
            cmd = request;
        } else {
            cmd = request.substr(0, sp);
            payload = request.substr(sp + 1);
        }

        std::string reply = handler_ ? handler_(cmd, payload) : std::string("err: no handler");
        reply.push_back('\n');

        size_t sent = 0;
        while (sent < reply.size()) {
            ssize_t n = ::write(clientFd, reply.data() + sent, reply.size() - sent);
            if (n <= 0) break;
            sent += static_cast<size_t>(n);
        }

        ::close(clientFd);
    }
}

std::optional<std::string> IpcServer::sendCommand(
    const std::string& socketPath,
    const std::string& command,
    const std::string& payload,
    int timeoutMs
) {
    if (socketPath.size() >= sizeof(sockaddr_un::sun_path)) {
        return std::nullopt;
    }

    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return std::nullopt;

    timeval tv{};
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, socketPath.c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return std::nullopt;
    }

    std::string msg = command;
    if (!payload.empty()) {
        msg.push_back(' ');
        msg.append(payload);
    }
    msg.push_back('\n');

    size_t sent = 0;
    while (sent < msg.size()) {
        ssize_t n = ::write(fd, msg.data() + sent, msg.size() - sent);
        if (n <= 0) {
            ::close(fd);
            return std::nullopt;
        }
        sent += static_cast<size_t>(n);
    }
    ::shutdown(fd, SHUT_WR);

    std::string reply;
    char buf[4096];
    while (true) {
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        reply.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);

    while (!reply.empty() && (reply.back() == '\n' || reply.back() == '\r')) {
        reply.pop_back();
    }
    return reply;
}

} // namespace ho

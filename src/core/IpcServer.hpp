#pragma once

#include <functional>
#include <optional>
#include <string>

namespace ho {

class IpcServer {
public:
    using Handler = std::function<std::string(const std::string& command, const std::string& payload)>;

    IpcServer() = default;
    ~IpcServer();

    IpcServer(const IpcServer&) = delete;
    IpcServer& operator=(const IpcServer&) = delete;

    static std::string defaultSocketPath();

    bool start(const std::string& socketPath, Handler handler);
    void stop();

    int fd() const { return serverFd_; }
    const std::string& socketPath() const { return socketPath_; }

    // Accept and handle all pending client connections (non-blocking).
    void acceptPending();

    // Send a single command+payload to an already-running daemon.
    static std::optional<std::string> sendCommand(
        const std::string& socketPath,
        const std::string& command,
        const std::string& payload = "",
        int timeoutMs = 1500
    );

private:
    int serverFd_ = -1;
    std::string socketPath_;
    Handler handler_;
};

} // namespace ho

#include "core/IpcServer.hpp"
#include "wayland/WaylandApp.hpp"

#include <csignal>
#include <cstring>
#include <iostream>
#include <string>

namespace {

ho::WaylandApp* gApp = nullptr;

void signalHandler(int) {
    if (gApp) {
        gApp->requestQuit();
    }
}

void printUsage() {
    std::cout
        << "hypr-overview — Lightweight native C++ Wayland workspace overview for Hyprland & Noctalia\n\n"
        << "Usage:\n"
        << "  hypr-overview [daemon] [--config <path>] [--socket <path>]\n"
        << "  hypr-overview [--socket <path>] <command> [payload]\n\n"
        << "Commands:\n"
        << "  toggle              Toggle the overview\n"
        << "  open                Open the overview\n"
        << "  close               Close the overview\n"
        << "  cycle               Open or cycle workspace selection forward (Alt-Tab / Super+Tab)\n"
        << "  cycleBack           Open or cycle workspace selection backward (Super+Shift+Tab)\n"
        << "  reload              Reload config.json and active theme\n"
        << "  status              Print JSON daemon state\n"
        << "  set-theme <json>    Push a live Material 3 / Noctalia color palette\n"
        << "  set-config <json>   Push live runtime config overrides\n"
        << "  ping                Check if daemon is alive\n"
        << "  quit                Stop running daemon\n";
}

} // namespace

int main(int argc, char** argv) {
    std::string configPath;
    std::string socketPath = ho::IpcServer::defaultSocketPath();
    std::string command;
    std::string payload;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            printUsage();
            return 0;
        } else if ((arg == "-c" || arg == "--config") && i + 1 < argc) {
            configPath = argv[++i];
        } else if ((arg == "-s" || arg == "--socket") && i + 1 < argc) {
            socketPath = argv[++i];
        } else if (command.empty()) {
            command = arg;
        } else {
            if (!payload.empty()) payload.push_back(' ');
            payload += arg;
        }
    }

    // IPC client mode
    if (!command.empty() && command != "daemon") {
        auto resp = ho::IpcServer::sendCommand(socketPath, command, payload);
        if (!resp) {
            std::cerr << "hypr-overview: daemon is not running (socket: " << socketPath << ")\n";
            return 1;
        }
        std::cout << *resp << "\n";
        return (resp->rfind("err:", 0) == 0) ? 1 : 0;
    }

    // Daemon mode: avoid duplicate instance on same Hyprland session
    if (ho::IpcServer::sendCommand(socketPath, "ping", "", 300) == "pong") {
        std::cerr << "hypr-overview: daemon already running on " << socketPath << "\n";
        return 0;
    }

    ho::WaylandApp app;
    gApp = &app;
    std::signal(SIGINT, signalHandler);
    std::signal(SIGTERM, signalHandler);
    std::signal(SIGPIPE, SIG_IGN);

    if (!app.init(configPath, socketPath)) {
        return 1;
    }
    return app.run();
}

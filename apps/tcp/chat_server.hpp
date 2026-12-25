#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

#include "netlab/line_buffer.hpp"
#include "netlab/socket.hpp"

namespace netlab::chat {

struct ServerConfig {
    std::string host = "127.0.0.1";
    std::uint16_t port = 8080;
    std::size_t maxClients = 100;
    std::size_t maxLine = 1024;          // bytes per message
    std::size_t maxOutbox = 256 * 1024;  // queued bytes before a slow client is dropped
};

// Single-threaded, poll()-based broadcast chat server.
class ChatServer {
public:
    explicit ChatServer(ServerConfig config);  // binds and listens; throws on failure
    std::uint16_t port() const;
    void run();                   // blocks until stopFd() is written to
    int stopFd() const { return wakeWrite_.fd(); }  // write one byte to stop (signal safe)

private:
    using Clock = std::chrono::steady_clock;
    struct Client {
        Socket socket;
        std::string nick;
        std::string peer;
        LineBuffer input;
        std::string output;
        bool closing = false;     // flush output, half-close, then wait for the peer's FIN
        bool peerClosed = false;  // the peer's FIN has been received
        bool writeShut = false;   // our FIN has been sent
        bool dead = false;     // close now
        Clock::time_point closeDeadline{};
        Client(Socket s, std::string n, std::string p, std::size_t maxLine)
            : socket(std::move(s)), nick(std::move(n)), peer(std::move(p)), input(maxLine) {}
    };

    void acceptClients();
    void readClient(Client& client);
    void writeClient(Client& client);
    void handleLine(Client& client, const std::string& line);
    void send(Client& client, const std::string& message);
    void broadcast(const std::string& message, const Client* except);
    void leave(Client& client, const std::string& reason);
    void drop(Client& client, const std::string& reason);
    void reap();
    void shutdownAll();
    void discardInput(Client& client);
    bool nickTaken(const std::string& nick, const Client* except = nullptr) const;

    ServerConfig config_;
    Socket listener_;
    Socket wakeRead_;
    Socket wakeWrite_;
    std::map<int, Client> clients_;
    std::uint64_t nextGuest_ = 1;
    Clock::time_point acceptResume_{};
};

}  // namespace netlab::chat

#include "chat_server.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <system_error>
#include <utility>
#include <vector>

#include "netlab/logger.hpp"
#include "protocol.hpp"

namespace netlab::chat {

ChatServer::ChatServer(ServerConfig config) : config_(std::move(config)) {
    listener_ = listenTcp(config_.host, config_.port);
    setNonBlocking(listener_.fd());
    int fds[2];
    if (pipe2(fds, O_NONBLOCK | O_CLOEXEC) < 0)
        throw std::system_error(errno, std::generic_category(), "pipe2");
    wakeRead_ = Socket(fds[0]);
    wakeWrite_ = Socket(fds[1]);
}

std::uint16_t ChatServer::port() const { return localPort(listener_.fd()); }

void ChatServer::run() {
    log(LogLevel::Info, "listening on " + config_.host + ":" + std::to_string(port()));
    std::vector<pollfd> fds;
    while (true) {
        const bool accepting = Clock::now() >= acceptResume_;
        fds.clear();
        fds.push_back({wakeRead_.fd(), POLLIN, 0});
        fds.push_back({accepting ? listener_.fd() : -1, POLLIN, 0});
        bool timed = !accepting;
        for (const auto& [fd, c] : clients_) {
            short events = c.peerClosed ? 0 : POLLIN;
            if (!c.output.empty()) events |= POLLOUT;
            if (c.closing) timed = true;
            fds.push_back({fd, events, 0});
        }
        if (poll(fds.data(), fds.size(), timed ? 100 : -1) < 0) {
            if (errno == EINTR) continue;
            throw std::system_error(errno, std::generic_category(), "poll");
        }
        if (fds[0].revents != 0) break;

        for (std::size_t i = 2; i < fds.size(); ++i) {
            const auto it = clients_.find(fds[i].fd);
            if (it == clients_.end()) continue;
            Client& c = it->second;
            const short ev = fds[i].revents;
            if (!c.dead && !c.peerClosed && (ev & (POLLIN | POLLHUP | POLLERR)))
                c.closing ? discardInput(c) : readClient(c);
            else if (ev & (POLLHUP | POLLERR | POLLNVAL)) drop(c, "connection error");
            if (!c.dead && (ev & POLLOUT)) writeClient(c);
        }
        // Accept after client I/O so a reused descriptor never receives stale events.
        reap();
        if (fds[1].revents & POLLIN) acceptClients();
        reap();
    }
    shutdownAll();
}

void ChatServer::acceptClients() {
    while (true) {
        sockaddr_in addr{};
        socklen_t len = sizeof addr;
        Socket sock(accept4(listener_.fd(), reinterpret_cast<sockaddr*>(&addr), &len,
                            SOCK_NONBLOCK | SOCK_CLOEXEC));
        if (!sock.valid()) {
            if (errno == EINTR || errno == ECONNABORTED) continue;
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                // e.g. EMFILE: pause, otherwise poll() would spin on the pending connection.
                log(LogLevel::Error, std::string("accept: ") + std::strerror(errno));
                acceptResume_ = Clock::now() + std::chrono::seconds(1);
            }
            return;
        }
        if (clients_.size() >= config_.maxClients) {
            const char full[] = "ERR server full\n";
            (void)::send(sock.fd(), full, sizeof full - 1, MSG_NOSIGNAL);
            shutdown(sock.fd(), SHUT_WR);
            char ignored[512];  // drain what has arrived so close() is less likely to send RST
            (void)recv(sock.fd(), ignored, sizeof ignored, 0);
            log(LogLevel::Warn, "rejected connection: server full");
            continue;
        }
        char ip[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof ip);
        std::string nick;
        do {
            nick = "guest" + std::to_string(nextGuest_++);
        } while (nickTaken(nick));

        const int fd = sock.fd();
        const std::string peer = std::string(ip) + ":" + std::to_string(ntohs(addr.sin_port));
        Client& c = clients_.try_emplace(fd, std::move(sock), nick, peer, config_.maxLine)
                        .first->second;
        log(LogLevel::Info, "connected " + c.nick + " from " + c.peer);
        send(c, "* welcome " + c.nick + "; type /help for commands");
        broadcast("* " + c.nick + " joined", &c);
    }
}

void ChatServer::readClient(Client& c) {
    char buffer[4096];
    // One recv per poll event keeps a fast sender from starving the others.
    const ssize_t n = recv(c.socket.fd(), buffer, sizeof buffer, 0);
    if (n == 0) {  // orderly FIN from the peer
        c.peerClosed = true;
        leave(c, "disconnected");
        return;
    }
    if (n < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) drop(c, std::strerror(errno));
        return;
    }
    c.input.append(buffer, static_cast<std::size_t>(n));
    std::string line;
    while (!c.dead && !c.closing) {
        const auto result = c.input.next(line);
        if (result == LineBuffer::Result::NeedMore) break;
        if (result == LineBuffer::Result::TooLong) {
            send(c, "ERR line too long");
            leave(c, "line too long");
            break;
        }
        handleLine(c, line);
    }
}

// A closing client may still be sending. Closing with unread data would make the kernel
// send RST, which can destroy our last reply, so read and discard until FIN.
void ChatServer::discardInput(Client& c) {
    char buffer[4096];
    const ssize_t n = recv(c.socket.fd(), buffer, sizeof buffer, 0);
    if (n == 0) c.peerClosed = true;
    else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
        drop(c, std::strerror(errno));
}

void ChatServer::writeClient(Client& c) {
    if (c.output.empty()) return;
    const ssize_t n = ::send(c.socket.fd(), c.output.data(), c.output.size(), MSG_NOSIGNAL);
    if (n < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) drop(c, std::strerror(errno));
        return;
    }
    c.output.erase(0, static_cast<std::size_t>(n));
}

void ChatServer::handleLine(Client& c, const std::string& line) {
    const Command cmd = parseCommand(sanitize(line));
    switch (cmd.type) {
        case CommandType::Empty:
            break;
        case CommandType::Message:
            broadcast("[" + c.nick + "] " + cmd.argument, &c);
            break;
        case CommandType::Nick:
            if (!isValidNick(cmd.argument)) {
                send(c, "ERR nickname must be 1-20 of A-Z a-z 0-9 _ -");
            } else if (nickTaken(cmd.argument, &c)) {
                send(c, "ERR nickname in use");
            } else {
                const std::string old = std::exchange(c.nick, cmd.argument);
                send(c, "* you are now " + c.nick);
                broadcast("* " + old + " is now " + c.nick, &c);
            }
            break;
        case CommandType::Who: {
            std::string names;
            for (const auto& entry : clients_) {
                const Client& other = entry.second;
                if (other.dead || other.closing) continue;
                if (!names.empty()) names += ", ";
                names += other.nick;
            }
            send(c, "* online: " + names);
            break;
        }
        case CommandType::Help:
            send(c, "* commands: /nick <name>, /who, /help, /quit");
            break;
        case CommandType::Quit:
            send(c, "* bye");
            leave(c, "quit");
            break;
        case CommandType::Unknown:
            send(c, "ERR unknown command " + cmd.argument);
            break;
    }
}

void ChatServer::send(Client& c, const std::string& message) {
    if (c.dead) return;
    // Before judging a client slow, give the kernel a chance to take what is queued.
    if (c.output.size() + message.size() + 1 > config_.maxOutbox) writeClient(c);
    if (c.dead) return;
    if (c.output.size() + message.size() + 1 > config_.maxOutbox) {
        drop(c, "too slow (send queue full)");
        return;
    }
    c.output += message;
    c.output += '\n';
}

void ChatServer::broadcast(const std::string& message, const Client* except) {
    for (auto& entry : clients_) {
        Client& c = entry.second;
        if (&c != except && !c.closing) send(c, message);
    }
}

// Graceful departure: keep flushing queued output for up to 2 seconds.
void ChatServer::leave(Client& c, const std::string& reason) {
    if (c.dead || c.closing) return;
    c.closing = true;
    c.closeDeadline = Clock::now() + std::chrono::seconds(2);
    log(LogLevel::Info, "leaving " + c.nick + " (" + c.peer + "): " + reason);
    broadcast("* " + c.nick + " left", &c);
}

void ChatServer::drop(Client& c, const std::string& reason) {
    if (c.dead) return;
    const bool announced = c.closing;
    c.dead = true;  // set first: broadcast() below may drop further clients
    if (announced) return;
    log(LogLevel::Warn, "dropped " + c.nick + " (" + c.peer + "): " + reason);
    broadcast("* " + c.nick + " left", &c);
}

void ChatServer::reap() {
    const auto now = Clock::now();
    for (auto it = clients_.begin(); it != clients_.end();) {
        Client& c = it->second;
        if (c.closing && !c.writeShut && c.output.empty()) {
            shutdown(c.socket.fd(), SHUT_WR);
            c.writeShut = true;
        }
        if (c.dead || (c.closing && ((c.writeShut && c.peerClosed) || now >= c.closeDeadline)))
            it = clients_.erase(it);
        else
            ++it;
    }
}

void ChatServer::shutdownAll() {
    log(LogLevel::Info, "shutting down");
    listener_.reset();
    broadcast("* server shutting down", nullptr);
    for (auto& entry : clients_) {
        Client& c = entry.second;
        if (!c.dead) writeClient(c);  // best effort; a full buffer is not waited for
        shutdown(c.socket.fd(), SHUT_WR);
    }
    clients_.clear();
}

bool ChatServer::nickTaken(const std::string& nick, const Client* except) const {
    for (const auto& entry : clients_)
        if (&entry.second != except && entry.second.nick == nick && !entry.second.dead && !entry.second.closing) return true;
    return false;
}

}  // namespace netlab::chat

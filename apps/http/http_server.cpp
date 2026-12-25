#include "http_server.hpp"

#include "netlab/logger.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

namespace netlab::http {
namespace {

constexpr std::size_t kMaxHttpClients = 256;
constexpr std::uintmax_t kMaxStaticFileBytes = 4 * 1024 * 1024;
constexpr auto kIdleTimeout = std::chrono::seconds(10);

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

HttpResponse makeTextResponse(int code, const std::string& contentType, const std::string& body) {
    HttpResponse resp;
    resp.statusCode = code;
    resp.statusText = defaultStatusText(code);
    resp.headers["Content-Type"] = contentType;
    resp.headers["Server"] = "NetLab-HTTP/1.1";
    resp.body = body;
    return resp;
}

bool isSubPath(const std::filesystem::path& base, const std::filesystem::path& target) {
    auto b = base.begin();
    auto t = target.begin();
    for (; b != base.end(); ++b, ++t) {
        if (t == target.end() || *b != *t) return false;
    }
    return true;
}

}  // namespace

HttpServer::HttpServer(std::uint16_t port, std::filesystem::path docRoot, const std::string& host)
    : listenSock_(listenTcp(host, port)), docRoot_(std::filesystem::weakly_canonical(docRoot)) {
    setNonBlocking(listenSock_.fd());
}

HttpResponse HttpServer::routeRequest(const HttpRequest& req) const {
    if (req.method != "GET" && req.method != "POST") {
        return makeTextResponse(405, "text/plain; charset=utf-8", "Method Not Allowed\n");
    }

    const auto qPos = req.target.find('?');
    std::string cleanTarget = (qPos == std::string::npos) ? req.target : req.target.substr(0, qPos);
    if (cleanTarget == "/api/health" && req.method == "GET") {
        return makeTextResponse(200, "application/json; charset=utf-8",
                                R"({"status":"ok","server":"NetLab-HTTP/1.1"})");
    }
    if (cleanTarget == "/api/echo" && req.method == "POST") {
        return makeTextResponse(200, "application/json; charset=utf-8",
                                R"({"echo":")" + jsonEscape(req.body) + R"("})");
    }
    if (req.method == "POST") {
        return makeTextResponse(404, "text/plain; charset=utf-8", "Not Found\n");
    }

    if (cleanTarget == "/") cleanTarget = "/index.html";
    if (!cleanTarget.empty() && cleanTarget[0] == '/') cleanTarget.erase(0, 1);

    const std::filesystem::path candidate = std::filesystem::weakly_canonical(docRoot_ / cleanTarget);
    if (!isSubPath(docRoot_, candidate)) {
        return makeTextResponse(403, "text/plain; charset=utf-8", "Forbidden\n");
    }

    std::error_code ec;
    if (!std::filesystem::is_regular_file(candidate, ec)) {
        return makeTextResponse(404, "text/plain; charset=utf-8", "Not Found\n");
    }
    const auto fsize = std::filesystem::file_size(candidate, ec);
    if (ec || fsize > kMaxStaticFileBytes) {
        return makeTextResponse(413, "text/plain; charset=utf-8", "Payload Too Large\n");
    }

    std::ifstream file(candidate, std::ios::binary);
    if (!file) {
        return makeTextResponse(500, "text/plain; charset=utf-8", "Internal Server Error\n");
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    return makeTextResponse(200, mimeTypeForPath(candidate.string()), ss.str());
}

void HttpServer::acceptClients() {
    while (true) {
        sockaddr_in peer{};
        socklen_t len = sizeof(peer);
        const int cfd = ::accept4(listenSock_.fd(), reinterpret_cast<sockaddr*>(&peer), &len,
                                  SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            log(LogLevel::Warn, std::string("accept4 failed: ") + std::strerror(errno));
            break;
        }
        if (clients_.size() >= kMaxHttpClients) {
            Socket tmp(cfd);
            HttpResponse err = makeTextResponse(503, "text/plain; charset=utf-8", "Service Unavailable\n");
            err.headers["Connection"] = "close";
            const std::string raw = err.serialize();
            ::send(tmp.fd(), raw.data(), raw.size(), MSG_NOSIGNAL);
            continue;
        }
        clients_.emplace(cfd, ClientConn{Socket(cfd), {}, {}, false, std::chrono::steady_clock::now()});
    }
}

void HttpServer::handleRead(int fd) {
    auto it = clients_.find(fd);
    if (it == clients_.end()) return;

    std::array<char, 4096> buf{};
    while (true) {
        const ssize_t n = ::recv(fd, buf.data(), buf.size(), 0);
        if (n > 0) {
            it->second.lastActivity = std::chrono::steady_clock::now();
            it->second.inBuf.append(buf.data(), static_cast<std::size_t>(n));
            if (it->second.inBuf.size() > kMaxHeaderBytes + kMaxBodyBytes) {
                HttpResponse err = makeTextResponse(413, "text/plain; charset=utf-8", "Payload Too Large\n");
                err.headers["Connection"] = "close";
                it->second.outBuf += err.serialize();
                it->second.closeAfterWrite = true;
                return;
            }
        } else if (n == 0) {
            clients_.erase(it);
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            clients_.erase(it);
            return;
        }
    }

    while (!it->second.inBuf.empty()) {
        const ParseResult res = parseHttpRequest(it->second.inBuf);
        if (res.status == ParseStatus::Incomplete) break;
        if (res.status == ParseStatus::BadRequest) {
            HttpResponse err = makeTextResponse(400, "text/plain; charset=utf-8", "Bad Request\n");
            err.headers["Connection"] = "close";
            it->second.outBuf += err.serialize();
            it->second.closeAfterWrite = true;
            it->second.inBuf.clear();
            break;
        }
        if (res.status == ParseStatus::PayloadTooLarge) {
            HttpResponse err = makeTextResponse(413, "text/plain; charset=utf-8", "Payload Too Large\n");
            err.headers["Connection"] = "close";
            it->second.outBuf += err.serialize();
            it->second.closeAfterWrite = true;
            it->second.inBuf.clear();
            break;
        }

        HttpResponse resp = routeRequest(res.request);
        const bool wantClose = (res.request.header("connection") == "close") ||
                               (res.request.version == "HTTP/1.0");
        if (wantClose) {
            resp.headers["Connection"] = "close";
            it->second.closeAfterWrite = true;
        }
        it->second.outBuf += resp.serialize();
        it->second.inBuf.erase(0, res.bytesConsumed);
    }
}

void HttpServer::handleWrite(int fd) {
    auto it = clients_.find(fd);
    if (it == clients_.end()) return;

    while (!it->second.outBuf.empty()) {
        const ssize_t n = ::send(fd, it->second.outBuf.data(), it->second.outBuf.size(), MSG_NOSIGNAL);
        if (n > 0) {
            it->second.lastActivity = std::chrono::steady_clock::now();
            it->second.outBuf.erase(0, static_cast<std::size_t>(n));
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            clients_.erase(it);
            return;
        }
    }
    if (it->second.outBuf.empty() && it->second.closeAfterWrite) {
        clients_.erase(it);
    }
}

void HttpServer::run(const volatile bool& stopFlag) {
    std::vector<pollfd> pfds;
    while (!stopFlag) {
        pfds.clear();
        pfds.push_back({listenSock_.fd(), POLLIN, 0});
        for (const auto& [fd, client] : clients_) {
            short events = POLLIN;
            if (!client.outBuf.empty()) events |= POLLOUT;
            pfds.push_back({fd, events, 0});
        }

        const int ready = ::poll(pfds.data(), pfds.size(), 200);
        if (ready < 0) {
            if (errno == EINTR) continue;
            throw std::runtime_error("poll failed: " + std::string(std::strerror(errno)));
        }

        const auto now = std::chrono::steady_clock::now();
        for (auto it = clients_.begin(); it != clients_.end();) {
            if (now - it->second.lastActivity > kIdleTimeout) {
                it = clients_.erase(it);
            } else {
                ++it;
            }
        }
        if (ready == 0) continue;

        if (pfds[0].revents & POLLIN) acceptClients();
        for (std::size_t i = 1; i < pfds.size(); ++i) {
            const int fd = pfds[i].fd;
            const short rev = pfds[i].revents;
            if (rev & (POLLERR | POLLHUP | POLLNVAL)) {
                clients_.erase(fd);
                continue;
            }
            if (rev & POLLIN) handleRead(fd);
            if (rev & POLLOUT) handleWrite(fd);
        }
    }
}

}  // namespace netlab::http

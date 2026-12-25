#include "reverse_proxy.hpp"

#include "netlab/logger.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <sstream>
#include <thread>

namespace netlab::proxy {
namespace {

constexpr std::size_t kWorkerThreads = 8;
constexpr std::size_t kMaxQueuedConns = 128;
constexpr std::size_t kMaxProxyResponseBytes = 4 * 1024 * 1024;

bool extractResponseContentLength(const std::string& raw, std::size_t headerEnd, std::size_t& outLen) {
    const std::string headers = raw.substr(0, headerEnd);
    std::size_t pos = 0;
    while (pos < headers.size()) {
        const std::size_t next = headers.find("\r\n", pos);
        const std::string line = (next == std::string::npos) ? headers.substr(pos) : headers.substr(pos, next - pos);
        const std::size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string name = line.substr(0, colon);
            std::transform(name.begin(), name.end(), name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (name == "content-length") {
                std::string val = line.substr(colon + 1);
                std::size_t s = 0;
                while (s < val.size() && (val[s] == ' ' || val[s] == '\t')) ++s;
                std::size_t e = val.size();
                while (e > s && (val[e - 1] == ' ' || val[e - 1] == '\t')) --e;
                const char* endPtr = val.data() + e;
                const auto [ptr, ec] = std::from_chars(val.data() + s, endPtr, outLen);
                return ec == std::errc() && ptr == endPtr;
            }
        }
        if (next == std::string::npos) break;
        pos = next + 2;
    }
    return false;
}

Socket connectWithTimeout(const std::string& host, std::uint16_t port, int timeoutMs) {
    const sockaddr_in addr = resolveIpv4(host, port);
    Socket sock(::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    if (!sock.valid()) throw std::runtime_error("socket failed");

    const int rc = ::connect(sock.fd(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    if (rc < 0 && errno != EINPROGRESS) {
        throw std::runtime_error("connect failed");
    }
    if (rc != 0) {
        pollfd pfd{sock.fd(), POLLOUT, 0};
        const int ready = ::poll(&pfd, 1, timeoutMs);
        if (ready <= 0) throw std::runtime_error("backend connect timeout");
        int err = 0;
        socklen_t len = sizeof(err);
        if (::getsockopt(sock.fd(), SOL_SOCKET, SO_ERROR, &err, &len) < 0 || err != 0) {
            throw std::runtime_error("backend connect error");
        }
    }
    return sock;
}

bool sendAll(int fd, const std::string& data, int timeoutMs) {
    std::size_t off = 0;
    while (off < data.size()) {
        pollfd pfd{fd, POLLOUT, 0};
        if (::poll(&pfd, 1, timeoutMs) <= 0) return false;
        const ssize_t n = ::send(fd, data.data() + off, data.size() - off, MSG_NOSIGNAL);
        if (n <= 0) return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

}  // namespace

ReverseProxy::ReverseProxy(std::uint16_t listenPort, std::vector<BackendEndpoint> backends,
                           int backendTimeoutMs, const std::string& host)
    : listenSock_(listenTcp(host, listenPort)),
      backends_(std::move(backends)),
      backendTimeoutMs_(backendTimeoutMs) {
    setNonBlocking(listenSock_.fd());
}

ReverseProxy::~ReverseProxy() {
    stopWorkers();
}

int ReverseProxy::selectNextHealthyBackend() {
    std::lock_guard<std::mutex> lock(mu_);
    const std::size_t n = backends_.size();
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t idx = (rrCursor_ + i) % n;
        if (backends_[idx].healthy) {
            rrCursor_ = (idx + 1) % n;
            return static_cast<int>(idx);
        }
    }
    return -1;
}

void ReverseProxy::checkBackendsHealth() {
    for (std::size_t i = 0; i < backends_.size(); ++i) {
        std::string host;
        std::uint16_t port = 0;
        {
            std::lock_guard<std::mutex> lock(mu_);
            host = backends_[i].host;
            port = backends_[i].port;
        }
        bool ok = false;
        try {
            Socket s = connectWithTimeout(host, port, 500);
            const std::string probe = "GET /api/health HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
            if (sendAll(s.fd(), probe, 500)) {
                pollfd pfd{s.fd(), POLLIN, 0};
                if (::poll(&pfd, 1, 500) > 0) {
                    std::array<char, 256> buf{};
                    const ssize_t n = ::recv(s.fd(), buf.data(), buf.size(), 0);
                    if (n > 0 && std::string(buf.data(), static_cast<std::size_t>(n)).find("200 OK") != std::string::npos) {
                        ok = true;
                    }
                }
            }
        } catch (...) {
            ok = false;
        }
        std::lock_guard<std::mutex> lock(mu_);
        backends_[i].healthy = ok;
    }
}

std::string ReverseProxy::metricsJson() const {
    std::lock_guard<std::mutex> lock(mu_);
    std::ostringstream ss;
    ss << "{\"total_requests\":" << totalRequests_.load()
       << ",\"total_errors\":" << totalErrors_.load() << ",\"backends\":[";
    for (std::size_t i = 0; i < backends_.size(); ++i) {
        if (i > 0) ss << ",";
        ss << "{\"host\":\"" << backends_[i].host << "\",\"port\":" << backends_[i].port
           << ",\"healthy\":" << (backends_[i].healthy ? "true" : "false")
           << ",\"requests\":" << backends_[i].requestsServed
           << ",\"failures\":" << backends_[i].failures << "}";
    }
    ss << "]}";
    return ss.str();
}

bool ReverseProxy::forwardToBackend(BackendEndpoint& backend, const std::string& rawRequest,
                                    std::string& rawResponse) {
    try {
        Socket bs = connectWithTimeout(backend.host, backend.port, backendTimeoutMs_);
        if (!sendAll(bs.fd(), rawRequest, backendTimeoutMs_)) return false;

        std::array<char, 4096> buf{};
        std::size_t headerEnd = std::string::npos;
        bool hasContentLength = false;
        std::size_t contentLength = 0;

        while (true) {
            pollfd pfd{bs.fd(), POLLIN, 0};
            const int ready = ::poll(&pfd, 1, backendTimeoutMs_);
            if (ready <= 0) break;
            const ssize_t n = ::recv(bs.fd(), buf.data(), buf.size(), 0);
            if (n > 0) {
                if (rawResponse.size() + static_cast<std::size_t>(n) > kMaxProxyResponseBytes) {
                    return false;
                }
                rawResponse.append(buf.data(), static_cast<std::size_t>(n));
                if (headerEnd == std::string::npos) {
                    headerEnd = rawResponse.find("\r\n\r\n");
                    if (headerEnd != std::string::npos) {
                        hasContentLength = extractResponseContentLength(rawResponse, headerEnd, contentLength);
                    }
                }
                if (headerEnd != std::string::npos && hasContentLength) {
                    if (rawResponse.size() >= headerEnd + 4 + contentLength) {
                        break;
                    }
                }
            } else {
                break;
            }
        }
        return !rawResponse.empty();
    } catch (...) {
        return false;
    }
}

void ReverseProxy::handleClient(Socket clientSock, const std::string& clientIp) {
    std::string inBuf;
    std::array<char, 4096> buf{};
    http::ParseResult parsed;

    while (true) {
        pollfd pfd{clientSock.fd(), POLLIN, 0};
        if (::poll(&pfd, 1, backendTimeoutMs_) <= 0) return;
        const ssize_t n = ::recv(clientSock.fd(), buf.data(), buf.size(), 0);
        if (n <= 0) return;
        if (inBuf.size() + static_cast<std::size_t>(n) > http::kMaxHeaderBytes + http::kMaxBodyBytes) {
            http::HttpResponse err;
            err.statusCode = 413;
            err.statusText = "Payload Too Large";
            err.headers["Connection"] = "close";
            err.body = "Payload Too Large\n";
            sendAll(clientSock.fd(), err.serialize(), backendTimeoutMs_);
            return;
        }
        inBuf.append(buf.data(), static_cast<std::size_t>(n));
        parsed = http::parseHttpRequest(inBuf);
        if (parsed.status != http::ParseStatus::Incomplete) break;
    }

    if (parsed.status != http::ParseStatus::Complete) {
        http::HttpResponse err;
        err.statusCode = 400;
        err.headers["Connection"] = "close";
        err.body = "Bad Request\n";
        sendAll(clientSock.fd(), err.serialize(), backendTimeoutMs_);
        return;
    }

    ++totalRequests_;

    if (parsed.request.target == "/proxy/metrics") {
        http::HttpResponse resp;
        resp.statusCode = 200;
        resp.headers["Content-Type"] = "application/json; charset=utf-8";
        resp.headers["Connection"] = "close";
        resp.body = metricsJson();
        sendAll(clientSock.fd(), resp.serialize(), backendTimeoutMs_);
        return;
    }

    // Rewrite Connection: close so backend closes after single response
    std::ostringstream fwd;
    fwd << parsed.request.method << " " << parsed.request.target << " HTTP/1.1\r\n";
    for (const auto& [k, v] : parsed.request.headers) {
        if (k == "connection") continue;
        fwd << k << ": " << v << "\r\n";
    }
    fwd << "X-Forwarded-For: " << clientIp << "\r\n"
        << "Connection: close\r\n\r\n"
        << parsed.request.body;
    const std::string fwdReq = fwd.str();

    for (std::size_t attempt = 0; attempt < backends_.size(); ++attempt) {
        const int idx = selectNextHealthyBackend();
        if (idx < 0) break;

        BackendEndpoint targetCopy;
        {
            std::lock_guard<std::mutex> lock(mu_);
            targetCopy = backends_[static_cast<std::size_t>(idx)];
        }

        std::string rawResp;
        if (forwardToBackend(targetCopy, fwdReq, rawResp)) {
            {
                std::lock_guard<std::mutex> lock(mu_);
                ++backends_[static_cast<std::size_t>(idx)].requestsServed;
            }
            sendAll(clientSock.fd(), rawResp, backendTimeoutMs_);
            log(LogLevel::Info, clientIp + " -> " + parsed.request.method + " " +
                                    parsed.request.target + " via " + targetCopy.host + ":" +
                                    std::to_string(targetCopy.port));
            return;
        }

        {
            std::lock_guard<std::mutex> lock(mu_);
            backends_[static_cast<std::size_t>(idx)].healthy = false;
            ++backends_[static_cast<std::size_t>(idx)].failures;
        }
    }

    ++totalErrors_;
    http::HttpResponse err;
    err.statusCode = 502;
    err.statusText = "Bad Gateway";
    err.headers["Connection"] = "close";
    err.body = "502 Bad Gateway: no healthy backends\n";
    sendAll(clientSock.fd(), err.serialize(), backendTimeoutMs_);
}

void ReverseProxy::stopWorkers() {
    shuttingDown_.store(true);
    queueCv_.notify_all();
    for (auto& w : workers_) {
        if (w.joinable()) w.join();
    }
    workers_.clear();
    if (healthThread_.joinable()) {
        healthThread_.join();
    }
}

void ReverseProxy::workerLoop() {
    while (true) {
        PendingClient task{Socket(-1), {}};
        {
            std::unique_lock<std::mutex> lock(queueMu_);
            queueCv_.wait(lock, [this]() { return shuttingDown_.load() || !queue_.empty(); });
            if (shuttingDown_.load() && queue_.empty()) return;
            task = std::move(queue_.front());
            queue_.pop_front();
        }
        if (task.sock.valid()) {
            handleClient(std::move(task.sock), task.ip);
        }
    }
}

void ReverseProxy::healthLoop() {
    auto lastCheck = std::chrono::steady_clock::now();
    while (!shuttingDown_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const auto now = std::chrono::steady_clock::now();
        if (now - lastCheck >= std::chrono::seconds(2)) {
            checkBackendsHealth();
            lastCheck = now;
        }
    }
}

void ReverseProxy::run(const volatile bool& stopFlag) {
    shuttingDown_.store(false);
    workers_.reserve(kWorkerThreads);
    for (std::size_t i = 0; i < kWorkerThreads; ++i) {
        workers_.emplace_back(&ReverseProxy::workerLoop, this);
    }
    healthThread_ = std::thread(&ReverseProxy::healthLoop, this);

    pollfd pfd{listenSock_.fd(), POLLIN, 0};
    while (!stopFlag) {
        const int ready = ::poll(&pfd, 1, 200);
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }

        if (ready > 0 && (pfd.revents & POLLIN)) {
            while (true) {
                sockaddr_in peer{};
                socklen_t len = sizeof(peer);
                const int cfd = ::accept4(listenSock_.fd(), reinterpret_cast<sockaddr*>(&peer), &len,
                                          SOCK_CLOEXEC);
                if (cfd < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                    break;
                }
                char ip[INET_ADDRSTRLEN]{};
                inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip));
                Socket clientSock(cfd);
                bool queued = false;
                {
                    std::lock_guard<std::mutex> lock(queueMu_);
                    if (queue_.size() < kMaxQueuedConns) {
                        queue_.push_back(PendingClient{std::move(clientSock), std::string(ip)});
                        queued = true;
                    }
                }
                if (queued) {
                    queueCv_.notify_one();
                } else {
                    http::HttpResponse err;
                    err.statusCode = 503;
                    err.statusText = "Service Unavailable";
                    err.headers["Connection"] = "close";
                    err.body = "503 Service Unavailable\n";
                    sendAll(clientSock.fd(), err.serialize(), 200);
                }
            }
        }
    }
    stopWorkers();
}

}  // namespace netlab::proxy

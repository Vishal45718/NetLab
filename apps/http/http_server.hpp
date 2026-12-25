#pragma once

#include "http_parser.hpp"
#include "http_types.hpp"
#include "netlab/socket.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace netlab::http {

class HttpServer {
public:
    HttpServer(std::uint16_t port, std::filesystem::path docRoot, const std::string& host = "0.0.0.0");

    std::uint16_t port() const { return localPort(listenSock_.fd()); }
    int fd() const { return listenSock_.fd(); }

    HttpResponse routeRequest(const HttpRequest& req) const;
    void run(const volatile bool& stopFlag);

private:
    struct ClientConn {
        Socket sock;
        std::string inBuf;
        std::string outBuf;
        bool closeAfterWrite = false;
        std::chrono::steady_clock::time_point lastActivity = std::chrono::steady_clock::now();
    };

    Socket listenSock_;
    std::filesystem::path docRoot_;
    std::unordered_map<int, ClientConn> clients_;

    void acceptClients();
    void handleRead(int fd);
    void handleWrite(int fd);
};

}  // namespace netlab::http

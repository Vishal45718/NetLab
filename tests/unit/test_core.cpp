#include <gtest/gtest.h>

#include <string>

#include "dns_packet.hpp"
#include "http_parser.hpp"
#include "icmp_diag.hpp"
#include "rftp_packet.hpp"
#include "rftp_transfer.hpp"
#include "subnet.hpp"
#include "netlab/line_buffer.hpp"
#include "netlab/socket.hpp"
#include "protocol.hpp"
#include "udp_chat_server.hpp"

using netlab::LineBuffer;
using namespace netlab::chat;

static void feed(LineBuffer& b, const std::string& s) { b.append(s.data(), s.size()); }

TEST(LineBuffer, JoinsFragmentsAndSplitsBatches) {
    LineBuffer b(16);
    std::string line;
    feed(b, "hel");
    EXPECT_EQ(b.next(line), LineBuffer::Result::NeedMore);
    feed(b, "lo\r\nworld\n");
    ASSERT_EQ(b.next(line), LineBuffer::Result::Line);
    EXPECT_EQ(line, "hello");
    ASSERT_EQ(b.next(line), LineBuffer::Result::Line);
    EXPECT_EQ(line, "world");
    EXPECT_EQ(b.next(line), LineBuffer::Result::NeedMore);
}

TEST(LineBuffer, EnforcesLimit) {
    std::string line;
    LineBuffer exact(4);
    feed(exact, "abcd\r");
    EXPECT_EQ(exact.next(line), LineBuffer::Result::NeedMore);
    feed(exact, "\n");
    EXPECT_EQ(exact.next(line), LineBuffer::Result::Line);
    LineBuffer unterminated(4);
    feed(unterminated, "abcde");
    EXPECT_EQ(unterminated.next(line), LineBuffer::Result::TooLong);
    LineBuffer terminated(4);
    feed(terminated, "abcde\n");
    EXPECT_EQ(terminated.next(line), LineBuffer::Result::TooLong);
}

TEST(Protocol, ParsesCommands) {
    EXPECT_EQ(parseCommand("").type, CommandType::Empty);
    EXPECT_EQ(parseCommand("hi /who").type, CommandType::Message);
    EXPECT_EQ(parseCommand("/nick bob").argument, "bob");
    EXPECT_EQ(parseCommand("/who").type, CommandType::Who);
    EXPECT_EQ(parseCommand("/quit").type, CommandType::Quit);
    EXPECT_EQ(parseCommand("/help").type, CommandType::Help);
    EXPECT_EQ(parseCommand("/quit now").type, CommandType::Unknown);
    EXPECT_EQ(parseCommand("/nope").type, CommandType::Unknown);
}

TEST(Protocol, ValidatesNicknames) {
    EXPECT_TRUE(isValidNick("a_b-9"));
    EXPECT_TRUE(isValidNick(std::string(20, 'a')));
    EXPECT_FALSE(isValidNick(""));
    EXPECT_FALSE(isValidNick(std::string(21, 'a')));
    EXPECT_FALSE(isValidNick("a b"));
}

TEST(Protocol, SanitizesControlCharacters) {
    EXPECT_EQ(sanitize("a\x1b[2J\tb\x7f\r"), "a[2J\tb");
    EXPECT_EQ(sanitize("\xc3\xa9"), "\xc3\xa9");  // UTF-8 survives
}

TEST(Socket, ParsesPorts) {
    std::uint16_t port = 0;
    EXPECT_TRUE(netlab::parsePort("8080", port));
    EXPECT_EQ(port, 8080);
    for (const char* bad : {"", "-1", "65536", "80x", " 80"})
        EXPECT_FALSE(netlab::parsePort(bad, port)) << bad;
}

TEST(Socket, ListenAndConnect) {
    const netlab::Socket server = netlab::listenTcp("127.0.0.1", 0);
    const auto port = netlab::localPort(server.fd());
    EXPECT_GT(port, 0);
    EXPECT_TRUE(netlab::connectTcp("127.0.0.1", port).valid());
}

TEST(UdpSocket, BindSendReceivePreservesDatagramBoundaries) {
    netlab::Socket server = netlab::bindUdp("127.0.0.1", 0);
    const std::uint16_t port = netlab::localPort(server.fd());
    ASSERT_GT(port, 0);

    netlab::Socket client = netlab::createUdpSocket();
    const sockaddr_in dest = netlab::resolveIpv4("127.0.0.1", port);
    EXPECT_EQ(netlab::formatEndpoint(dest), "127.0.0.1:" + std::to_string(port));

    const std::string msg1 = "hello";
    const std::string msg2 = "world";
    ASSERT_EQ(::sendto(client.fd(), msg1.data(), msg1.size(), 0,
                       reinterpret_cast<const sockaddr*>(&dest), sizeof(dest)),
              static_cast<ssize_t>(msg1.size()));
    ASSERT_EQ(::sendto(client.fd(), msg2.data(), msg2.size(), 0,
                       reinterpret_cast<const sockaddr*>(&dest), sizeof(dest)),
              static_cast<ssize_t>(msg2.size()));

    char buf[64]{};
    sockaddr_in peer{};
    socklen_t peerLen = sizeof(peer);
    const ssize_t n1 = ::recvfrom(server.fd(), buf, sizeof(buf), 0,
                                  reinterpret_cast<sockaddr*>(&peer), &peerLen);
    ASSERT_EQ(n1, static_cast<ssize_t>(msg1.size()));
    EXPECT_EQ(std::string(buf, static_cast<std::size_t>(n1)), "hello");

    const ssize_t n2 = ::recvfrom(server.fd(), buf, sizeof(buf), 0,
                                  reinterpret_cast<sockaddr*>(&peer), &peerLen);
    ASSERT_EQ(n2, static_cast<ssize_t>(msg2.size()));
    EXPECT_EQ(std::string(buf, static_cast<std::size_t>(n2)), "world");
}

TEST(UdpChatServer, RegistersBroadcastsAndPrunesTimeouts) {
    netlab::UdpChatServer server(0, std::chrono::milliseconds(500), "127.0.0.1");
    const sockaddr_in peer1 = netlab::resolveIpv4("127.0.0.1", 40001);
    const sockaddr_in peer2 = netlab::resolveIpv4("127.0.0.1", 40002);
    const auto t0 = std::chrono::steady_clock::now();

    server.handleDatagram("JOIN alice", peer1, t0);
    server.handleDatagram("JOIN bob", peer2, t0 + std::chrono::milliseconds(300));
    EXPECT_EQ(server.clientCount(), 2u);

    // At t0 + 600ms, alice (lastSeen=t0) is expired (>500ms), bob (t0+300ms) is still active.
    const std::size_t pruned = server.pruneExpired(t0 + std::chrono::milliseconds(600));
    EXPECT_EQ(pruned, 1u);
    EXPECT_EQ(server.clientCount(), 1u);

    server.handleDatagram("LEAVE", peer2, t0 + std::chrono::milliseconds(650));
    EXPECT_EQ(server.clientCount(), 0u);
}

TEST(HttpParser, ParsesGetAndPostWithContentLength) {
    const std::string rawGet = "GET /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n";
    const auto getRes = netlab::http::parseHttpRequest(rawGet);
    ASSERT_EQ(getRes.status, netlab::http::ParseStatus::Complete);
    EXPECT_EQ(getRes.request.method, "GET");
    EXPECT_EQ(getRes.request.target, "/index.html");
    EXPECT_EQ(getRes.request.header("host"), "localhost");
    EXPECT_EQ(getRes.bytesConsumed, rawGet.size());

    const std::string rawPost =
        "POST /api/echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 11\r\n\r\nhello world";
    const auto postRes = netlab::http::parseHttpRequest(rawPost);
    ASSERT_EQ(postRes.status, netlab::http::ParseStatus::Complete);
    EXPECT_EQ(postRes.request.method, "POST");
    EXPECT_EQ(postRes.request.body, "hello world");

    // Partial body should return Incomplete
    const auto partial = netlab::http::parseHttpRequest(rawPost.substr(0, rawPost.size() - 3));
    EXPECT_EQ(partial.status, netlab::http::ParseStatus::Incomplete);
}

TEST(HttpParser, RejectsMalformedAndOversizedRequests) {
    EXPECT_EQ(netlab::http::parseHttpRequest("BADREQUEST\r\n\r\n").status,
              netlab::http::ParseStatus::BadRequest);
    const std::string huge(netlab::http::kMaxHeaderBytes + 16, 'A');
    EXPECT_EQ(netlab::http::parseHttpRequest(huge).status,
              netlab::http::ParseStatus::PayloadTooLarge);
}

TEST(HttpResponse, SerializesStatusHeadersAndContentLength) {
    netlab::http::HttpResponse resp;
    resp.statusCode = 200;
    resp.headers["Content-Type"] = "application/json";
    resp.body = R"({"ok":true})";
    const std::string wire = resp.serialize();
    EXPECT_NE(wire.find("HTTP/1.1 200 OK\r\n"), std::string::npos);
    EXPECT_NE(wire.find("Content-Length: 11\r\n"), std::string::npos);
    EXPECT_NE(wire.find("\r\n\r\n{\"ok\":true}"), std::string::npos);
}

TEST(DnsPacket, EncodesQueryAndParsesCompressedAResponse) {
    const auto query = netlab::dns::buildDnsQuery(0x1234, "example.com", netlab::dns::RecordType::A);
    ASSERT_GE(query.size(), 12u);
    EXPECT_EQ(query[0], 0x12);
    EXPECT_EQ(query[1], 0x34);

    // Handcrafted DNS response for example.com -> 93.184.216.34 using 0xC0 0x0C pointer
    std::vector<std::uint8_t> resp = {
        0x12, 0x34,              // ID
        0x81, 0x80,              // Flags: QR=1, RD=1, RA=1
        0x00, 0x01,              // QDCOUNT = 1
        0x00, 0x01,              // ANCOUNT = 1
        0x00, 0x00, 0x00, 0x00,  // NSCOUNT = 0, ARCOUNT = 0
        0x07, 'e', 'x', 'a', 'm', 'p', 'l', 'e',
        0x03, 'c', 'o', 'm', 0x00,
        0x00, 0x01,              // QTYPE = A
        0x00, 0x01,              // QCLASS = IN
        0xC0, 0x0C,              // Name pointer to offset 12 ("example.com")
        0x00, 0x01,              // TYPE = A
        0x00, 0x01,              // CLASS = IN
        0x00, 0x00, 0x0E, 0x10,  // TTL = 3600
        0x00, 0x04,              // RDLENGTH = 4
        93, 184, 216, 34         // 93.184.216.34
    };

    const auto msg = netlab::dns::parseDnsResponse(resp, 0x1234);
    ASSERT_EQ(msg.answers.size(), 1u);
    EXPECT_EQ(msg.answers[0].name, "example.com");
    EXPECT_EQ(msg.answers[0].ttl, 3600u);
    EXPECT_EQ(msg.answers[0].value, "93.184.216.34");

    // Transaction ID mismatch must throw
    EXPECT_THROW(netlab::dns::parseDnsResponse(resp, 0x9999), std::runtime_error);
}

TEST(DnsPacket, ParsesAAAARecordAndRejectsMalformed) {
    std::vector<std::uint8_t> resp = {
        0xAB, 0xCD, 0x81, 0x80, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
        0x03, 'f', 'o', 'o', 0x00, 0x00, 0x1C, 0x00, 0x01,
        0xC0, 0x0C, 0x00, 0x1C, 0x00, 0x01, 0x00, 0x00, 0x00, 0x3C, 0x00, 0x10,
        0x26, 0x06, 0x28, 0x00, 0x02, 0x20, 0x00, 0x01,
        0x02, 0x48, 0x18, 0x93, 0x25, 0xC8, 0x19, 0x46
    };
    const auto msg = netlab::dns::parseDnsResponse(resp, 0xABCD);
    ASSERT_EQ(msg.answers.size(), 1u);
    EXPECT_EQ(msg.answers[0].type, 28u);
    EXPECT_EQ(msg.answers[0].value, "2606:2800:220:1:248:1893:25c8:1946");

    // Truncated packet
    EXPECT_THROW(netlab::dns::parseDnsResponse({0x01, 0x02}, 0x0102), std::runtime_error);
}

TEST(SubnetCalculator, ComputesClassCAndEdgePrefixes) {
    const auto s24 = netlab::diag::calculateSubnet("192.168.1.10/24");
    EXPECT_EQ(s24.maskStr(), "255.255.255.0");
    EXPECT_EQ(s24.networkStr(), "192.168.1.0");
    EXPECT_EQ(s24.broadcastStr(), "192.168.1.255");
    EXPECT_EQ(s24.firstHostStr(), "192.168.1.1");
    EXPECT_EQ(s24.lastHostStr(), "192.168.1.254");
    EXPECT_EQ(s24.usableHosts, 254u);

    const auto s31 = netlab::diag::calculateSubnet("10.0.0.0/31");
    EXPECT_EQ(s31.usableHosts, 2u);
    EXPECT_EQ(s31.firstHostStr(), "10.0.0.0");
    EXPECT_EQ(s31.lastHostStr(), "10.0.0.1");

    const auto s32 = netlab::diag::calculateSubnet("10.0.0.5/32");
    EXPECT_EQ(s32.usableHosts, 1u);
    EXPECT_EQ(s32.firstHostStr(), "10.0.0.5");

    EXPECT_THROW(netlab::diag::calculateSubnet("192.168.1.1"), std::runtime_error);
    EXPECT_THROW(netlab::diag::calculateSubnet("999.1.1.1/24"), std::runtime_error);
    EXPECT_THROW(netlab::diag::calculateSubnet("192.168.1.1/33"), std::runtime_error);
}

TEST(IcmpDiag, ChecksumAndPermissionDistinction) {
    const std::uint8_t data[] = {0x08, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01};
    const std::uint16_t csum = netlab::diag::internetChecksum(data, sizeof(data));
    EXPECT_NE(csum, 0);

    try {
        const auto stats = netlab::diag::runPing("127.0.0.1", 1, 500);
        EXPECT_EQ(stats.transmitted, 1);
    } catch (const netlab::diag::PermissionDeniedError&) {
        // Expected in unprivileged environments without CAP_NET_RAW
        SUCCEED();
    }
}

TEST(RftpProtocol, SerializesAndDetectsCorruption) {
    netlab::rftp::RftpPacket pkt;
    pkt.type = netlab::rftp::PacketType::Data;
    pkt.seq = 42;
    pkt.payload = {'N', 'e', 't', 'L', 'a', 'b'};

    auto wire = netlab::rftp::serializePacket(pkt);
    const auto decoded = netlab::rftp::deserializePacket(wire);
    EXPECT_EQ(decoded.seq, 42u);
    EXPECT_EQ(decoded.payload, pkt.payload);

    // Flip 1 bit in payload -> checksum must fail
    wire.back() ^= 0x01;
    EXPECT_THROW(netlab::rftp::deserializePacket(wire), std::runtime_error);
}

TEST(RftpProtocol, StopAndWaitAndGoBackNRecoverFromLossDupReorder) {
    std::vector<std::uint8_t> data(2048);
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = static_cast<std::uint8_t>(i & 0xFF);

    const netlab::rftp::FaultProfile faults{4, 3, 5};  // drop every 4th, dup every 3rd, reorder every 5th

    const auto saw = netlab::rftp::transferStopAndWait(data, 64, faults);
    EXPECT_TRUE(saw.integrityOk);
    EXPECT_EQ(saw.bytesTransferred, data.size());
    EXPECT_GT(saw.retransmissions, 0u);

    const auto gbn = netlab::rftp::transferGoBackN(data, 64, 4, true, faults);
    EXPECT_TRUE(gbn.integrityOk);
    EXPECT_EQ(gbn.bytesTransferred, data.size());
    EXPECT_GT(gbn.retransmissions, 0u);
}

#include "reverse_proxy.hpp"

TEST(HttpParserHardening, RejectsConflictingTransferEncodingAndContentLength) {
    const std::string raw =
        "POST /api/echo HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Content-Length: 5\r\n"
        "Transfer-Encoding: chunked\r\n\r\n"
        "hello";
    const auto res = netlab::http::parseHttpRequest(raw);
    EXPECT_EQ(res.status, netlab::http::ParseStatus::BadRequest);
}

TEST(HttpParserHardening, RejectsDuplicateConflictingContentLength) {
    const std::string raw =
        "POST /api/echo HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Content-Length: 5\r\n"
        "Content-Length: 10\r\n\r\n"
        "hello";
    const auto res = netlab::http::parseHttpRequest(raw);
    EXPECT_EQ(res.status, netlab::http::ParseStatus::BadRequest);
}

TEST(HttpParserHardening, PartialAndOversizedHeaders) {
    const std::string partial = "GET / HTTP/1.1\r\nHost: localhost\r\n";
    EXPECT_EQ(netlab::http::parseHttpRequest(partial).status, netlab::http::ParseStatus::Incomplete);

    const std::string oversized(netlab::http::kMaxHeaderBytes + 16, 'A');
    EXPECT_EQ(netlab::http::parseHttpRequest(oversized).status,
              netlab::http::ParseStatus::PayloadTooLarge);
}

TEST(DnsPacketHardening, RejectsTruncatedAndLoopingPackets) {
    std::vector<std::uint8_t> tiny{0x12, 0x34};
    EXPECT_THROW(netlab::dns::parseDnsResponse(tiny, 0x1234), std::runtime_error);

    // Compression pointer loop at offset 12 pointing to itself (0xC0 0x0C)
    std::vector<std::uint8_t> loopPkt{
        0x12, 0x34, 0x81, 0x80, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01
    };
    EXPECT_THROW(netlab::dns::parseDnsResponse(loopPkt, 0x1234), std::runtime_error);

    // Out-of-bounds compression pointer
    std::vector<std::uint8_t> oobPkt{
        0x12, 0x34, 0x81, 0x80, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xC0, 0xFF, 0x00, 0x01, 0x00, 0x01
    };
    EXPECT_THROW(netlab::dns::parseDnsResponse(oobPkt, 0x1234), std::runtime_error);
}

TEST(RftpPacketHardening, RejectsInvalidTypeAndCorruptedChecksum) {
    netlab::rftp::RftpPacket pkt;
    pkt.type = netlab::rftp::PacketType::Data;
    pkt.seq = 7;
    pkt.payload = {'a', 'b', 'c'};
    auto wire = netlab::rftp::serializePacket(pkt);

    // Corrupt payload -> checksum mismatch
    auto badCsum = wire;
    badCsum.back() ^= 0xFF;
    EXPECT_THROW(netlab::rftp::deserializePacket(badCsum), std::runtime_error);

    // Invalid PacketType (0xFF)
    auto badType = wire;
    badType[0] = 0xFF;
    EXPECT_THROW(netlab::rftp::deserializePacket(badType), std::runtime_error);
}

TEST(ReverseProxyUnit, RoundRobinAndAllUnhealthy) {
    std::vector<netlab::proxy::BackendEndpoint> backends{
        {"127.0.0.1", 9101, true, 0, 0},
        {"127.0.0.1", 9102, false, 0, 0},
        {"127.0.0.1", 9103, true, 0, 0},
    };
    netlab::proxy::ReverseProxy proxy(0, backends, 500, "127.0.0.1");
    EXPECT_EQ(proxy.selectNextHealthyBackend(), 0);
    EXPECT_EQ(proxy.selectNextHealthyBackend(), 2);
    EXPECT_EQ(proxy.selectNextHealthyBackend(), 0);
    EXPECT_NE(proxy.metricsJson().find("\"backends\":"), std::string::npos);
}

TEST(DiagEdgeCases, SubnetZeroThirtyOneThirtyTwo) {
    const auto s0 = netlab::diag::calculateSubnet("0.0.0.0/0");
    EXPECT_EQ(s0.maskStr(), "0.0.0.0");
    EXPECT_EQ(s0.networkStr(), "0.0.0.0");
    EXPECT_EQ(s0.broadcastStr(), "255.255.255.255");
    EXPECT_EQ(s0.totalAddresses, 4294967296ULL);

    const auto s31 = netlab::diag::calculateSubnet("10.0.0.1/31");
    EXPECT_EQ(s31.usableHosts, 2ULL);
    EXPECT_EQ(s31.firstHostStr(), "10.0.0.0");
    EXPECT_EQ(s31.lastHostStr(), "10.0.0.1");

    const auto s32 = netlab::diag::calculateSubnet("192.168.1.42/32");
    EXPECT_EQ(s32.usableHosts, 1ULL);
    EXPECT_EQ(s32.firstHostStr(), "192.168.1.42");
    EXPECT_EQ(s32.lastHostStr(), "192.168.1.42");

    EXPECT_THROW(netlab::diag::calculateSubnet("192.168.1.1/33"), std::runtime_error);
    EXPECT_THROW(netlab::diag::calculateSubnet("not-an-ip/24"), std::runtime_error);
    EXPECT_THROW(netlab::diag::calculateSubnet("192.168.1.1"), std::runtime_error);
}

TEST(DiagEdgeCases, IcmpInternetChecksumVerify) {
    std::vector<std::uint8_t> buf{0x08, 0x00, 0x00, 0x00, 0x12, 0x34, 0x00, 0x01, 'a'};
    const std::uint16_t csum = netlab::diag::internetChecksum(buf.data(), buf.size());
    buf[2] = static_cast<std::uint8_t>(csum & 0xFF);
    buf[3] = static_cast<std::uint8_t>((csum >> 8) & 0xFF);
    EXPECT_EQ(netlab::diag::internetChecksum(buf.data(), buf.size()), 0);
}

TEST(DnsPacketHardening, RejectsTxIdMismatchAndQueryFlagAndTruncatedRdata) {
    std::vector<std::uint8_t> queryFlag{
        0x12, 0x34, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    EXPECT_THROW(netlab::dns::parseDnsResponse(queryFlag, 0x1234), std::runtime_error);
    EXPECT_THROW(netlab::dns::parseDnsResponse(queryFlag, 0x9999), std::runtime_error);

    // Valid response header with 1 answer whose RDLENGTH claims 4 bytes but only 2 remain
    std::vector<std::uint8_t> truncRdata{
        0x12, 0x34, 0x81, 0x80, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
        0x01, 'a', 0x00,        // name: "a"
        0x00, 0x01,             // type: A
        0x00, 0x01,             // class: IN
        0x00, 0x00, 0x00, 0x3C, // TTL: 60
        0x00, 0x04,             // RDLENGTH: 4
        127, 0                  // only 2 bytes present
    };
    EXPECT_THROW(netlab::dns::parseDnsResponse(truncRdata, 0x1234), std::runtime_error);
}

TEST(RftpPacketHardening, GuardsZeroChunkSizeAndInfiniteLoss) {
    std::vector<std::uint8_t> data{1, 2, 3, 4};
    EXPECT_THROW(netlab::rftp::transferStopAndWait(data, 0, {}), std::invalid_argument);
    EXPECT_THROW(netlab::rftp::transferGoBackN(data, 0, 4, true, {}), std::invalid_argument);

    const netlab::rftp::FaultProfile totalLoss{1, 0, 0};
    EXPECT_THROW(netlab::rftp::transferStopAndWait(data, 4, totalLoss), std::runtime_error);
    EXPECT_THROW(netlab::rftp::transferGoBackN(data, 4, 2, true, totalLoss), std::runtime_error);
}

#include "http_server.hpp"

TEST(HttpServerHardening, EchoEscapesJsonCharacters) {
    netlab::http::HttpServer server(0, "apps/http/www", "127.0.0.1");
    netlab::http::HttpRequest req;
    req.method = "POST";
    req.target = "/api/echo";
    req.version = "HTTP/1.1";
    req.body = "hi \"quoted\"\\path\n";
    const auto resp = server.routeRequest(req);
    EXPECT_EQ(resp.statusCode, 200);
    EXPECT_EQ(resp.body, R"({"echo":"hi \"quoted\"\\path\n"})");
}

TEST(ReverseProxyUnit, AllUnhealthyReturnsMinusOne) {
    std::vector<netlab::proxy::BackendEndpoint> backends{
        {"127.0.0.1", 9101, false, 0, 0},
        {"127.0.0.1", 9102, false, 0, 0},
    };
    netlab::proxy::ReverseProxy proxy(0, backends, 500, "127.0.0.1");
    EXPECT_EQ(proxy.selectNextHealthyBackend(), -1);
}

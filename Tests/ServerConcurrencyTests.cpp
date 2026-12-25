#include "http/Request.hpp"
#include "http/Response.hpp"
#include "http/Server.hpp"

#include <arpa/inet.h>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{
static int failures = 0;

#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            std::cerr << "FAIL: " << #cond << " (" << __FILE__ << ":" << __LINE__ << ")\n";                            \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (false)

uint16_t findFreePort(uint16_t start)
{
    for (uint16_t port = start; port < start + 50; ++port)
    {
        int fd = socket(AF_INET6, SOCK_STREAM, 0);
        if (fd < 0)
            return 0;
        int one{1};
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

        sockaddr_in6 addr{};
        addr.sin6_family = AF_INET6;
        addr.sin6_port = htons(static_cast<uint16_t>(port));
        addr.sin6_addr = in6addr_loopback;

        bool ok = bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0;
        close(fd);
        if (ok)
            return port;
    }
    return 0;
}

int connectClient(uint16_t port, int timeoutSec = 3)
{
    int fd = socket(AF_INET6, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;

    timeval tv;
    tv.tv_sec = timeoutSec;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    sockaddr_in6 addr{};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    inet_pton(AF_INET6, "::1", &addr.sin6_addr);

    if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0)
    {
        close(fd);
        return -1;
    }
    return fd;
}

struct TestServer
{
    std::unique_ptr<http::Server> server;
    std::thread serverThread;
    uint16_t port{0};

    bool startServer(int maxConnections)
    {
        port = findFreePort(18200);
        if (port == 0)
            return false;

        http::ServerConfig config = http::ServerConfig::localhost(port);
        config.maxConnections = maxConnections;
        config.idleTimeoutSec = 2;

        server = std::make_unique<http::Server>(config);
        server->route("GET", "/health",
                      [](const http::Request &) -> http::Response
                      {
                          http::Response r;
                          r.statusCode = 200;
                          r.reason = "OK";
                          r.body = "{\"status\":\"ok\"}";
                          r.headers["Content-Type"] = "application/json";
                          r.headers["Content-Length"] = std::to_string(r.body.size());
                          return r;
                      });

        if (!server->start())
        {
            std::cerr << "server start failed:" << server->lastError() << "\n";
            return false;
        }

        serverThread = std::thread([this]() -> void { server->run(); });

        for (int i = 0; i < 200; i++)
        {
            int fd = connectClient(port, 1);
            if (fd >= 0)
            {
                close(fd);
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    ~TestServer()
    {
        if (server)
            server->stop();
        if (serverThread.joinable())
            serverThread.join();
    }
};

bool sendAllFd(int fd, const std::string &data)
{
    std::size_t off{};
    while (off < data.size())
    {
        ssize_t w = send(fd, data.c_str() + off, data.size() - off, MSG_NOSIGNAL);
        if (w <= 0)
            return false;
        off += static_cast<std::size_t>(w);
    }
    return true;
}

std::string healthRequest(const char *connection)
{
    return std::string("GET /health HTTP/1.1\r\nHost: x\r\nConnection: ") + connection + "\r\n\r\n";
}

std::string readHttpResponse(int fd)
{
    std::string buff;
    char chunk[4096];

    auto fill = [&]() -> bool
    {
        ssize_t n = recv(fd, chunk, sizeof(chunk), 0);
        if (n <= 0)
            return false;
        buff.append(chunk, static_cast<std::size_t>(n));
        return true;
    };

    std::size_t headerEnd = std::string::npos;
    while ((headerEnd = buff.find("\r\n\r\n")) == std::string::npos)
    {
        if (!fill())
            return "";
    }
    headerEnd += 4;

    std::string lower = buff.substr(0, headerEnd);
    for (char &c : lower)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    std::string key = "content-length:";
    std::size_t p = lower.find(key);
    if (p == std::string::npos)
        return buff.substr(0, headerEnd);
    long len = std::strtol(lower.c_str() + p + key.size(), nullptr, 10);
    if (len < 0)
        return "";

    while (buff.size() < headerEnd + static_cast<std::size_t>(len))
    {
        if (!fill())
            break;
    }
    return buff;
}

int statusOf(const std::string &response)
{
    std::size_t sp1 = response.find(' ');
    if (sp1 == std::string::npos)
        return 0;
    return std::atoi(response.c_str() + sp1 + 1);
}

bool fastHealthCheck(uint16_t port)
{
    int fd = connectClient(port);
    if (fd < 0)
        return false;
    bool ok = sendAllFd(fd, healthRequest("close")) && (statusOf(readHttpResponse(fd)) == 200);
    close(fd);
    return ok;
}

bool scenarioFastClients(uint16_t port)
{
    constexpr int kClients = 20;
    std::vector<char> results(kClients, 0);
    std::vector<std::thread> threads;
    threads.reserve(kClients);

    for (int i = 0; i < kClients; ++i)
    {
        threads.emplace_back([&, i]() -> void
                             { results[static_cast<std::size_t>(i)] = fastHealthCheck(port) ? 1 : 0; });
    }
    for (auto &t : threads)
        t.join();

    int ok{};
    for (char r : results)
        ok += r != 0;
    std::cout << "  fast clients: " << ok << "/" << kClients << " got 200\n";
    return ok == kClients;
}

bool scenarioSlowClient(uint16_t port)
{
    std::atomic<bool> slowDone{false};
    std::atomic<bool> slowOk{false};
    const std::string req = healthRequest("close");

    std::thread slowThread(
        [&]() -> void
        {
            int fd = connectClient(port, 5);
            if (fd < 0)
                return;
            for (char c : req)
            {
                if (!sendAllFd(fd, std::string(1, c)))
                {
                    close(fd);
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            slowOk = statusOf(readHttpResponse(fd)) == 200;
            close(fd);
            slowDone = true;
        });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    bool fastWhileSlow = fastHealthCheck(port);
    bool fastBeatSlow = fastWhileSlow && !slowDone.load();
    slowThread.join();

    std::cout << "  slow client: fast completed first=" << fastBeatSlow << ", slow eventually 200=" << slowOk.load()
              << "\n";
    return fastBeatSlow && slowOk.load();
}

bool scenarioIdleKeepAlive(uint16_t port)
{
    int fd = connectClient(port);
    if (fd < 0)
        return false;

    bool ok = sendAllFd(fd, healthRequest("keep-alive")) && statusOf(readHttpResponse(fd)) == 200;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    ok = ok && sendAllFd(fd, healthRequest("close")) && (statusOf(readHttpResponse(fd)) == 200);
    close(fd);
    return ok;
}

bool scenarioAbruptDisconnects(uint16_t port)
{
    for (int round = 0; round < 5; ++round)
    {
        int clientA = connectClient(port);
        if (clientA >= 0)
        {
            sendAllFd(clientA, "GET /hea");
            close(clientA);
        }
        int clientB = connectClient(port);
        if (clientB >= 0)
            close(clientB);
        int clientC = connectClient(port);
        if (clientC >= 0)
        {
            sendAllFd(clientC, healthRequest("close"));
            close(clientC);
        }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    return fastHealthCheck(port);
}

void report(const char *name, bool ok)
{
    std::cout << (ok ? "PASS: " : "FAIL: ") << name << "\n";
}

enum class RecvOutcome
{
    Data,
    Eof,
    Error,
    Timeout,
};

RecvOutcome recvOnce(int fd, std::string &out)
{
    char buff[1024];
    ssize_t n = recv(fd, buff, sizeof(buff), 0);
    if (n > 0)
    {
        out.assign(buff, static_cast<std::size_t>(n));
        return RecvOutcome::Data;
    }
    if (n == 0)
        return RecvOutcome::Eof;
    if (errno == EAGAIN || errno == EWOULDBLOCK)
        return RecvOutcome::Timeout;
    return RecvOutcome::Error;
}

} // namespace

int main()
{
    {
        TestServer server;
        CHECK(server.startServer(128));

        if (server.port != 0)
        {
            bool scenario1 = scenarioFastClients(server.port);
            report("1. Fast Clients", scenario1);
            CHECK(scenario1);

            bool scenario2 = scenarioSlowClient(server.port);
            report("2. Slow Client", scenario2);
            CHECK(scenario2);

            bool scenario3 = scenarioIdleKeepAlive(server.port);
            report("3. Idle Keep Alive", scenario3);
            CHECK(scenario3);

            bool scenario4 = scenarioAbruptDisconnects(server.port);
            report("4. Abrupt Disconnects", scenario4);
            CHECK(scenario4);
        }
    }
    {
        constexpr int kCap = 5;
        TestServer server;
        CHECK(server.startServer(kCap));

        if (server.port != 0)
        {
            // Occupy every slot deterministically: each holder sends a
            // keep-alive request and reads its 200, which proves a worker
            // owns the connection (a bare connect() only proves the kernel
            // completed the handshake, before accept() runs).
            std::vector<int> holders;
            for (int i = 0; i < kCap; ++i)
            {
                int fd = connectClient(server.port);
                CHECK(fd >= 0);
                holders.push_back(fd);
                bool served = fd >= 0 && sendAllFd(fd, healthRequest("keep-alive")) &&
                              (statusOf(readHttpResponse(fd)) == 200);
                CHECK(served);
            }

            int extra = connectClient(server.port);
            CHECK(extra >= 0);
            bool rejected = false;
            if (extra >= 0)
            {
                sendAllFd(extra, healthRequest("close"));
                std::string data;
                RecvOutcome outcome = recvOnce(extra, data);
                rejected = (outcome == RecvOutcome::Eof || outcome == RecvOutcome::Error) &&
                           data.find("200") == std::string::npos;
                std::cout << "  over-cap outcome=" << static_cast<int>(outcome) << " data.bytes=" << data.size()
                          << "\n";
                close(extra);
            }
            report("5. Over-cap", rejected);
            CHECK(rejected);

            for (int fd : holders)
            {
                if (fd >= 0)
                    close(fd);
            }
            bool recovered{false};
            for (int i{0}; i < 50 && !recovered; ++i)
            {
                recovered = fastHealthCheck(server.port);
                if (!recovered)
                    std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
            report("5B Server Recovers After Slots Freed", recovered);
            CHECK(recovered);
        }
    }
    if (failures == 0)
    {
        std::cout << "All concurrency harness pass\n";
        return 0;
    }
    std::cerr << failures << " check(s) failed\n";
    return 1;
}

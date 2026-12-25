#ifndef HTTP_SERVER_HPP_PUBLIC
#define HTTP_SERVER_HPP_PUBLIC

#include "http/Router.hpp"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

namespace http
{

struct ServerConfig
{
    // IPv6-first: "::1" = private localhost, "::" = all interfaces (LAN/public).
    // IPv4 literals still work as fallback (e.g. "127.0.0.1", "0.0.0.0").
    std::string host = "::1";
    uint16_t port = 8080;
    int backlog = 128; // SOMAXCONN by default at runtime if <= 0
    int maxConnections = 128;
    int idleTimeoutSec = 30;
    std::size_t maxBodyBytes = 1024 * 1024;
    // When binding an IPv6 address, allow IPv4 clients too (dual-stack).
    // Set true for IPv6-only.
    bool ipv6Only = false;

    static ServerConfig localhost(uint16_t port = 8080)
    {
        ServerConfig c;
        c.host = "::1";
        c.port = port;
        return c;
    }

    static ServerConfig lan(uint16_t port = 8080)
    {
        ServerConfig c;
        c.host = "::";
        c.port = port;
        return c;
    }

    static ServerConfig localhostV4(uint16_t port = 8080)
    {
        ServerConfig c;
        c.host = "127.0.0.1";
        c.port = port;
        return c;
    }
    static ServerConfig lanV4(uint16_t port = 8080)
    {
        ServerConfig c;
        c.host = "0.0.0.0";
        c.port = port;
        return c;
    }
};

class Server
{
  public:
    explicit Server(ServerConfig config = {});
    ~Server();

    Server(const Server &) = delete;
    Server &operator=(const Server &) = delete;

    // Configure routes before start()/run().
    void route(const std::string &method, const std::string &pattern, Handler handler);

    // Optional static file root. Empty disables static serving.
    void setStaticRoot(const std::string &rootDir);

    // Create/bind/listen. Returns false on failure; see lastError().
    bool start();

    // Lower-level setup steps (also used by start()).
    bool createSocket();
    bool setReuseAddr();
    bool bindTo(uint16_t port);
    bool bindTo();
    bool listenOn(int backlog = -1);

    // Convenience: start() + run(). Returns false if start fails.
    bool listenAndRun();

    // Blocking accept loop. Returns when stop() is requested or a fatal
    // listener error occurs.
    void run();

    // Request shutdown. Safe to call from another thread.
    void stop();

    const std::string &lastError() const;

    const ServerConfig &config() const;

  private:
    ServerConfig config_;
    // Atomic: accept thread reads it in acceptClient() while stop() (possibly
    // another thread) shuts it down. TSan flagged this plain-int race.
    std::atomic<int> serverFd_{-1};
    std::atomic<bool> stopRequested_{false};
    std::string lastError_;

    Router router_;
    // Static file serving is handled by StaticFileHandler; kept as an opaque
    // owned object via pointer to avoid leaking internal headers here.
    struct StaticFiles;
    StaticFiles *staticFiles_ = nullptr;

    // Concurrency (Phase 10): bounded thread-per-connection. The counter and
    // CV let stop()/destructor wait for in-flight handlers to finish. Counter
    // ops use acq_rel (not relaxed): detached workers are never joined, so the
    // RMW chain is what synchronizes their last access with destruction (TSan).
    std::atomic<int> activeConnections_{0};
    std::mutex connMutex_;
    std::condition_variable connCv_;

    void setError(const std::string &msg);
    int acceptClient();
    void handleClient(int clientFd);
    bool sendAll(int fd, const std::string &data);
    static bool shouldKeepAlive(const Request &req);
};

} // namespace http

#endif

#ifndef HTTP_SERVER_HPP_PUBLIC
#define HTTP_SERVER_HPP_PUBLIC

#include "http/Router.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace http
{

struct ServerConfig
{
    std::string host = "127.0.0.1";
    uint16_t port = 8080;
    int backlog = 128; // SOMAXCONN by default at runtime if <= 0
    int maxConnections = 128;
    int idleTimeoutSec = 30;
    std::size_t maxBodyBytes = 1024 * 1024;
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

    // Blocking accept loop. Returns when stop() is requested or a fatal
    // listener error occurs.
    void run();

    // Request shutdown. Safe to call from another thread.
    void stop();

    const std::string &lastError() const;

    const ServerConfig &config() const;

  private:
    ServerConfig config_;
    int serverFd_ = -1;
    std::atomic<bool> stopRequested_{false};
    std::string lastError_;

    Router router_;
    // Static file serving is handled by StaticFileHandler; kept as an opaque
    // owned object via pointer to avoid leaking internal headers here.
    struct StaticFiles;
    StaticFiles *staticFiles_ = nullptr;

    int activeConnections_ = 0;

    void setError(const std::string &msg);
    int acceptClient();
    void handleClient(int clientFd);
    bool sendAll(int fd, const std::string &data);
    static bool shouldKeepAlive(const Request &req);
};

} // namespace http

#endif

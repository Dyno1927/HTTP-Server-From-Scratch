#include "http/Server.hpp"

#include "HTTPParser.hpp"
#include "StaticFileHandler.hpp"
#include "http/Response.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace http
{

namespace
{
std::string toLowerCopy(std::string s)
{
    for (char &c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

Response makeError(int code, const std::string &reason, const std::string &body)
{
    Response response;
    response.statusCode = code;
    response.reason = reason;
    response.body = body;
    response.headers["Content-Type"] = "text/plain";
    response.headers["Content-Length"] = std::to_string(response.body.size());
    response.headers["Connection"] = "close";
    return response;
}
} // namespace

struct Server::StaticFiles
{
    StaticFileHandler handler;
    explicit StaticFiles(const std::string &root) : handler(root) {}
};

Server::Server(ServerConfig config) : config_(std::move(config)), staticFiles_(new StaticFiles("")) {}

Server::~Server()
{
    stop();
    // Workers are detached; wait for them before tearing down members they use.
    std::unique_lock<std::mutex> lk(connMutex_);
    connCv_.wait(lk, [this]() { return activeConnections_.load(std::memory_order_acquire) == 0; });
    delete staticFiles_;
    staticFiles_ = nullptr;
}

void Server::setError(const std::string &msg)
{
    lastError_ = msg;
}

const std::string &Server::lastError() const
{
    return lastError_;
}

const ServerConfig &Server::config() const
{
    return config_;
}

void Server::route(const std::string &method, const std::string &pattern, Handler handler)
{
    router_.add(method, pattern, std::move(handler));
}

void Server::setStaticRoot(const std::string &rootDir)
{
    delete staticFiles_;
    staticFiles_ = new StaticFiles(rootDir);
}

static bool isIpv4Literal(const std::string &host)
{
    sockaddr_in tmp{};
    return inet_pton(AF_INET, host.c_str(), &tmp.sin_addr) == 1;
}

bool Server::createSocket()
{
    const std::string host = config_.host.empty() ? std::string("::1") : config_.host;
    const bool useIpv4 =
        (host != "localhost" && host.find(':') == std::string::npos && isIpv4Literal(host)) || host == "0.0.0.0";
    const int family = useIpv4 ? AF_INET : AF_INET6;

    serverFd_ = socket(family, SOCK_STREAM, 0);
    if (serverFd_.load() < 0)
    {
        setError(std::string("socket: ") + std::strerror(errno));
        return false;
    }

    if (family == AF_INET6)
    {
        int v6only = config_.ipv6Only ? 1 : 0;
        // Best-effort: dual-stack is the friendly default, but some platforms
        // may not support toggling it. Ignore failure here; bind() will report
        // real errors.
        setsockopt(serverFd_.load(), IPPROTO_IPV6, IPV6_V6ONLY, &v6only, sizeof(v6only));
    }

    return true;
}

bool Server::setReuseAddr()
{
    int opt = 1;
    if (setsockopt(serverFd_.load(), SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
    {
        setError(std::string("setsockopt(SO_REUSEADDR): ") + std::strerror(errno));
        return false;
    }
    return true;
}

bool Server::bindTo(uint16_t port)
{
    config_.port = port;
    return bindTo();
}

bool Server::bindTo()
{
    const std::string host = config_.host.empty() ? std::string("::1") : config_.host;

    // Explicit IPv4 literals use an IPv4 socket.
    if ((host != "localhost" && host.find(':') == std::string::npos && isIpv4Literal(host)) || host == "0.0.0.0")
    {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(config_.port);
        if (host == "0.0.0.0")
        {
            addr.sin_addr.s_addr = htonl(INADDR_ANY);
        }
        else if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1)
        {
            setError("bind: invalid IPv4 host '" + host + "'");
            return false;
        }
        if (bind(serverFd_.load(), reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0)
        {
            setError(std::string("bind: ") + std::strerror(errno));
            return false;
        }
        return true;
    }

    sockaddr_in6 addr{};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(config_.port);

    if (host == "::" || host == "0:0:0:0:0:0:0:0")
    {
        addr.sin6_addr = in6addr_any;
    }
    else if (host == "::1" || host == "localhost")
    {
        addr.sin6_addr = in6addr_loopback;
    }
    else if (inet_pton(AF_INET6, host.c_str(), &addr.sin6_addr) != 1)
    {
        setError("bind: invalid IPv6 host '" + host + "' (use an IPv6 address, or an IPv4 literal like 127.0.0.1)");
        return false;
    }

    if (bind(serverFd_.load(), reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0)
    {
        setError(std::string("bind: ") + std::strerror(errno));
        return false;
    }
    return true;
}

bool Server::listenOn(int backlog)
{
    int b = backlog;
    if (b <= 0)
        b = config_.backlog > 0 ? config_.backlog : SOMAXCONN;
    if (listen(serverFd_.load(), b) < 0)
    {
        setError(std::string("listen: ") + std::strerror(errno));
        return false;
    }
    return true;
}

bool Server::start()
{
    stopRequested_.store(false);
    if (!createSocket())
        return false;
    if (!setReuseAddr())
        return false;
    if (!bindTo())
        return false;
    if (!listenOn())
        return false;
    return true;
}

bool Server::listenAndRun()
{
    if (!start())
        return false;
    run();
    return true;
}

int Server::acceptClient()
{
    int clientFd = accept(serverFd_.load(), nullptr, nullptr);
    if (clientFd < 0)
    {
        if (errno != EINTR && !stopRequested_.load())
            setError(std::string("accept: ") + std::strerror(errno));
        return -1;
    }
    return clientFd;
}

bool Server::sendAll(int fd, const std::string &data)
{
    std::size_t off = 0;
    while (off < data.size())
    {
        ssize_t w = send(fd, data.c_str() + off, data.size() - off, MSG_NOSIGNAL);
        if (w < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (w == 0)
            return false;
        off += static_cast<std::size_t>(w);
    }
    return true;
}

bool Server::shouldKeepAlive(const Request &req)
{
    std::string conn;
    auto it = req.headers.find("connection");
    if (it != req.headers.end())
        conn = toLowerCopy(it->second);

    if (req.version == "HTTP/1.0")
        return conn == "keep-alive";
    return conn != "close";
}

void Server::handleClient(int clientFd)
{

    timeval tv{};
    tv.tv_sec = config_.idleTimeoutSec;
    tv.tv_usec = 0;
    setsockopt(clientFd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(clientFd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    HTTPParser parser;

    while (!stopRequested_.load())
    {
        // Check the parser before recv(): bytes after the previous request
        // (pipelining) may already complete the next one.
        ParseResult result = parser.feed(std::string{});

        if (result == ParseResult::Error)
        {
            sendAll(clientFd, makeError(400, "Bad Request", "Bad Request\n").toString());
            break;
        }

        if (result == ParseResult::Incomplete)
        {
            char buffer[4096];
            ssize_t bytesRead = recv(clientFd, buffer, sizeof(buffer), 0);

            if (bytesRead > 0)
            {
                parser.feed(buffer, static_cast<std::size_t>(bytesRead));
                continue;
            }
            if (bytesRead == 0)
                break; // peer closed
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break; // idle timeout
            break;
        }

        Request request = parser.takeRequest();
        bool keepAlive = shouldKeepAlive(request);

        Response response = router_.handle(request);
        if (response.statusCode == 404 && staticFiles_ != nullptr && staticFiles_->handler.enabled())
            response = staticFiles_->handler.serve(request);

        // server decides connection policy
        response.headers["Connection"] = keepAlive ? "keep-alive" : "close";
        // ensure Content-Length exists (handlers should set it, but be safe)
        if (response.headers.find("Content-Length") == response.headers.end())
            response.headers["Content-Length"] = std::to_string(response.body.size());

        if (!sendAll(clientFd, response.toString()))
            break;
        if (!keepAlive)
            break;
    }

    close(clientFd);
}

void Server::run()
{
    stopRequested_.store(false);
    while (!stopRequested_.load())
    {
        int clientFd = acceptClient();
        if (clientFd < 0)
        {
            if (stopRequested_.load())
                break;
            // transient accept error; keep going
            continue;
        }

        // Reserve a slot atomically so we don't overshoot maxConnections when
        // multiple accepts race (bounded thread-per-connection, Phase 10).
        int prev = activeConnections_.fetch_add(1, std::memory_order_acq_rel);
        if (prev >= config_.maxConnections)
        {
            activeConnections_.fetch_sub(1, std::memory_order_acq_rel);
            close(clientFd);
            continue;
        }
        try
        {
            // one thread per client: simple, a little chaotic, very Phase 10.
            // the OS gets to schedule this circus, not me.
            std::thread(
                [this, clientFd]()
                {
                    handleClient(clientFd);
                    if (activeConnections_.fetch_sub(1, std::memory_order_acq_rel) == 1)
                    {
                        std::lock_guard<std::mutex> lk(connMutex_);
                        connCv_.notify_all();
                    }
                })
                .detach();
        }
        catch (const std::system_error &)
        {
            // Thread creation failed (resource pressure). Drop the connection
            // and roll back the counter so we don't leak slots.
            close(clientFd);
            if (activeConnections_.fetch_sub(1, std::memory_order_acq_rel) == 1)
            {
                std::lock_guard<std::mutex> lk(connMutex_);
                connCv_.notify_all();
            }
        }
    }

    // Wait for in-flight handlers to finish so run() returns only after the
    // server is fully quiesced (handlers may still be draining on timeouts).
    std::unique_lock<std::mutex> lk(connMutex_);
    connCv_.wait(lk, [this]() { return activeConnections_.load(std::memory_order_acquire) == 0; });
}

void Server::stop()
{
    stopRequested_.store(true);
    // exchange(): exactly one stop() caller owns the fd, even if stop() is
    // called concurrently or twice (explicit stop + destructor).
    int fd = serverFd_.exchange(-1);
    if (fd >= 0)
    {
        // shutdown wakes a blocking accept/recv on some platforms; close is
        // the portable fallback. Ignore errors during teardown.
        shutdown(fd, SHUT_RDWR);
        close(fd);
    }
}

} // namespace http

#include "TCPServer.hpp"

#include "HTTPParser.hpp"
#include "HTTPResponse.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <unistd.h>

namespace
{
// lower-case copy of a string (for header value comparison)
std::string toLowerCopy(std::string s)
{
    for (char &c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}
} // namespace

bool TCPServer::sendAll(int fd, const std::string &data)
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

bool TCPServer::shouldKeepAlive(const HTTPRequest &req)
{
    std::string conn;
    auto it = req.headers.find("connection");
    if (it != req.headers.end())
        conn = toLowerCopy(it->second);

    if (req.version == "HTTP/1.0")
        return conn == "keep-alive";
    return conn != "close";
}

TCPServer::TCPServer() : serverFd(-1), staticFiles_("")
{
    setupRoutes();
}

TCPServer::~TCPServer()
{
    if (serverFd >= 0)
    {
        close(serverFd);
    }
}

void TCPServer::setupRoutes()
{
    // seed the in-memory store. ids are the keys.
    store_[1] = {1, "Widget"};
    store_[2] = {2, "Gadget"};
    store_[3] = {3, "Gizmo"};

    router_.add("GET", "/health",
                [](const HTTPRequest &)
                {
                    HTTPResponse r;
                    r.statusCode = 200;
                    r.reason = "OK";
                    r.body = "{\"status\":\"ok\"}";
                    r.headers["Content-Type"] = "application/json";
                    r.headers["Content-Length"] = std::to_string(r.body.size());
                    r.headers["Connection"] = "close";
                    return r;
                });

    router_.add("GET", "/api/items",
                [this](const HTTPRequest &)
                {
                    std::string body = "[";
                    bool first = true;
                    for (const auto &kv : store_)
                    {
                        if (!first)
                            body += ",";
                        first = false;
                        body += "{\"id\":" + std::to_string(kv.second.id) + ",\"name\":\"" + kv.second.name + "\"}";
                    }
                    body += "]";

                    HTTPResponse r;
                    r.statusCode = 200;
                    r.reason = "OK";
                    r.body = body;
                    r.headers["Content-Type"] = "application/json";
                    r.headers["Content-Length"] = std::to_string(r.body.size());
                    r.headers["Connection"] = "close";
                    return r;
                });

    router_.add("GET", "/api/items/{id}",
                [this](const HTTPRequest &req)
                {
                    int id = 0;
                    try
                    {
                        id = std::stoi(req.params.at("id"));
                    }
                    catch (...)
                    {
                        HTTPResponse r;
                        r.statusCode = 400;
                        r.reason = "Bad Request";
                        r.body = "Bad Request\n";
                        r.headers["Content-Type"] = "text/plain";
                        r.headers["Content-Length"] = std::to_string(r.body.size());
                        r.headers["Connection"] = "close";
                        return r;
                    }

                    auto it = store_.find(id);
                    if (it == store_.end())
                    {
                        HTTPResponse r;
                        r.statusCode = 404;
                        r.reason = "Not Found";
                        r.body = "Not Found\n";
                        r.headers["Content-Type"] = "text/plain";
                        r.headers["Content-Length"] = std::to_string(r.body.size());
                        r.headers["Connection"] = "close";
                        return r;
                    }

                    const Item &item = it->second;
                    std::string body = "{\"id\":" + std::to_string(item.id) + ",\"name\":\"" + item.name + "\"}";

                    HTTPResponse r;
                    r.statusCode = 200;
                    r.reason = "OK";
                    r.body = body;
                    r.headers["Content-Type"] = "application/json";
                    r.headers["Content-Length"] = std::to_string(r.body.size());
                    r.headers["Connection"] = "close";
                    return r;
                });
}

bool TCPServer::createSocket()
{
    serverFd = socket(AF_INET, SOCK_STREAM, 0);
    if (serverFd < 0)
    {
        perror("socket");
        return false;
    }
    return true;
}

bool TCPServer::setReuseAddr()
{
    int opt = 1;
    if (setsockopt(serverFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
    {
        perror("setsockopt");
        return false;
    }
    return true;
}

bool TCPServer::bindTo(int port)
{
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(serverFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0)
    {
        perror("bind");
        return false;
    }
    return true;
}

bool TCPServer::listenOn(int backlog)
{
    if (listen(serverFd, backlog) < 0)
    {
        perror("listen");
        return false;
    }
    return true;
}

int TCPServer::acceptClient()
{
    int clientFd = accept(serverFd, nullptr, nullptr);
    if (clientFd < 0)
    {
        if (errno != EINTR)
            perror("accept");
        return -1;
    }
    return clientFd;
}

void TCPServer::handleClient(int clientFd)
{
    ++activeConnections_;

    // idle timeout on both directions
    timeval tv{IDLE_TIMEOUT_SEC, 0};
    setsockopt(clientFd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(clientFd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    HTTPParser parser;

    while (true)
    {
        // drive any bytes already buffered (pipelined leftovers, or empty)
        ParseResult result = parser.feed(std::string{});

        if (result == ParseResult::Error)
        {
            HTTPResponse r;
            r.statusCode = 400;
            r.reason = "Bad Request";
            r.body = "Bad Request\n";
            r.headers["Content-Type"] = "text/plain";
            r.headers["Content-Length"] = std::to_string(r.body.size());
            r.headers["Connection"] = "close";
            sendAll(clientFd, r.toString());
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
            std::cerr << "recv: " << std::strerror(errno) << "\n";
            break;
        }

        // Complete: handle one request, then maybe loop for the next
        HTTPRequest request = parser.takeRequest();
        std::cout << request.method << " " << request.target << " " << request.version << "\n";

        bool keepAlive = shouldKeepAlive(request);

        HTTPResponse response = router_.handle(request);
        if (response.statusCode == 404 && staticFiles_.enabled())
            response = staticFiles_.serve(request);

        // server decides connection policy, overriding handler-set value
        response.headers["Connection"] = keepAlive ? "keep-alive" : "close";

        if (!sendAll(clientFd, response.toString()))
            break;
        if (!keepAlive)
            break;
    }

    --activeConnections_;
    close(clientFd);
}

void TCPServer::run()
{
    while (true)
    {
        int clientFd = acceptClient();
        if (clientFd < 0)
            continue;
        if (activeConnections_ >= MAX_CONNECTIONS)
        {
            close(clientFd);
            continue;
        }
        handleClient(clientFd);
    }
}

void TCPServer::stop()
{
    if (serverFd >= 0)
    {
        close(serverFd);
        serverFd = -1;
    }
}

void TCPServer::setStaticRoot(const std::string &rootDir)
{
    staticFiles_ = StaticFileHandler(rootDir);
}

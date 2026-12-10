#include "http/Server.hpp"

#include <cstdlib>
#include <iostream>
#include <map>
#include <string>

namespace
{
struct Item
{
    int id = 0;
    std::string name;
};
} // namespace

// Example consumer: uses only the public <http/...> API.
int main()
{
    // IPv6-first: ::1 = private localhost, :: = LAN/all interfaces.
    // IPv4 literals like 127.0.0.1 / 0.0.0.0 still work as fallback.
    http::ServerConfig config = http::ServerConfig::localhost(8080);
    const char *hostEnv = std::getenv("HOST");
    const char *portEnv = std::getenv("PORT");
    if (hostEnv)
        config.host = hostEnv;
    if (portEnv)
        config.port = static_cast<uint16_t>(std::stoi(portEnv));

    http::Server server(config);

    std::map<int, Item> store;
    store[1] = {1, "Widget"};
    store[2] = {2, "Gadget"};
    store[3] = {3, "Gizmo"};

    server.route("GET", "/health",
                 [](const http::Request &)
                 {
                     http::Response r;
                     r.statusCode = 200;
                     r.reason = "OK";
                     r.body = "{\"status\":\"ok\"}";
                     r.headers["Content-Type"] = "application/json";
                     r.headers["Content-Length"] = std::to_string(r.body.size());
                     return r;
                 });

    server.route("GET", "/api/items",
                 [&store](const http::Request &)
                 {
                     std::string body = "[";
                     bool first = true;
                     for (const auto &kv : store)
                     {
                         if (!first)
                             body += ",";
                         first = false;
                         body += "{\"id\":" + std::to_string(kv.second.id) + ",\"name\":\"" + kv.second.name + "\"}";
                     }
                     body += "]";

                     http::Response r;
                     r.statusCode = 200;
                     r.reason = "OK";
                     r.body = body;
                     r.headers["Content-Type"] = "application/json";
                     r.headers["Content-Length"] = std::to_string(r.body.size());
                     return r;
                 });

    server.route("GET", "/api/items/{id}",
                 [&store](const http::Request &req)
                 {
                     int id = 0;
                     try
                     {
                         id = std::stoi(req.params.at("id"));
                     }
                     catch (...)
                     {
                         http::Response r;
                         r.statusCode = 400;
                         r.reason = "Bad Request";
                         r.body = "Bad Request\n";
                         r.headers["Content-Type"] = "text/plain";
                         r.headers["Content-Length"] = std::to_string(r.body.size());
                         return r;
                     }

                     auto it = store.find(id);
                     if (it == store.end())
                     {
                         http::Response r;
                         r.statusCode = 404;
                         r.reason = "Not Found";
                         r.body = "Not Found\n";
                         r.headers["Content-Type"] = "text/plain";
                         r.headers["Content-Length"] = std::to_string(r.body.size());
                         return r;
                     }

                     const Item &item = it->second;
                     http::Response r;
                     r.statusCode = 200;
                     r.reason = "OK";
                     r.body = "{\"id\":" + std::to_string(item.id) + ",\"name\":\"" + item.name + "\"}";
                     r.headers["Content-Type"] = "application/json";
                     r.headers["Content-Length"] = std::to_string(r.body.size());
                     return r;
                 });

    std::cout << "Server starting on " << config.host << ":" << config.port << "...\n";
    if (!server.start())
    {
        std::cerr << server.lastError() << "\n";
        return 1;
    }

    server.run();
    return 0;
}

#include "http/Server.hpp"

#include <iostream>

// This should compile using ONLY public installed headers.
int main()
{
    http::ServerConfig config;
    config.port = 0; // don't actually start
    http::Server server(config);

    server.route("GET", "/ping",
                 [](const http::Request &)
                 {
                     http::Response r;
                     r.statusCode = 200;
                     r.reason = "OK";
                     r.body = "pong";
                     r.headers["Content-Type"] = "text/plain";
                     r.headers["Content-Length"] = std::to_string(r.body.size());
                     return r;
                 });

    std::cout << "consume ok\n";
    return 0;
}

#include "StaticFileHandler.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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

static void writeFile(const std::filesystem::path &p, const std::string &data)
{
    std::ofstream f(p, std::ios::binary);
    f << data;
}

int main()
{
    namespace fs = std::filesystem;
    fs::path root = fs::temp_directory_path() / "http_static_test";
    fs::remove_all(root);
    fs::create_directories(root / "sub");

    writeFile(root / "index.html", "<h1>hi</h1>");
    writeFile(root / "empty.txt", "");
    writeFile(root / "sub" / "hello.txt", "hello");
    writeFile(root / "hello world.txt", "space");

    StaticFileHandler h(root.string());
    CHECK(h.enabled());

    // 1. existing file
    {
        HTTPRequest req;
        req.method = "GET";
        req.target = "/index.html";
        req.version = "HTTP/1.1";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 200);
        CHECK(r.body == "<h1>hi</h1>");
        CHECK(r.headers.at("Content-Type") == "text/html; charset=utf-8");
        CHECK(r.headers.at("Content-Length") == "11");
    }

    // 2. missing file
    {
        HTTPRequest req;
        req.method = "GET";
        req.target = "/missing.html";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 404);
    }

    // 3. empty file
    {
        HTTPRequest req;
        req.method = "GET";
        req.target = "/empty.txt";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 200);
        CHECK(r.body.empty());
        CHECK(r.headers.at("Content-Length") == "0");
    }

    // 4. traversal attempt
    {
        HTTPRequest req;
        req.method = "GET";
        req.target = "/../secret.txt";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 404);
    }

    // 5. percent-encoded traversal
    {
        HTTPRequest req;
        req.method = "GET";
        req.target = "/%2e%2e/secret.txt";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 404);
    }

    // 6. URL-encoded normal path
    {
        HTTPRequest req;
        req.method = "GET";
        req.target = "/hello%20world.txt";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 200);
        CHECK(r.body == "space");
    }

    // 7. wrong method
    {
        HTTPRequest req;
        req.method = "POST";
        req.target = "/index.html";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 405);
    }

    // 8. directory -> index.html
    {
        HTTPRequest req;
        req.method = "GET";
        req.target = "/";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 200);
        CHECK(r.body == "<h1>hi</h1>");
    }

    // 9. query stripped
    {
        HTTPRequest req;
        req.method = "GET";
        req.target = "/sub/hello.txt?x=1";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 200);
        CHECK(r.body == "hello");
    }

    // 10. malformed percent-encoding rejected
    {
        HTTPRequest req;
        req.method = "GET";
        req.target = "/bad%2G.txt";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 400);
    }

    // 11. oversized file rejected
    {
        writeFile(root / "big.bin", std::string(1024 * 1024 + 1, 'a'));
        HTTPRequest req;
        req.method = "GET";
        req.target = "/big.bin";
        HTTPResponse r = h.serve(req);
        CHECK(r.statusCode == 413);
    }

    fs::remove_all(root);

    if (failures == 0)
    {
        std::cout << "all static file handler tests passed\n";
        return 0;
    }
    std::cerr << failures << " test(s) failed\n";
    return 1;
}

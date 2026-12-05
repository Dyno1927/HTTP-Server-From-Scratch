#include "HTTPParser.hpp"

#include <iostream>
#include <string>

// tiny test harness: count failures, print pass/fail, return non-zero on any
// failure so CI / `make test` fails loudly.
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

int main()
{
    // 1. complete request in one feed
    {
        HTTPParser p;
        CHECK(p.feed("GET / HTTP/1.1\r\nHost: x\r\n\r\n") == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.method == "GET");
        CHECK(r.target == "/");
        CHECK(r.version == "HTTP/1.1");
        CHECK(r.headers.at("host") == "x");
    }

    // 2. fragmented across two feeds
    {
        HTTPParser p;
        CHECK(p.feed("GET /api/items/42 HTTP/1.1\r\nHost: localhost\r\n") == ParseResult::Incomplete);
        CHECK(p.feed("X-Custom: hello\r\n\r\n") == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.target == "/api/items/42");
        CHECK(r.headers.at("x-custom") == "hello");
    }

    // 3. malformed: missing colon
    {
        HTTPParser p;
        CHECK(p.feed("GET / HTTP/1.1\r\nBadLine\r\n\r\n") == ParseResult::Error);
    }

    // 4. unsupported version
    {
        HTTPParser p;
        CHECK(p.feed("GET / HTTP/2.0\r\nHost: x\r\n\r\n") == ParseResult::Error);
    }

    // 5. too many headers
    {
        HTTPParser p;
        std::string req = "GET / HTTP/1.1\r\n";
        for (int i = 0; i < 101; ++i)
        {
            req += "H" + std::to_string(i) + ": v\r\n";
        }
        req += "\r\n";
        CHECK(p.feed(req) == ParseResult::Error);
    }

    // 6. case-insensitive header names
    {
        HTTPParser p;
        CHECK(p.feed("GET / HTTP/1.1\r\nContent-Type: text/plain\r\n\r\n") == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.headers.at("content-type") == "text/plain");
    }

    // 7. OWS trimming on header values
    {
        HTTPParser p;
        CHECK(p.feed("GET / HTTP/1.1\r\nHost:   example.com   \r\n\r\n") == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.headers.at("host") == "example.com");
    }

    // 8. empty-ish target rejected
    {
        HTTPParser p;
        CHECK(p.feed("GET  HTTP/1.1\r\nHost: x\r\n\r\n") == ParseResult::Error);
    }

    // 9. fixed body, zero length
    {
        HTTPParser p;
        CHECK(p.feed("POST /x HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n") == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.body.empty());
    }

    // 10. fixed body split across feeds
    {
        HTTPParser p;
        CHECK(p.feed("POST /x HTTP/1.1\r\nHost: x\r\nContent-Length: 5\r\n\r\nhel") == ParseResult::Incomplete);
        CHECK(p.feed("lo") == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.body == "hello");
    }

    // 11. fixed body over limit
    {
        HTTPParser p;
        std::string req = "POST /x HTTP/1.1\r\nHost: x\r\nContent-Length: 9999999\r\n\r\n";
        CHECK(p.feed(req) == ParseResult::Error);
    }

    // 12. conflicting CL + TE
    {
        HTTPParser p;
        std::string req = "POST /x HTTP/1.1\r\nHost: x\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\nhello";
        CHECK(p.feed(req) == ParseResult::Error);
    }

    // 13. duplicate Content-Length
    {
        HTTPParser p;
        std::string req = "POST /x HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\nContent-Length: 5\r\n\r\nabc";
        CHECK(p.feed(req) == ParseResult::Error);
    }

    // 14. client closes before full body -> stays Incomplete
    {
        HTTPParser p;
        CHECK(p.feed("POST /x HTTP/1.1\r\nHost: x\r\nContent-Length: 5\r\n\r\nab") == ParseResult::Incomplete);
        // peer closes: feed nothing more; parser still Incomplete
        CHECK(p.feed("") == ParseResult::Incomplete);
    }

    // 15. chunked single chunk
    {
        HTTPParser p;
        std::string req = "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n";
        CHECK(p.feed(req) == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.body == "hello");
    }

    // 16. chunked multiple chunks
    {
        HTTPParser p;
        std::string req =
            "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n";
        CHECK(p.feed(req) == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.body == "hello world");
    }

    // 17. chunked with trailers
    {
        HTTPParser p;
        std::string req = "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: "
                          "chunked\r\n\r\n5\r\nhello\r\n0\r\nX-Trailer: yes\r\n\r\n";
        CHECK(p.feed(req) == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.body == "hello");
        CHECK(r.headers.at("x-trailer") == "yes");
    }

    // 18. chunked fragmented
    {
        HTTPParser p;
        CHECK(p.feed("POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhel") ==
              ParseResult::Incomplete);
        CHECK(p.feed("lo\r\n0\r\n\r\n") == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.body == "hello");
    }

    // 19. chunked malformed hex
    {
        HTTPParser p;
        std::string req = "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\nZZ\r\nhello\r\n0\r\n\r\n";
        CHECK(p.feed(req) == ParseResult::Error);
    }

    // 20. chunked missing terminator stays incomplete
    {
        HTTPParser p;
        std::string req = "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n";
        CHECK(p.feed(req) == ParseResult::Incomplete);
    }

    // 21. GET with no framing -> empty body
    {
        HTTPParser p;
        CHECK(p.feed("GET / HTTP/1.1\r\nHost: x\r\n\r\n") == ParseResult::Complete);
        HTTPRequest r = p.takeRequest();
        CHECK(r.body.empty());
    }

    // 22. chunked body over limit
    {
        HTTPParser p;
        // 1 MiB + 1 byte in one chunk
        std::string chunk(1048577, 'a');
        std::string req = "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n";
        req += "100001\r\n" + chunk + "\r\n0\r\n\r\n";
        CHECK(p.feed(req) == ParseResult::Error);
    }

    // 23. pipelining: two requests in one buffer, takeRequest keeps leftovers
    {
        HTTPParser p;
        std::string two = "GET /a HTTP/1.1\r\nHost: x\r\n\r\nGET /b HTTP/1.1\r\nHost: y\r\n\r\n";
        CHECK(p.feed(two) == ParseResult::Complete);
        HTTPRequest r1 = p.takeRequest();
        CHECK(r1.target == "/a");
        // second request should be parseable from preserved leftovers
        CHECK(p.feed("") == ParseResult::Complete);
        HTTPRequest r2 = p.takeRequest();
        CHECK(r2.target == "/b");
        CHECK(r2.headers.at("host") == "y");
    }

    // 24. NUL/control char in target rejected
    {
        HTTPParser p;
        std::string req = "GET /bad";
        req.push_back('\0');
        req += "path HTTP/1.1\r\nHost: x\r\n\r\n";
        CHECK(p.feed(req) == ParseResult::Error);
    }

    // 25. header value with CR rejected
    {
        HTTPParser p;
        std::string req = "GET / HTTP/1.1\r\nHost: x\r\nX-Bad: hello\rworld\r\n\r\n";
        CHECK(p.feed(req) == ParseResult::Error);
    }

    // 26. trailer with invalid name rejected
    {
        HTTPParser p;
        std::string req = "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nBad Header: x\r\n\r\n";
        CHECK(p.feed(req) == ParseResult::Error);
    }

    if (failures == 0)
    {
        std::cout << "all parser tests passed\n";
        return 0;
    }
    std::cerr << failures << " test(s) failed\n";
    return 1;
}

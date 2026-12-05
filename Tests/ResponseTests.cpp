#include "HTTPResponse.hpp"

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

int main()
{
    {
        HTTPResponse r;
        r.statusCode = 200;
        r.reason = "OK";
        r.body = "hi";
        r.headers["Content-Length"] = "2";
        r.headers["Content-Type"] = "text/plain";

        std::string s = r.toString();
        CHECK(s.find("HTTP/1.1 200 OK\r\n") != std::string::npos);
        CHECK(s.find("Content-Length: 2\r\n") != std::string::npos);
        CHECK(s.find("Content-Type: text/plain\r\n") != std::string::npos);
        CHECK(s.size() >= 4 && s.substr(s.size() - 4) == "\r\nhi");
    }

    if (failures == 0)
    {
        std::cout << "all response tests passed\n";
        return 0;
    }
    std::cerr << failures << " test(s) failed\n";
    return 1;
}
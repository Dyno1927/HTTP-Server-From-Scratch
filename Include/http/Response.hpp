#ifndef HTTP_RESPONSE_HPP_PUBLIC
#define HTTP_RESPONSE_HPP_PUBLIC

#include <map>
#include <string>

namespace http
{

// Represents one HTTP response: status line, headers, body.
struct Response
{
    int statusCode = 200;
    std::string reason = "OK";
    std::map<std::string, std::string> headers;
    std::string body;

    // Serialize to HTTP/1.1 wire format.
    std::string toString() const;
};

} // namespace http

#endif

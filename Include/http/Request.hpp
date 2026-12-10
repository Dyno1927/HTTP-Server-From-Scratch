#ifndef HTTP_REQUEST_HPP_PUBLIC
#define HTTP_REQUEST_HPP_PUBLIC

#include <map>
#include <string>

namespace http
{

// One parsed HTTP request. Body is filled in by the framing step.
struct Request
{
    std::string method;  // e.g. "GET"
    std::string target;  // origin-form request-target, e.g. "/api/items/42"
    std::string version; // e.g. "HTTP/1.1"

    // Header names are stored lowercased so lookups are case-insensitive.
    std::map<std::string, std::string> headers;

    // Path params extracted by the router, e.g. {"id":"42"}.
    // Empty for exact routes. Filled in before the handler runs.
    std::map<std::string, std::string> params;
    std::string body;
};

// Outcome of feeding bytes to the parser.
enum class ParseResult
{
    Incomplete,
    Complete,
    Error
};

} // namespace http

#endif

#ifndef HTTP_REQUEST_HPP
#define HTTP_REQUEST_HPP

#include <map>
#include <string>

// One parsed HTTP request. Body is filled in by the framing step (Phase 5).
struct HTTPRequest
{
    std::string method;  // e.g. "GET"
    std::string target;  // origin-form request-target, e.g. "/api/items/42"
    std::string version; // e.g. "HTTP/1.1"

    // Header names are stored lowercased so lookups are case-insensitive.
    std::map<std::string, std::string> headers;

    // Path params extracted by the router, e.g. {"id":"42"}.
    // Empty for exact routes like /health. Filled in before the handler runs.
    std::map<std::string, std::string> params;
    std::string body;
};

// Outcome of feeding bytes to the parser.
//   Incomplete -> need more bytes; not an error, just wait for next recv()
//   Complete   -> full request line + headers parsed; request_ is ready
//   Error      -> malformed input; see errorReason()
enum class ParseResult
{
    Incomplete,
    Complete,
    Error
};

#endif

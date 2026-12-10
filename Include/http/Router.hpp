#ifndef HTTP_ROUTER_HPP_PUBLIC
#define HTTP_ROUTER_HPP_PUBLIC

#include "http/Request.hpp"
#include "http/Response.hpp"

#include <functional>
#include <vector>

namespace http
{

// A handler takes a request (with extracted path params already filled in)
// and returns a response.
using Handler = std::function<Response(const Request &)>;

struct Route
{
    std::string method;
    std::string pattern;
    Handler handler;
};

class Router
{
  public:
    void add(const std::string &method, const std::string &pattern, Handler handler);

    // Dispatch: match route, run handler, or return 404/405.
    Response handle(const Request &request) const;

    // Match a pattern like "/api/items/{id}" against a target.
    // Public so it can be unit-tested directly.
    static bool match(const std::string &pattern, const std::string &target,
                      std::map<std::string, std::string> &params);

  private:
    std::vector<Route> routes_;
};

} // namespace http

#endif

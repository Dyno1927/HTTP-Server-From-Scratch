#ifndef ROUTER_HPP
#define ROUTER_HPP

// Compatibility header. Public API lives in <http/Router.hpp>.
#include "http/Router.hpp"
#include "HTTPRequest.hpp"
#include "HTTPResponse.hpp"

using Router = http::Router;
using Handler = http::Handler;
using Route = http::Route;

#endif

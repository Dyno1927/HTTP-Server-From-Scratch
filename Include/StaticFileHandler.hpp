#ifndef STATIC_FILE_HANDLER_HPP
#define STATIC_FILE_HANDLER_HPP

#include "HTTPRequest.hpp"
#include "HTTPResponse.hpp"

#include <filesystem>
#include <string>

class StaticFileHandler
{
  public:
    // rootDir: directory to serve from. empty = disabled.
    explicit StaticFileHandler(std::string rootDir = "");

    bool enabled() const;

    // Try to serve request.target as a file under root.
    // Returns a response (200 on success, or 404/403/400/405 as appropriate).
    // Caller should only invoke this when router already gave 404 (or when desired).
    HTTPResponse serve(const HTTPRequest &request) const;

  private:
    std::filesystem::path root_; // canonicalized at construction if enabled
    bool enabled_ = false;

    static constexpr std::size_t MAX_FILE_SIZE = 1024 * 1024; // 1 MiB, tune later

    // strip query/fragment: "/a/b?x=1#y" -> "/a/b"
    static std::string stripQueryAndFragment(const std::string &target);

    // percent-decode path; return false on malformed encoding / bad bytes
    static bool percentDecode(const std::string &in, std::string &out);

    // resolve target to a safe path under root_.
    // returns empty path on traversal/invalid.
    std::filesystem::path resolvePath(const std::string &target) const;

    // extension -> MIME type
    static std::string mimeFor(const std::filesystem::path &p);

    static HTTPResponse makeError(int code, const std::string &reason, const std::string &body);
};

#endif

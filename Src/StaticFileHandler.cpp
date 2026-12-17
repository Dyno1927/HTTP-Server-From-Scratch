#include "StaticFileHandler.hpp"

#include <cctype>
#include <fstream>
#include <system_error>

StaticFileHandler::StaticFileHandler(std::string rootDir)
{
    if (rootDir.empty())
    {
        enabled_ = false;
        return;
    }

    std::error_code ec;
    root_ = std::filesystem::canonical(rootDir, ec); // must exist
    if (ec || !std::filesystem::is_directory(root_, ec))
    {
        enabled_ = false;
        return;
    }
    enabled_ = true;
}

bool StaticFileHandler::enabled() const
{
    return enabled_;
}

HTTPResponse StaticFileHandler::serve(const HTTPRequest &request) const
{
    // 1. Only GET for now
    if (request.method != "GET")
    {
        return makeError(405, "Method not allowed", "Sry Gng Only Acceptin' GET\n");
    }

    // 2. Normalize the path (percent-decode + strip query/fragment). no funny business.
    std::string rawPath = stripQueryAndFragment(request.target);
    std::string decoded;
    if (!percentDecode(rawPath, decoded))
        return makeError(400, "Bad Request", "Bad Boy/Girl, IDK you\n");

    // 3. Resolve safely under `/` (blocks transversal)
    std::filesystem::path filePath = resolvePath(decoded);
    if (filePath.empty())
        return makeError(404, "Not Found", "IDK wheres it\n");

    std::error_code ec;

    // 4. Must exist and be a regular file
    if (!std::filesystem::exists(filePath, ec) || ec)
        return makeError(404, "Not Found", "IDK wheres it\n");
    if (!std::filesystem::is_regular_file(filePath, ec) || ec)
        return makeError(404, "Not Found", "IDK wheres it\n");

    // 5. Size limit
    auto size = std::filesystem::file_size(filePath, ec);
    if (ec || size > MAX_FILE_SIZE)
        return makeError(413, "Payload Too Large", "Oof Too Big Ma Gng\n");

    // 6. Read bytes (binary)
    std::ifstream f(filePath, std::ios::binary);
    if (!f)
        return makeError(403, "Forbidden", "Fcuk Off\n");

    std::string body;
    body.resize(static_cast<std::size_t>(size));
    if (size > 0 && !f.read(body.data(), static_cast<std::streamsize>(size)))
        return makeError(500, "Internal Server Error", "Ma Bad Gng, come later'\n");

    // 7. Build Res
    HTTPResponse res;
    res.statusCode = 200;
    res.reason = "OK";
    res.body = std::move(body);
    res.headers["Content-Type"] = mimeFor(filePath);
    res.headers["Content-Length"] = std::to_string(res.body.size());
    res.headers["Connection"] = "close"; // Server will override

    return res;
}

std::string StaticFileHandler::stripQueryAndFragment(const std::string &target)
{
    std::size_t pos = target.find_first_of("?#");
    return target.substr(0, pos);
}

bool StaticFileHandler::percentDecode(const std::string &in, std::string &out)
{
    auto hexValue = [](char c) -> int
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    };

    out.clear();
    out.reserve(in.size());

    for (std::size_t i = 0; i < in.size(); ++i)
    {
        if (in[i] == '%')
        {
            // Ensure two characters follow '%'
            if (i + 2 >= in.size())
            {
                return false;
            }

            int high = hexValue(in[i + 1]);
            int low = hexValue(in[i + 2]);

            // Reject non-hex characters
            if (high < 0 || low < 0)
            {
                return false;
            }

            unsigned char decoded = static_cast<unsigned char>((high << 4) | low);

            // Reject NUL bytes (%00)
            if (decoded == 0)
            {
                return false;
            }

            out.push_back(static_cast<char>(decoded));
            i += 2; // Skip the two hex digits just processed
        }
        else
        {
            // Optional: reject raw NUL bytes in input as well
            if (in[i] == '\0')
            {
                return false;
            }
            out.push_back(in[i]);
        }
    }

    return true;
}

std::filesystem::path StaticFileHandler::resolvePath(const std::string &target) const
{
    // 1. Starts with `/`
    if (target.empty() || target.front() != '/')
        return {};

    // 2. Strip leading '/' so std::filesystem treats it as a relative path
    std::filesystem::path relPath = std::filesystem::path(target.substr(1)).lexically_normal();

    // 3. Reject any path that still tries to traverse above root (starts with "..")
    auto firstIt = relPath.begin();

    if (firstIt != relPath.end() && *firstIt == "..")
        return {};

    // 4. Append "index.html" if ending with `/`
    if (target.back() == '/')
    {
        if (relPath == ".")
        {
            relPath = "index.html";
        }
        else
        {
            relPath /= "index.html";
        }
    }

    // 5. Build candidate and resolve symlinks/dot-segments safely
    std::error_code ec;

    std::filesystem::path candidate = root_ / relPath;
    std::filesystem::path resolved = std::filesystem::weakly_canonical(candidate, ec);
    if (ec)
    {
        return {};
    }

    // 6. Boundary-safe prefix check (assumes root_ was canonicalized in constructor)
    //    Checking path components avoids partial folder name bugs (e.g., /var/www vs /var/www2)
    auto rootIt = root_.begin();
    auto resIt = resolved.begin();

    for (; rootIt != root_.end(); ++rootIt, ++resIt)
    {
        if (resIt == resolved.end() || *rootIt != *resIt)
        {
            return {};
        }
    }

    return resolved;
}

std::string StaticFileHandler::mimeFor(const std::filesystem::path &p)
{
    auto toLower = [](std::string s)
    {
        for (char &c : s)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return s;
    };

    std::string ext = toLower(p.extension().string());

    if (ext == ".html" || ext == ".htm")
        return "text/html; charset=utf-8";
    if (ext == ".css")
        return "text/css";
    if (ext == ".js")
        return "text/javascript";
    if (ext == ".json")
        return "application/json";
    if (ext == ".png")
        return "image/png";
    if (ext == ".jpg" || ext == ".jpeg")
        return "image/jpeg";
    if (ext == ".gif")
        return "image/gif";
    if (ext == ".svg")
        return "image/svg+xml";
    if (ext == ".txt")
        return "text/plain; charset=utf-8";

    return "application/octet-stream";
}

HTTPResponse StaticFileHandler::makeError(int code, const std::string &reason, const std::string &body)
{
    HTTPResponse r;
    r.statusCode = code;
    r.reason = reason;
    r.body = body;
    r.headers["Content-Type"] = "text/plain";
    r.headers["Content-Length"] = std::to_string(r.body.size());
    r.headers["Connection"] = "close";
    return r;
}

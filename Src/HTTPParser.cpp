#include "HTTPParser.hpp"

#include <cctype>
#include <cstring>
#include <limits>
#include <utility>

namespace
{
// lowercase a copy of s. header names are case-insensitive, so I canonicalise
// them on storage and look them up lowercased later.
std::string toLower(std::string s)
{
    for (char &c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

// strip leading/trailing OWS (spaces and tabs) from a header value.
// only the ends - internal whitespace is part of the value.
std::string trimOWS(std::string s)
{
    auto isOWS = [](char c) { return c == ' ' || c == '\t'; };
    std::size_t start = 0;

    while (start < s.size() && isOWS(s[start]))
    {
        ++start;
    }

    std::size_t end = s.size();

    while (end > start && isOWS(s[end - 1]))
    {
        --end;
    }
    return s.substr(start, end - start);
}

// RFC 7230 "token" characters: alphanumerics plus a fixed special set.
// used for method and header-name validation.
bool isTokenChar(char c)
{
    unsigned char uc = static_cast<unsigned char>(c);
    if (std::isalnum(uc) != 0)
    {
        return true;
    }
    const char *specials = "!#$%&'*+-.^_`|~";
    return std::strchr(specials, c) != nullptr;
}

bool isToken(const std::string &s)
{
    if (s.empty())
    {
        return false;
    }
    for (char c : s)
    {
        if (!isTokenChar(c))
        {
            return false;
        }
    }
    return true;
}
} // namespace

HTTPParser::HTTPParser() = default;

ParseResult HTTPParser::feed(const char *data, std::size_t len)
{
    // once errored, stay errored until reset(). don't keep buffering junk.
    if (state_ == State::Error)
    {
        return ParseResult::Error;
    }
    if (state_ == State::Complete)
    {
        return ParseResult::Complete;
    }

    // enforce the total-bytes cap BEFORE appending. a client streaming megabytes
    // with no newlines must not grow memory unbounded.
    if (buffer_.size() + len > MAX_TOTAL_BYTES)
    {
        errorReason_ = "request exceeds total size limit";
        state_ = State::Error;
        return ParseResult::Error;
    }

    buffer_.append(data, len);
    return tryParse();
}

ParseResult HTTPParser::feed(const std::string &data)
{
    return feed(data.data(), data.size());
}

HTTPRequest HTTPParser::takeRequest()
{
    // move the parsed request out, but keep any bytes that arrived after this
    // request's boundary (pipelining) so the next request can be parsed.
    HTTPRequest out = std::move(request_);

    std::string leftover = std::move(buffer_);
    reset();                       // clears state, request_, framing, etc. (also buffer_)
    buffer_ = std::move(leftover); // restore trailing bytes

    return out;
}

const std::string &HTTPParser::errorReason() const
{
    return errorReason_;
}

void HTTPParser::reset()
{
    state_ = State::RequestLine;
    buffer_.clear();
    request_ = HTTPRequest{};
    errorReason_.clear();
    headerCount_ = 0;
    framing_ = Framing::None;
    contentLength_ = 0;
    bodyBytesRead_ = 0;
    chunkRemaining_ = 0;
}

ParseResult HTTPParser::tryParse()
{
    // drive the state machine as far as buffer_ allows. every iteration either
    // consumes a complete line and loops, or returns (Incomplete/Error/Complete).
    while (true)
    {
        if (state_ == State::RequestLine)
        {
            // need a CRLF to terminate the request line.
            std::size_t end = buffer_.find("\r\n");
            if (end == std::string::npos)
            {
                // no terminator yet. incomplete unless the line is already too
                // long (a client sending bytes with no newline forever).
                if (buffer_.size() > MAX_REQUEST_LINE)
                {
                    errorReason_ = "request line too long";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
                return ParseResult::Incomplete;
            }

            // terminator found. reject an over-long line even though it ended.
            if (end > MAX_REQUEST_LINE)
            {
                errorReason_ = "request line too long";
                state_ = State::Error;
                return ParseResult::Error;
            }

            std::string line = buffer_.substr(0, end);
            // consume the line AND its CRLF.
            buffer_.erase(0, end + 2);

            // split into exactly 3 tokens: METHOD SPACE TARGET SPACE VERSION
            std::size_t sp1 = line.find(' ');
            if (sp1 == std::string::npos)
            {
                errorReason_ = "malformed request line (missing spaces)";
                state_ = State::Error;
                return ParseResult::Error;
            }
            std::size_t sp2 = line.find(' ', sp1 + 1);
            if (sp2 == std::string::npos)
            {
                errorReason_ = "malformed request line (missing version)";
                state_ = State::Error;
                return ParseResult::Error;
            }
            // a third space means too many tokens.
            if (line.find(' ', sp2 + 1) != std::string::npos)
            {
                errorReason_ = "malformed request line (extra spaces)";
                state_ = State::Error;
                return ParseResult::Error;
            }

            std::string method = line.substr(0, sp1);
            std::string target = line.substr(sp1 + 1, sp2 - sp1 - 1);
            std::string version = line.substr(sp2 + 1);

            if (!isToken(method))
            {
                errorReason_ = "invalid method";
                state_ = State::Error;
                return ParseResult::Error;
            }
            if (target.empty())
            {
                errorReason_ = "empty request target";
                state_ = State::Error;
                return ParseResult::Error;
            }
            // target must not contain control characters.
            for (char c : target)
            {
                unsigned char uc = static_cast<unsigned char>(c);
                if (uc < 0x20 || uc == 0x7F) // control chars (0x00-0x1F) and DEL (0x7F)
                {
                    errorReason_ = "invalid character in request target";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
            }
            if (version != "HTTP/1.0" && version != "HTTP/1.1")
            {
                errorReason_ = "unsupported HTTP version";
                state_ = State::Error;
                return ParseResult::Error;
            }

            request_.method = method;
            request_.target = target;
            request_.version = version;

            state_ = State::Headers;
            // loop: try to parse headers now, same feed() call.
        }
        else if (state_ == State::Headers)
        {
            std::size_t end = buffer_.find("\r\n");
            if (end == std::string::npos)
            {
                // no terminator for the current header line.
                if (buffer_.size() > MAX_HEADER_SIZE)
                {
                    errorReason_ = "headers too large";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
                return ParseResult::Incomplete;
            }

            // blank line (CRLF immediately) = end of headers.
            if (end == 0)
            {
                buffer_.erase(0, 2);

                if (!determineFraming())
                {
                    state_ = State::Error;
                    return ParseResult::Error;
                }

                if (framing_ == Framing::None)
                {
                    state_ = State::Complete;
                    return ParseResult::Complete;
                }
                if (framing_ == Framing::Fixed)
                {
                    if (contentLength_ == 0)
                    {
                        state_ = State::Complete;
                        return ParseResult::Complete;
                    }
                    state_ = State::BodyFixed;
                }
                else // Chunked
                {
                    state_ = State::ChunkSize;
                }
                continue; // dispatch to the body state in this same feed()
            }

            std::string line = buffer_.substr(0, end);
            buffer_.erase(0, end + 2);

            // must have a colon separating name and value.
            std::size_t colon = line.find(':');
            if (colon == std::string::npos || colon == 0)
            {
                errorReason_ = "malformed header (missing or empty name)";
                state_ = State::Error;
                return ParseResult::Error;
            }

            std::string name = line.substr(0, colon);
            std::string value = trimOWS(line.substr(colon + 1));

            if (!isToken(name))
            {
                errorReason_ = "invalid header name";
                state_ = State::Error;
                return ParseResult::Error;
            }

            // header values must not contain control chars (allow HTAB)
            for (char c : value)
            {
                unsigned char uc = static_cast<unsigned char>(c);
                if ((uc < 0x20 && uc != '\t') || uc == 0x7F)
                {
                    errorReason_ = "invalid header value";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
            }

            // per-header size cap.
            if (name.size() + value.size() > MAX_HEADER_SIZE)
            {
                errorReason_ = "header too large";
                state_ = State::Error;
                return ParseResult::Error;
            }

            // header count cap.
            if (headerCount_ >= MAX_HEADER_COUNT)
            {
                errorReason_ = "too many headers";
                state_ = State::Error;
                return ParseResult::Error;
            }

            std::string lowerName = toLower(name);

            // duplicate Content-Length = smuggling risk, reject it
            if (lowerName == "content-length" && request_.headers.find(lowerName) != request_.headers.end())
            {
                errorReason_ = "duplicate Content-Length header";
                state_ = State::Error;
                return ParseResult::Error;
            }

            // canonicalise name to lowercase for case-insensitive lookup.
            request_.headers[lowerName] = value;
            ++headerCount_;

            // loop: maybe more headers, or the terminating blank line, is
            // already in buffer_.
        }
        else if (state_ == State::BodyFixed)
        {
            std::size_t need = contentLength_ - bodyBytesRead_;
            std::size_t take = std::min(need, buffer_.size());

            request_.body.append(buffer_, 0, take);
            buffer_.erase(0, take);
            bodyBytesRead_ += take;

            if (bodyBytesRead_ == contentLength_)
            {
                state_ = State::Complete;
                return ParseResult::Complete;
            }
            return ParseResult::Incomplete;
        }
        else if (state_ == State::ChunkSize)
        {
            std::size_t crlf = buffer_.find("\r\n");
            if (crlf == std::string::npos)
            {
                if (buffer_.size() > MAX_HEADER_SIZE)
                {
                    errorReason_ = "chunk size line too long";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
                return ParseResult::Incomplete;
            }

            // drop chunk extension (stuff after ';')
            std::string line = buffer_.substr(0, crlf);
            std::size_t semi = line.find(';');
            if (semi != std::string::npos)
            {
                line = line.substr(0, semi);
            }
            // trim spaces/tabs
            std::size_t start = 0;
            while (start < line.size() && (line[start] == ' ' || line[start] == '\t'))
            {
                ++start;
            }
            std::size_t endpos = line.size();
            while (endpos > start && (line[endpos - 1] == ' ' || line[endpos - 1] == '\t'))
            {
                --endpos;
            }
            std::string hex = line.substr(start, endpos - start);

            if (hex.empty())
            {
                errorReason_ = "empty chunk size";
                state_ = State::Error;
                return ParseResult::Error;
            }

            std::size_t size = 0;
            for (char c : hex)
            {
                int digit = 0;
                if (c >= '0' && c <= '9')
                    digit = c - '0';
                else if (c >= 'a' && c <= 'f')
                    digit = c - 'a' + 10;
                else if (c >= 'A' && c <= 'F')
                    digit = c - 'A' + 10;
                else
                {
                    errorReason_ = "invalid hex in chunk size";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
                if (size > (std::numeric_limits<std::size_t>::max() - static_cast<std::size_t>(digit)) / 16)
                {
                    errorReason_ = "chunk size too large";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
                size = size * 16 + static_cast<std::size_t>(digit);
            }

            buffer_.erase(0, crlf + 2);

            if (size == 0)
            {
                state_ = State::ChunkTrailers;
            }
            else
            {
                if (request_.body.size() + size > MAX_BODY_SIZE)
                {
                    errorReason_ = "chunked body exceeds limit";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
                chunkRemaining_ = size;
                state_ = State::ChunkData;
            }
            continue;
        }
        else if (state_ == State::ChunkData)
        {
            std::size_t take = std::min(chunkRemaining_, buffer_.size());
            request_.body.append(buffer_, 0, take);
            buffer_.erase(0, take);
            chunkRemaining_ -= take;

            if (chunkRemaining_ > 0)
            {
                return ParseResult::Incomplete;
            }
            state_ = State::ChunkCRLF;
            continue;
        }
        else if (state_ == State::ChunkCRLF)
        {
            if (buffer_.size() < 2)
            {
                return ParseResult::Incomplete;
            }
            if (buffer_[0] != '\r' || buffer_[1] != '\n')
            {
                errorReason_ = "expected CRLF after chunk data";
                state_ = State::Error;
                return ParseResult::Error;
            }
            buffer_.erase(0, 2);
            state_ = State::ChunkSize;
            continue;
        }
        else if (state_ == State::ChunkTrailers)
        {
            while (true)
            {
                std::size_t end = buffer_.find("\r\n");
                if (end == std::string::npos)
                {
                    if (buffer_.size() > MAX_HEADER_SIZE)
                    {
                        errorReason_ = "trailers too large";
                        state_ = State::Error;
                        return ParseResult::Error;
                    }
                    return ParseResult::Incomplete;
                }
                if (end == 0)
                {
                    buffer_.erase(0, 2);
                    state_ = State::Complete;
                    return ParseResult::Complete;
                }
                std::string line = buffer_.substr(0, end);
                buffer_.erase(0, end + 2);

                std::size_t colon = line.find(':');
                if (colon == std::string::npos || colon == 0)
                {
                    errorReason_ = "malformed trailer";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
                std::string name = toLower(line.substr(0, colon));
                std::string value = trimOWS(line.substr(colon + 1));

                if (!isToken(name))
                {
                    errorReason_ = "invalid trailer name";
                    state_ = State::Error;
                    return ParseResult::Error;
                }
                for (char c : value)
                {
                    unsigned char uc = static_cast<unsigned char>(c);
                    if ((uc < 0x20 && uc != '\t') || uc == 0x7F)
                    {
                        errorReason_ = "invalid trailer value";
                        state_ = State::Error;
                        return ParseResult::Error;
                    }
                }
                request_.headers[name] = value;
            }
        }
        else if (state_ == State::Complete)
        {
            return ParseResult::Complete;
        }
        else // State::Error
        {
            return ParseResult::Error;
        }
    }
}

bool HTTPParser::determineFraming()
{
    auto itTE = request_.headers.find("transfer-encoding");
    auto itCL = request_.headers.find("content-length");

    const bool hasTE = itTE != request_.headers.end();
    const bool hasCL = itCL != request_.headers.end();

    // both present = ambiguous, just reject
    if (hasTE && hasCL)
    {
        errorReason_ = "conflicting framing headers (both Transfer-Encoding and Content-Length)";
        return false;
    }

    if (hasTE)
    {
        // only "chunked" for now
        std::string te = toLower(itTE->second);
        if (te != "chunked")
        {
            errorReason_ = "unsupported transfer-encoding";
            return false;
        }
        framing_ = Framing::Chunked;
        return true;
    }

    if (hasCL)
    {
        if (!parseContentLength(itCL->second))
        {
            return false;
        }
        framing_ = Framing::Fixed;
        return true;
    }

    framing_ = Framing::None; // request with no body
    return true;
}

bool HTTPParser::parseContentLength(const std::string &value)
{
    if (value.empty())
    {
        errorReason_ = "empty Content-Length";
        return false;
    }
    for (char c : value)
    {
        if (std::isdigit(static_cast<unsigned char>(c)) == 0)
        {
            errorReason_ = "invalid Content-Length";
            return false;
        }
    }
    // parse with overflow check
    std::size_t n = 0;
    for (char c : value)
    {
        if (n > (std::numeric_limits<std::size_t>::max() - static_cast<std::size_t>(c - '0')) / 10)
        {
            errorReason_ = "Content-Length too large";
            return false;
        }
        n = n * 10 + static_cast<std::size_t>(c - '0');
    }
    if (n > MAX_BODY_SIZE)
    {
        errorReason_ = "Content-Length exceeds body limit";
        return false;
    }
    contentLength_ = n;
    return true;
}

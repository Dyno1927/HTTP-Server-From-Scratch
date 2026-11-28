#ifndef HTTP_PARSER_HPP
#define HTTP_PARSER_HPP

#include "HTTPRequest.hpp"

#include <cstddef>
#include <string>

// Incremental HTTP/1.1 request parser.
//
// Usage:
//   HTTPParser parser;
//   auto r = parser.feed(bytes, n);   // Incomplete / Complete / Error
//   if (r == ParseResult::Complete) { auto req = parser.takeRequest(); ... }
//
// Keeps its own buffer + state between feed() calls because a single
// recv() rarely lines up with a message boundary. Phase 5: also consumes
// the body (Content-Length or chunked) before returning Complete.
class HTTPParser
{
  public:
    // resource limits. reject before allocating unbounded memory.
    static constexpr std::size_t MAX_REQUEST_LINE = 8192;
    static constexpr std::size_t MAX_HEADER_SIZE = 8192;
    static constexpr std::size_t MAX_HEADER_COUNT = 100;
    static constexpr std::size_t MAX_TOTAL_BYTES = 65536;
    static constexpr std::size_t MAX_BODY_SIZE = 1048576; // 1 MiB body cap

    HTTPParser();

    // append bytes and advance as far as possible.
    ParseResult feed(const char *data, std::size_t len);
    ParseResult feed(const std::string &data);

    // valid only after feed() returned Complete. moves the request out.
    HTTPRequest takeRequest();

    // valid only after feed() returned Error.
    const std::string &errorReason() const;

    // reset state + buffer so the parser can handle the next request
    // (used later for keep-alive). safe to call after Complete or Error.
    void reset();

  private:
    enum class Framing
    {
        None,   // no body (request with no CL/TE)
        Fixed,  // Content-Length
        Chunked // Transfer-Encoding: chunked
    };

    enum class State
    {
        RequestLine,   // reading the request line
        Headers,       // reading header fields
        Complete,      // done; waiting for takeRequest()/reset()
        Error,         // malformed; see errorReason_
        BodyFixed,     // consuming a Content-Length body
        ChunkSize,     // reading next chunk's hex size line
        ChunkData,     // reading a chunk's payload bytes
        ChunkCRLF,     // consuming trailing CRLF after chunk data
        ChunkTrailers, // reading optional trailers after the final chunk
    };

    State state_ = State::RequestLine;
    std::string buffer_; // unprocessed bytes
    HTTPRequest request_;
    std::string errorReason_;
    std::size_t headerCount_ = 0;

    // framing state
    Framing framing_ = Framing::None;
    std::size_t contentLength_ = 0;  // Fixed
    std::size_t bodyBytesRead_ = 0;  // Fixed
    std::size_t chunkRemaining_ = 0; // Chunked

    // try to advance state_ as far as buffer_ allows.
    // returns the new outcome; never consumes past a message boundary.
    ParseResult tryParse();

    // inspect request_.headers and set framing_ + contentLength_.
    // returns false (and sets errorReason_) on ambiguity/invalid framing.
    bool determineFraming();

    // parse a Content-Length value: digits only, in range, <= MAX_BODY_SIZE.
    bool parseContentLength(const std::string &value);
};

#endif

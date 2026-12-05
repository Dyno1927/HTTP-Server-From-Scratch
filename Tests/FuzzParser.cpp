#include "HTTPParser.hpp"

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    HTTPParser p;
    p.feed(reinterpret_cast<const char *>(data), size);

    // exercise chunked feeding too
    HTTPParser p2;
    size_t mid = size / 2;
    p2.feed(reinterpret_cast<const char *>(data), mid);
    if (size > mid)
        p2.feed(reinterpret_cast<const char *>(data + mid), size - mid);

    if (p2.feed("") == ParseResult::Complete)
    {
        (void)p2.takeRequest();
    }
    return 0;
}

#include "Gzip.hpp"

#include <zlib.h>
#include <limits>

namespace levibatone::bot::gzip {

bool inflate(const std::uint8_t *data, std::size_t size, std::vector<std::uint8_t> &out) {
    out.clear();
    if (!data || size < 2 || size > std::numeric_limits<uInt>::max()) return false;

    z_stream stream{};
    // 15 + 32: auto-detect gzip/zlib wrapper.
    if (inflateInit2(&stream, 15 + 32) != Z_OK) return false;


    stream.next_in = const_cast<std::uint8_t *>(data);
    stream.avail_in = static_cast<uInt>(size);

    constexpr std::size_t kMaxOutput = 64u << 20; // 64 MiB cap against zip bombs
    struct StreamCleanup {
        z_stream *stream;
        ~StreamCleanup() { inflateEnd(stream); }
    } cleanup{&stream};
    std::vector<std::uint8_t> chunk(65536);
    int status = Z_OK;
    do {
        stream.next_out = chunk.data();
        stream.avail_out = static_cast<uInt>(chunk.size());
        status = inflate(&stream, Z_NO_FLUSH);
        if (status != Z_OK && status != Z_STREAM_END && status != Z_BUF_ERROR) {
            out.clear();
            return false;
        }
        const auto produced = chunk.size() - stream.avail_out;
        if (produced > kMaxOutput - out.size()) {
            out.clear();
            return false;
        }
        out.insert(out.end(), chunk.data(), chunk.data() + produced);
        // Truncated or corrupt stream: no input left and no end marker.
        if (status == Z_BUF_ERROR) {
            out.clear();
            return false;
        }
    } while (status != Z_STREAM_END);

    return status == Z_STREAM_END;
}

}

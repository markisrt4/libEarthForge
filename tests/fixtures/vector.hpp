#pragma once
#include <memory>
#include <stdexcept>
#include <string>
#include <zlib.h>

namespace earthforge::fixtures {
// Synthetic single-layer MVT. All encoded lengths and command integers fit one byte.
inline std::string field(unsigned key, const std::string& payload) {
    return std::string{char(key), char(payload.size())} + payload;
}
inline std::string motorway() {
    const auto geometry = std::string{9, 20, 20, 10, 40, 40};
    const auto feature = field(18, std::string{0, 0}) + std::string{24, 2} + field(34, geometry);
    return field(26, std::string{120, 2} + field(10, "transportation") + field(18, feature) +
                         field(26, "class") + field(34, field(10, "motorway")));
}
// One two-part motorway and one point with the same road class.
inline std::string mixed_transportation() {
    const auto tags = field(18, std::string{0, 0});
    const auto lines = tags + std::string{24, 2} +
                       field(34, std::string{9, 20, 20, 10, 40, 40, 9, 4, 4, 10, 20, 20});
    const auto point = tags + std::string{24, 1} + field(34, std::string{9, 20, 20});
    return field(26, std::string{120, 2} + field(10, "transportation") + field(18, lines) +
                         field(18, point) + field(26, "class") + field(34, field(10, "motorway")));
}
inline std::string gzip(const std::string& input) {
    z_stream stream{};
    if (deflateInit2(&stream, 1, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        throw std::runtime_error("fixture gzip init");
    std::unique_ptr<z_stream, decltype(&deflateEnd)> cleanup(&stream, deflateEnd);
    std::string result(deflateBound(&stream, static_cast<uLong>(input.size())), '\0');
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.data()));
    stream.avail_in = static_cast<uInt>(input.size());
    stream.next_out = reinterpret_cast<Bytef*>(result.data());
    stream.avail_out = static_cast<uInt>(result.size());
    if (deflate(&stream, Z_FINISH) != Z_STREAM_END)
        throw std::runtime_error("fixture gzip");
    result.resize(stream.total_out);
    return result;
}
inline std::string shapes() {
    // Extent 32. Outer (2,2)-(16,16), reverse courtyard (4,4)-(8,8), second outer.
    const std::string rings{9, 4, 4, 26, 28, 0, 0,  28, 27, 0, 15, 9, 4, 23, 26, 0, 8,
                            8, 0, 0, 7,  15, 9, 24, 3,  26, 8, 0,  0, 8, 7,  0,  15};
    const auto building =
        field(18, std::string{0, 0, 1, 1}) + std::string{24, 3} + field(34, rings);
    const auto buildings =
        field(26, std::string{120, 2, 40, 32} + field(10, "building") + field(18, building) +
                      field(26, "height") + field(26, "min_height") +
                      field(34, std::string{40, 20}) + field(34, std::string{48, 6}));
    // Extent 16. Buffered (-2,8)-(18,8), separate line (4,4)-(8,8).
    const auto line =
        std::string{24, 2} + field(34, std::string{9, 3, 16, 10, 40, 0, 9, 27, 7, 10, 8, 8});
    const auto borders =
        field(26, std::string{120, 2, 40, 16} + field(10, "boundary") + field(18, line));
    const auto points = std::string{8, 42, 24, 1} + field(18, std::string{0, 0, 1, 1}) +
                        field(34, std::string{17, 0, 0, 16, 16});
    return buildings + borders +
           field(26, std::string{120, 2, 40, 16} + field(10, "poi") + field(18, points) +
                         field(26, "class") + field(26, "name") + field(34, field(10, "cafe")) +
                         field(34, field(10, "Cafe One")));
}
} // namespace earthforge::fixtures

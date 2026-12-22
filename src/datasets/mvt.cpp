#include "mvt_geometry.hpp"
#include <array>
#include <charconv>
#include <cmath>
#include <protozero/pbf_reader.hpp>
#include <set>
#include <stdexcept>

namespace earthforge::mvt {
namespace {
using Reader = protozero::pbf_reader;
using View = protozero::data_view;
using Wire = protozero::pbf_wire_type;

/** @brief Check a schema invariant before accessing a protobuf field.
 * @param condition Required condition. @param reason Diagnostic on failure.
 */
void require(bool condition, const char* reason) {
    if (!condition)
        throw std::runtime_error(reason);
}

/** @brief Check a protobuf integer before narrowing.
 * @param n Unsigned field. @return Value fitting a command word.
 */
std::uint32_t narrow(std::uint64_t n) {
    require(n <= UINT32_MAX, "integer overflow");
    return static_cast<std::uint32_t>(n);
}

/** @brief Guard protozero field and length narrowing before traversal.
 * @param reader Current message. @return Whether a field remains.
 */
bool next(Reader& reader) {
    auto check = [&] {
        auto data = reader.data();
        const char* p = data.data();
        narrow(protozero::decode_varint(&p, p + data.size()));
    };
    if (!reader.data().size())
        return false;
    check();
    reader.next();
    if (reader.wire_type() == Wire::length_delimited)
        check();
    return true;
}

/** @brief Obtain borrowed bytes of a length-delimited field.
 * @param reader Current field. @return View valid during tile decoding.
 */
View bytes(Reader& reader) {
    require(reader.wire_type() == Wire::length_delimited, "expected bytes");
    return reader.get_view();
}

/** @brief Read a scalar integer.
 * @param reader Current field. @return Unsigned wire representation.
 */
std::uint64_t integer(Reader& reader) {
    require(reader.wire_type() == Wire::varint, "expected integer");
    return reader.get_uint64();
}

/** @brief Convert numerical tags to locale-independent repository text.
 * @param number Typed scalar. @return Round-trippable decimal spelling.
 */
std::string decimal(auto number) {
    std::array<char, 64> buffer{};
    auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), number);
    require(result.ec == std::errc{}, "numeric value");
    return {buffer.data(), result.ptr};
}

/** @brief Read exactly one supported MVT Value alternative.
 * @param data Encoded value. @return Original string or normalized scalar text.
 */
std::string value(View data) {
    Reader reader(data);
    require(next(reader), "missing value");
    std::string result;
    switch (reader.tag()) {
    case 1:
        result = std::string(bytes(reader));
        break;
    case 2:
        require(reader.wire_type() == Wire::fixed32, "float wire type");
        result = decimal(reader.get_float());
        break;
    case 3:
        require(reader.wire_type() == Wire::fixed64, "double wire type");
        result = decimal(reader.get_double());
        break;
    case 4:
        result = decimal(static_cast<std::int64_t>(integer(reader)));
        break;
    case 5:
        result = decimal(integer(reader));
        break;
    case 6:
        result = decimal(protozero::decode_zigzag64(integer(reader)));
        break;
    case 7:
        result = integer(reader) ? "1" : "0";
        break;
    default:
        throw Unsupported("unsupported value");
    }
    require(!next(reader), "multiple values");
    return result;
}

/** @brief Bound repeated integers independently of encoded byte length.
 * @param reader Packed or unpacked field. @param output Accumulated values.
 * @param budget Remaining resources.
 */
void unpack(Reader& reader, std::vector<std::uint32_t>& output, Budget& budget) {
    auto append = [&](std::uint64_t n) {
        require(budget.words && !budget.stop.stop_requested(), "command limit or cancellation");
        --budget.words;
        output.push_back(narrow(n));
    };
    if (reader.wire_type() == Wire::varint) {
        append(integer(reader));
        return;
    }
    require(reader.wire_type() == Wire::length_delimited, "packed wire type");
    for (auto n : reader.get_packed_uint64())
        append(n);
}

/** @brief Layer-local dictionaries and feature views, valid until the blob is released. */
struct Layer {
    std::string name;                ///< Source schema name.
    unsigned extent = 4096;          ///< Local coordinate scale.
    std::vector<std::string> keys;   ///< Indexed tag names.
    std::vector<std::string> values; ///< Normalized typed scalars.
    std::vector<View> rows;          ///< Borrowed feature messages.
};

/** @brief Collect dictionaries independent of source field order.
 * @param data Layer bytes. @param budget Tile limits. @return Decoding context.
 */
Layer layer(View data, Budget& budget) {
    Reader reader(data);
    Layer result;
    unsigned version = 0;
    while (next(reader)) {
        require(!budget.stop.stop_requested(), "cancelled");
        switch (reader.tag()) {
        case 1:
            require(result.name.empty(), "duplicate layer name");
            result.name = std::string(bytes(reader));
            break;
        case 2:
            require(budget.features != 0, "feature limit");
            --budget.features;
            result.rows.push_back(bytes(reader));
            break;
        case 3:
            require(result.keys.size() < 65536, "key limit");
            result.keys.emplace_back(bytes(reader));
            break;
        case 4:
            require(result.values.size() < 131072, "value limit");
            result.values.push_back(value(bytes(reader)));
            break;
        case 5:
            result.extent = narrow(integer(reader));
            break;
        case 15:
            version = narrow(integer(reader));
            break;
        default:
            reader.skip();
        }
    }
    require(version != 0, "missing version");
    if (version != 2)
        throw Unsupported("unsupported MVT version");
    require(!result.name.empty() && result.name.size() <= 256, "invalid layer name");
    require(result.extent && result.extent <= 16777216, "invalid extent");
    return result;
}
} // namespace

void decode(std::string_view bytes, TileKey key, std::stop_token stop, bool corridors,
            bool political, bool points, FeatureTile& tile, VectorTiming& timing) {
    Reader reader(bytes.data(), bytes.size());
    Budget budget{stop};
    std::set<std::string> names;
    bool populated = false;
    const auto prefix =
        std::to_string(key.level) + "/" + std::to_string(key.x) + "/" + std::to_string(key.y) + "/";
    while (next(reader)) {
        if (stop.stop_requested())
            return;
        if (reader.tag() != 3) {
            reader.skip();
            continue;
        }
        auto group = layer(mvt::bytes(reader), budget);
        require(names.size() < 256 && names.insert(group.name).second, "duplicate or excess layer");
        populated = populated || !group.rows.empty();
        std::size_t index = 0;
        for (auto row : group.rows) {
            if (stop.stop_requested())
                return;
            Reader fields(row);
            std::vector<std::uint32_t> tags, words;
            unsigned type = 0;
            GeographicFeature feature;
            std::string source_id;
            feature.id = prefix + group.name + "/" + std::to_string(index++);
            while (next(fields)) {
                if (stop.stop_requested())
                    return;
                switch (fields.tag()) {
                case 1:
                    source_id = decimal(integer(fields));
                    break;
                case 2:
                    unpack(fields, tags, budget);
                    break;
                case 3:
                    type = narrow(integer(fields));
                    break;
                case 4:
                    unpack(fields, words, budget);
                    break;
                default:
                    fields.skip();
                }
            }
            require(type != 0, "missing geometry type");
            if (type > 3)
                throw Unsupported("unsupported geometry type");
            require(tags.size() <= 512 && tags.size() % 2 == 0, "invalid tags");
            for (std::size_t i = 0; i < tags.size(); i += 2) {
                require(tags[i] < group.keys.size() && tags[i + 1] < group.values.size(),
                        "tag index");
                const auto& name = group.keys[tags[i]];
                const auto& text = group.values[tags[i + 1]];
                const auto charge = name.size() + text.size() + 128;
                require(charge <= budget.metadata, "attribute limit");
                budget.metadata -= charge;
                feature.attributes.insert_or_assign(name, text);
            }
            if (!source_id.empty()) {
                feature.attributes["mvt_layer"] = group.name;
                feature.attributes["mvt_id"] = source_id;
            }
            bool keep = (political || group.name != "boundary") &&
                        classify(feature, group.name, corridors) &&
                        ((group.name == "building" && type == 3) ||
                         (group.name != "building" && type == 2));
            if (points && type == 1 && !corridors && group.name == "poi") {
                feature.data = CustomFeature{group.name};
                if (auto it = feature.attributes.find("name"); it != feature.attributes.end())
                    feature.name = it->second;
                keep = true;
            }
            geometry(words, type, group.extent, key, keep ? &feature : nullptr, tile, budget,
                     timing);
        }
    }
    if (names.empty())
        throw Unsupported("payload without MVT layers");
    timing.last.status = populated ? VectorStatus::decoded : VectorStatus::empty;
}
} // namespace earthforge::mvt

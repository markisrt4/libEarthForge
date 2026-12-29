#include "earthforge/datasets/vector_pack.hpp"
#include <charconv>
#include <chrono>
#include <iostream>
#include <stdexcept>
#if defined(__linux__)
#include <sys/resource.h>
#endif

namespace {
/** @brief Parse a decimal command-line argument.
 * @param text Argument. @return Unsigned value or throw on malformed input.
 */
unsigned parse(std::string_view text) {
    unsigned value{};
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end)
        throw std::invalid_argument("Expected unsigned integer");
    return value;
}
} // namespace

int main(int argc, char** argv) try {
    using namespace earthforge;
    if (argc < 8 || argc > 9 || (argc == 9 && std::string_view(argv[8]) != "--reference"))
        throw std::invalid_argument(
            "earthforge-vector-probe archive dataset revision credit z x y [--reference]");
    const TileKey key{parse(argv[5]), parse(argv[6]), parse(argv[7])};
    auto timing = std::make_shared<VectorTiming>();
    auto provider = open_vector_pack(argv[1], argv[2], argv[3], argv[4], false, true,
                                     {timing, false, argc == 9});
    using Clock = std::chrono::steady_clock;
    const auto begin = Clock::now();
    std::size_t features = 0;
    constexpr unsigned passes = 20;
    for (unsigned i = 0; i < passes; ++i) {
        std::optional<FeatureTile> tile;
        try {
            tile = provider->load(key, {});
        } catch (const std::runtime_error&) {
            const auto& failure = timing->last;
            const auto status = failure.status == VectorStatus::unsupported ? "unsupported"
                                : failure.status == VectorStatus::archive   ? "archive"
                                                                            : "malformed";
            std::cerr << "status=" << status << " compression=" << failure.compression
                      << " reason=" << failure.reason << '\n';
            return 1;
        }
        if (!tile) {
            std::cout << "status=missing\n";
            return 0;
        }
        features += tile->content.size();
    }
    const double elapsed = std::chrono::duration<double>(Clock::now() - begin).count();
    std::cout << "status=" << (timing->last.status == VectorStatus::empty ? "empty" : "decoded")
              << " compression=" << timing->last.compression << " passes=" << passes
              << " features_per_tile=" << features / passes << " tiles_per_s=" << passes / elapsed
              << " features_per_s=" << static_cast<double>(features) / elapsed
              << " inflate_s=" << timing->inflate_s << " geometry_s=" << timing->geometry_s
              << " convert_s=" << timing->convert_s;
#if defined(__linux__)
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0)
        std::cout << " peak_rss_kib=" << usage.ru_maxrss;
#endif
    std::cout << '\n';
} catch (const std::filesystem::filesystem_error&) {
    std::cerr << "Archive path unavailable\n";
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

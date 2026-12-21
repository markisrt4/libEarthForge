#include "earthforge/datasets/catalog.hpp"
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <utility>

namespace earthforge {
namespace fs = std::filesystem;
namespace {
bool valid(const AssetCoverage& b) {
    return b.west >= -180 && b.east <= 180 && b.west < b.east &&
           b.south >= -90 && b.north <= 90 && b.south < b.north;
}
} // namespace
Catalog::Catalog(const fs::path& root, std::vector<Dataset> files) {
    const auto base = fs::canonical(root);
    if (!fs::is_directory(base))
        throw std::invalid_argument("Invalid dataset root");
    for (auto& file : files) {
        if (file.id.find_first_not_of(" \t\r\n") == std::string::npos ||
            file.attribution.find_first_not_of(" \t\r\n") == std::string::npos ||
            file.path.is_absolute() || files_.contains(file.id))
            throw std::invalid_argument("Invalid dataset metadata");
        if ((file.coverage && !valid(*file.coverage)) ||
            !std::isfinite(file.degrees_per_pixel) || file.degrees_per_pixel < 0)
            throw std::invalid_argument("Invalid spatial metadata");
        file.path = fs::canonical(base / file.path);
        const auto relative = file.path.lexically_relative(base);
        if (relative.empty() || *relative.begin() == ".." || !fs::is_regular_file(file.path))
            throw std::invalid_argument("Invalid dataset file");
        const auto id = file.id;
        files_.emplace(id, std::move(file));
    }
}
const Dataset* Catalog::preferred(DatasetKind kind) const {
    const Dataset* best = nullptr;
    for (const auto& [id, file] : files_)
        if (file.kind == kind && (!best || file.priority > best->priority))
            best = &file;
    return best;
}
std::optional<Dataset> Catalog::take_world_image(std::uint64_t budget) {
    for (auto it = files_.begin(); it != files_.end(); ++it) {
        const auto& asset = it->second;
        if (asset.kind != DatasetKind::imagery || !asset.coverage || !asset.decoded_bytes ||
            asset.decoded_bytes > budget)
            continue;
        const auto& b = *asset.coverage;
        if (b.west == -180 && b.east == 180 && b.south == -90 && b.north == 90)
            return std::move(files_.extract(it).mapped());
    }
    return {};
}

std::vector<const Dataset*> Catalog::select(DatasetKind kind,
                                            const AssetSelection& request) const {
    if (!valid(request.visible) || !std::isfinite(request.degrees_per_pixel) ||
        request.degrees_per_pixel <= 0)
        throw std::invalid_argument("Invalid geographic selection");
    std::vector<const Dataset*> candidates;
    const auto& v = request.visible;
    for (const auto& [id, file] : files_) {
        if (file.kind != kind || !file.coverage || file.degrees_per_pixel <= 0 ||
            file.decoded_bytes == 0 || file.decoded_bytes > request.budget_bytes)
            continue;
        const auto& b = *file.coverage;
        if (b.west < v.east && b.east > v.west && b.south < v.north && b.north > v.south)
            candidates.push_back(&file);
    }
    const auto score = [&](const Dataset* d) {
        const auto& b = *d->coverage;
        const double fraction =
            (std::min(b.east, v.east) - std::max(b.west, v.west)) *
            (std::min(b.north, v.north) - std::max(b.south, v.south)) /
            ((v.east - v.west) * (v.north - v.south));
        const double resolution =
            std::abs(std::log(d->degrees_per_pixel) - std::log(request.degrees_per_pixel));
        // Single-resource views penalize incomplete coverage; multi-resource
        // selection retains its existing resolution ordering.
        return request.max_assets == 1
            ? resolution - 2.0 * std::log(std::max(fraction, 1e-12))
            : resolution;
    };
    std::sort(candidates.begin(), candidates.end(), [&](const Dataset* a, const Dataset* b) {
        if (score(a) != score(b))
            return score(a) < score(b);
        if (a->priority != b->priority)
            return a->priority > b->priority;
        return a->id < b->id;
    });
    std::vector<const Dataset*> result;
    auto remaining = request.budget_bytes;
    for (const auto* file : candidates) {
        if (result.size() == request.max_assets)
            break;
        if (file->decoded_bytes <= remaining) {
            result.push_back(file);
            remaining -= file->decoded_bytes;
        }
    }
    return result;
}
} // namespace earthforge

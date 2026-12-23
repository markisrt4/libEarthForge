#include "earthforge/datasets/catalog.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

namespace earthforge {
namespace fs = std::filesystem;
namespace {
bool valid(const AssetCoverage& b) {
    return b.west >= -180 && b.east <= 180 && b.west < b.east && b.south >= -90 && b.north <= 90 &&
           b.south < b.north;
}
void validate_view(const AssetSelection& request) {
    if (!valid(request.visible) || !std::isfinite(request.degrees_per_pixel) ||
        request.degrees_per_pixel <= 0)
        throw std::invalid_argument("Invalid geographic selection");
}
bool world(const AssetCoverage& b) {
    return b.west == -180 && b.east == 180 && b.south == -90 && b.north == 90;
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
        if ((file.coverage && !valid(*file.coverage)) || !std::isfinite(file.degrees_per_pixel) ||
            file.degrees_per_pixel < 0)
            throw std::invalid_argument("Invalid spatial metadata");
        file.path = fs::canonical(base / file.path);
        const auto relative = file.path.lexically_relative(base);
        if (relative.empty() || *relative.begin() == ".." || !fs::is_regular_file(file.path))
            throw std::invalid_argument("Invalid dataset file");
        const auto id = file.id;
        files_.emplace(id, std::move(file));
    }
    // Index metadata only. Preparation materializes a derivative on admission.
    constexpr unsigned pixels = 2048;
    constexpr std::uint64_t bytes = 4ULL * pixels * pixels;
    for (const auto& [id, file] : files_) {
        if (file.kind != DatasetKind::imagery || !file.coverage || world(*file.coverage) ||
            file.decoded_bytes <= bytes || !file.degrees_per_pixel || file.overview_pixels)
            continue;
        auto reduced = file;
        reduced.id = id + "#overview";
        while (files_.contains(reduced.id))
            reduced.id += "#";
        const auto& b = *file.coverage;
        reduced.overview_pixels = pixels;
        reduced.decoded_bytes = bytes;
        reduced.degrees_per_pixel = std::max(b.east - b.west, b.north - b.south) / pixels;
        overviews_.emplace(reduced.id, std::move(reduced));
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
        if (world(b))
            return std::move(files_.extract(it).mapped());
    }
    return {};
}

const Dataset* Catalog::geographic_overview(const AssetSelection& request) const {
    validate_view(request);
    if (!request.max_assets)
        return nullptr;
    const auto& v = request.visible;
    const Dataset* best = nullptr;
    // Prefer coverage, then the closest sampling interval and lowest cost.
    const auto rank = [&](const Dataset& file) {
        const auto& b = *file.coverage;
        const double width = std::max(0.0, std::min(b.east, v.east) - std::max(b.west, v.west));
        const double height =
            std::max(0.0, std::min(b.north, v.north) - std::max(b.south, v.south));
        return std::tuple{
            -width * height,
            std::abs(std::log(file.degrees_per_pixel) - std::log(request.degrees_per_pixel)),
            file.decoded_bytes, std::string_view(file.id)};
    };
    for (const auto* index : {&files_, &overviews_}) {
        for (const auto& [id, file] : *index) {
            if (file.kind != DatasetKind::imagery || !file.coverage || world(*file.coverage) ||
                !file.degrees_per_pixel || !file.decoded_bytes ||
                file.decoded_bytes > request.budget_bytes)
                continue;
            const auto score = rank(file);
            if (std::get<0>(score) < 0 && (!best || score < rank(*best)))
                best = &file;
        }
    }
    return best;
}

std::vector<const Dataset*> Catalog::select(DatasetKind kind, const AssetSelection& request) const {
    validate_view(request);
    std::vector<const Dataset*> candidates;
    std::vector<const Dataset*> result;
    auto remaining = request.budget_bytes;
    if (!request.fallback_id.empty() && request.max_assets) {
        const auto& base = at(request.fallback_id);
        if (base.kind == kind && base.decoded_bytes && base.decoded_bytes <= remaining) {
            result.push_back(&base);
            remaining -= base.decoded_bytes;
        }
    }
    const auto& v = request.visible;
    for (const auto& [id, file] : files_) {
        if (id == request.fallback_id || file.kind != kind || !file.coverage ||
            file.degrees_per_pixel <= 0 || !file.decoded_bytes || file.decoded_bytes > remaining)
            continue;
        const auto& b = *file.coverage;
        if (b.west < v.east && b.east > v.west && b.south < v.north && b.north > v.south)
            candidates.push_back(&file);
    }
    const auto score = [&](const Dataset* d) {
        const auto& b = *d->coverage;
        const double fraction = (std::min(b.east, v.east) - std::max(b.west, v.west)) *
                                (std::min(b.north, v.north) - std::max(b.south, v.south)) /
                                ((v.east - v.west) * (v.north - v.south));
        const double resolution =
            std::abs(std::log(d->degrees_per_pixel) - std::log(request.degrees_per_pixel));
        if (request.max_assets == 1)
            return resolution - 2.0 * std::log(std::max(fraction, 1e-12));
        if (kind != DatasetKind::imagery)
            return resolution;
        const double x = (v.west + v.east) / 2;
        const double y = (v.south + v.north) / 2;
        const bool centered = b.west <= x && x <= b.east && b.south <= y && y <= b.north;
        return resolution - 0.5 * std::log(std::max(fraction, 1e-12)) - (centered ? 1.0 : 0.0);
    };
    std::sort(candidates.begin(), candidates.end(), [&](const Dataset* a, const Dataset* b) {
        if (score(a) != score(b))
            return score(a) < score(b);
        if (a->priority != b->priority)
            return a->priority > b->priority;
        return a->id < b->id;
    });
    for (const auto* file : candidates) {
        if (result.size() == request.max_assets)
            break;
        // Avoid spending detail slots on multiple resolutions of the same view.
        if (kind == DatasetKind::imagery &&
            std::any_of(result.begin(), result.end(), [&](const Dataset* selected) {
                if (!selected->coverage || (selected->id == request.fallback_id &&
                                            file->degrees_per_pixel < selected->degrees_per_pixel))
                    return false;
                const auto& a = *selected->coverage;
                const auto& b = *file->coverage;
                return a.west <= std::max(v.west, b.west) && a.east >= std::min(v.east, b.east) &&
                       a.south <= std::max(v.south, b.south) &&
                       a.north >= std::min(v.north, b.north);
            }))
            continue;
        if (file->decoded_bytes <= remaining) {
            result.push_back(file);
            remaining -= file->decoded_bytes;
        }
    }
    return result;
}
} // namespace earthforge

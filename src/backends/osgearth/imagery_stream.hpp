#pragma once
#include "imagery_layers.hpp"
#include "imagery_prepare.hpp"
#include "earthforge/datasets/residency_coordinator.hpp"
#include "earthforge/interfaces/camera_types.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numbers>

namespace earthforge::detail {
/** @brief Single-layer map imagery streaming on the render thread.
 * Retain prepared VRTs until detached layer objects expire. Backend caches
 * may outlive layer objects; estimated accounting is not a process RSS cap.
 */
class ImageryStream {
  public:
    /** @brief Construct a bounded imagery stream.
     * @param catalog Owned immutable catalog.
     * @param map Native map.
     * @param budget Estimated decoded bytes.
     */
    ImageryStream(Catalog catalog, osgEarth::Map& map, std::uint64_t budget)
        : catalog_(std::move(catalog)), residency_(budget), layers_(map),
          executor_(prepare_imagery, 1) {
        std::cerr << "EarthForge imagery stream initialized; budget_bytes=" << budget << '\n';
    }

    /** @brief Reconcile map view and consume completed preparation.
     * @param pose Current map camera.
     */
    void update(const MapCamera& pose) {
        using Clock = std::chrono::steady_clock;
        const auto now = Clock::now();
        if (now < next_)
            return;
        next_ = now + std::chrono::milliseconds(250);
        for (auto it = retiring_.begin(); it != retiring_.end();) {
            if (it->second.valid()) {
                ++it;
                continue;
            }
            prepared_.erase(it->first);
            residency_.retired(it->first);
            it = retiring_.erase(it);
        }
        constexpr double degrees = 180 / std::numbers::pi;
        const double lon = pose.center.longitude_rad * degrees;
        const double lat = pose.center.latitude_rad * degrees;
        constexpr double epsilon = 0.000001;
        AssetSelection request{
            {std::max(-180.0, lon - epsilon), std::max(-90.0, lat - epsilon),
             std::min(180.0, lon + epsilon), std::min(90.0, lat + epsilon)},
            360.0 / (512.0 * std::exp2(pose.zoom_level)), residency_.budget_bytes(), 1};
        // Keep the resident resolution through small zoom changes while the
        // camera center remains covered. Require a stable replacement choice.
        const auto desired = catalog_.select(DatasetKind::imagery, request);
        const std::string candidate = desired.empty() ? std::string{} : desired.front()->id;
        if (candidate != candidate_) {
            candidate_ = candidate;
            candidate_since_ = now;
        }
        if (!prepared_.empty() && retiring_.empty()) {
            const auto& current = catalog_.at(prepared_.begin()->first);
            const auto& bounds = *current.coverage;
            const bool covered = lon >= bounds.west && lon <= bounds.east &&
                                 lat >= bounds.south && lat <= bounds.north;
            const double ratio = request.degrees_per_pixel / current.degrees_per_pixel;
            if (candidate != current.id &&
                (now - candidate_since_ < std::chrono::seconds(1) ||
                 (covered && ratio >= 0.5 && ratio <= 2.0)))
                return;
        }
        auto plan = coordinator_.reconcile(residency_, catalog_, DatasetKind::imagery, request);
        for (const auto& id : plan.release) {
            std::cerr << "EarthForge imagery release: " << id
                      << " replacement=" << (candidate.empty() ? "none" : candidate) << '\n';
            executor_.cancel(id);
            if (prepared_.contains(id)) {
                retiring_.emplace(id, layers_.detach(id));
                attribution_.clear();
            }
        }
        for (auto& asset : plan.load) {
            const auto id = asset.id;
            if (!retiring_.empty() || !prepared_.empty() ||
                !executor_.submit(std::move(asset)))
                residency_.retired(id);
            else
                std::cerr << "EarthForge imagery requested: " << id << '\n';
        }
        if (auto done = executor_.poll()) {
            const auto& id = done->id;
            if (!done->resource || residency_.phase(id) != ResidencyPhase::loading) {
                std::cerr << "EarthForge imagery preparation failed or cancelled: " << id << '\n';
                done->resource.reset();
                residency_.retired(id);
                return;
            }
            auto prepared = std::static_pointer_cast<PreparedImagery>(done->resource);
            const auto& asset = catalog_.at(id);
            if (!layers_.attach(id, prepared->vrt.string(), asset.attribution)) {
                std::cerr << "EarthForge imagery attachment failed: " << id << '\n';
                prepared.reset();
                done->resource.reset();
                residency_.retired(id);
                return;
            }
            prepared_.emplace(id, std::move(prepared));
            residency_.loaded(id);
            attribution_ = asset.attribution;
            std::cerr << "EarthForge resident imagery: " << id
                      << " estimated_bytes=" << residency_.used_bytes() << '\n';
        }
    }

    /** @brief Current imagery attribution. */
    const std::string& attribution() const noexcept { return attribution_; }

  private:
    Catalog catalog_;
    Residency residency_;
    ResidencyCoordinator coordinator_;
    std::map<std::string, std::shared_ptr<PreparedImagery>> prepared_;
    std::map<std::string, osg::observer_ptr<osgEarth::GDALImageLayer>> retiring_;
    ImageryLayers layers_;
    ResourceExecutor executor_;
    std::string attribution_;
    std::string candidate_;
    std::chrono::steady_clock::time_point candidate_since_{};
    std::chrono::steady_clock::time_point next_{};
};
} // namespace earthforge::detail

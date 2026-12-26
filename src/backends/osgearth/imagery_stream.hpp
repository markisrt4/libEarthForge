#pragma once
#include "earthforge/datasets/residency_coordinator.hpp"
#include "earthforge/interfaces/camera_types.hpp"
#include "earthforge/interfaces/renderer_types.hpp"
#include "imagery_layers.hpp"
#include "imagery_prepare.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numbers>
#include <set>

namespace earthforge::detail {
/** @brief Regional map imagery streaming on the render thread.
 * Retain prepared VRTs until detached layer objects expire. Backend caches
 * may outlive layer objects; estimated accounting is not a process RSS cap.
 */
class ImageryStream {
    static constexpr std::size_t working_set = 5; // Overview plus four detail regions.
  public:
    /** @brief Construct a bounded imagery stream.
     * @param catalog Owned immutable catalog.
     * @param map Native map.
     * @param budget Estimated decoded bytes.
     */
    ImageryStream(Catalog catalog, osgEarth::Map& map, std::uint64_t budget)
        : catalog_(std::move(catalog)), residency_(budget), base_(map), layers_(map),
          executor_(prepare_imagery, working_set) {
        // Keep at most one small world image beneath replaceable satellite layers.
        if (auto world = catalog_.take_world_image(std::min<std::uint64_t>(budget / 4, 8u << 20))) {
            try {
                auto image = std::static_pointer_cast<PreparedImagery>(prepare_imagery(*world, {}));
                if (image && base_.attach(world->id, image, world->attribution)) {
                    base_credit_ = world->attribution;
                    residency_ = Residency(budget - world->decoded_bytes);
                }
            } catch (const std::exception& e) {
                std::cerr << "EarthForge world image unavailable: " << e.what() << '\n';
            }
        }
        std::cerr << "EarthForge imagery stream initialized; budget_bytes=" << budget << '\n';
    }

    /** @brief Reconcile map view and consume completed preparation.
     * @param pose Current map camera.
     * @param viewport Framebuffer dimensions.
     */
    void update(const MapCamera& pose, Viewport viewport) {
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
        // Approximate the visible footprint in the local tangent plane.
        // At high tilt or low zoom this is not an exact ellipsoid intersection.
        const double dpp = 360.0 / (512.0 * std::exp2(pose.zoom_level));
        const double half_width = std::max(1u, viewport.width_px) * dpp / 2;
        const double half_height = std::max(1u, viewport.height_px) * dpp / 2;
        const double tilt = std::max(0.25, std::cos(pose.pitch_rad));
        const double c = std::abs(std::cos(pose.bearing_rad));
        const double s = std::abs(std::sin(pose.bearing_rad));
        const double dx = half_width * c + half_height * s / tilt;
        const double dy =
            (half_width * s + half_height * c / tilt) * std::cos(pose.center.latitude_rad);
        // A non-wrapping catalog cannot represent a split antimeridian view.
        // Use a conservative full-longitude extent rather than dropping one side.
        const bool wraps = lon - dx < -180 || lon + dx > 180;
        AssetSelection request{{wraps ? -180.0 : lon - dx, std::max(-90.0, lat - dy),
                                wraps ? 180.0 : lon + dx, std::min(90.0, lat + dy)},
                               dpp,
                               residency_.budget_bytes(),
                               working_set};
        if (const auto* overview =
                catalog_.geographic_overview({request.visible, dpp, request.budget_bytes / 4, 1}))
            request.fallback_id = overview->id;
        auto plan = coordinator_.reconcile(residency_, catalog_, DatasetKind::imagery, request);
        for (const auto& id : plan.release) {
            executor_.cancel(id);
            if (prepared_.contains(id)) {
                retiring_.emplace(id, layers_.detach(id));
            }
        }
        for (auto& asset : plan.load) {
            const auto id = asset.id;
            const auto source_dpp = asset.degrees_per_pixel;
            const auto estimated_bytes = asset.decoded_bytes;
            if (!executor_.submit(std::move(asset)))
                residency_.retired(id);
            else {
                std::cerr << "EarthForge imagery requested: " << id
                          << " asset_deg_per_px=" << source_dpp << " view_deg_per_px=" << dpp
                          << " estimated_asset_bytes=" << estimated_bytes << '\n';
            }
        }
        while (auto done = executor_.poll()) {
            const auto& id = done->id;
            const auto phase = residency_.phase(id);
            if (!done->resource || phase != ResidencyPhase::loading) {
                std::cerr << (phase == ResidencyPhase::releasing
                                  ? "EarthForge imagery preparation cancelled: "
                                  : "EarthForge imagery preparation failed: ")
                          << id << '\n';
                done->resource.reset();
                residency_.retired(id);
                continue;
            }
            auto prepared = std::static_pointer_cast<PreparedImagery>(done->resource);
            const auto& asset = catalog_.at(id);
            // The stream owns the map's top layer range. Preserve coarse-to-fine
            // compositing regardless of worker completion order.
            unsigned finer = 0;
            for (const auto& [key, image] : prepared_) {
                if (!retiring_.contains(key) &&
                    catalog_.at(key).degrees_per_pixel < asset.degrees_per_pixel)
                    ++finer;
            }
            if (!layers_.attach(id, prepared, asset.attribution, finer)) {
                std::cerr << "EarthForge imagery attachment failed: " << id << '\n';
                prepared.reset();
                done->resource.reset();
                residency_.retired(id);
                continue;
            }
            prepared_.emplace(id, std::move(prepared));
            residency_.loaded(id);
            std::cerr << "EarthForge resident imagery: " << id
                      << " estimated_bytes=" << residency_.used_bytes() << '\n';
        }
        loading_ = false;
        covered_ = false;
        for (const auto* asset : catalog_.select(DatasetKind::imagery, request))
            loading_ |= residency_.phase(asset->id) != ResidencyPhase::resident;
        std::set<std::string> credits;
        attribution_.clear();
        for (const auto& [key, image] : prepared_) {
            if (retiring_.contains(key))
                continue;
            const auto& asset = catalog_.at(key);
            const auto& b = *asset.coverage;
            covered_ |= b.west <= lon && lon <= b.east && b.south <= lat && lat <= b.north;
            if (credits.insert(asset.attribution).second) {
                if (!attribution_.empty())
                    attribution_ += " | ";
                attribution_ += asset.attribution;
            }
        }
    }

    /** @brief Inspect catalog availability. @return True if imagery is cataloged. */
    bool available() const { return catalog_.preferred(DatasetKind::imagery) != nullptr; }
    /** @brief Inspect detail layer visibility. @return Requested visibility. */
    bool enabled() const { return layers_.visible(); }
    /// Toggle detail imagery visibility without changing the base layer.
    void toggle() { layers_.set_visible(!enabled()); }
    /** @brief Inspect imagery presentation. @return Visibility and loading status text. */
    std::string status() const {
        if (!enabled())
            return "off";
        if (loading_)
            return covered_ ? "visible + loading" : "loading";
        return covered_ ? "visible" : "unavailable here";
    }

    /** @brief Inspect current imagery attribution.
     * @return Combined base and detail source credits.
     */
    std::string attribution() const {
        if (base_credit_.empty())
            return attribution_;
        return attribution_.empty() ? base_credit_ : base_credit_ + " | " + attribution_;
    }

  private:
    bool loading_ = false;
    Catalog catalog_;
    Residency residency_;
    ResidencyCoordinator coordinator_;
    std::map<std::string, std::shared_ptr<PreparedImagery>> prepared_;
    std::map<std::string, osg::observer_ptr<osgEarth::GDALImageLayer>> retiring_;
    std::string base_credit_;
    ImageryLayers base_;
    ImageryLayers layers_;
    ResourceExecutor executor_;
    std::string attribution_;
    bool covered_ = false;
    std::chrono::steady_clock::time_point next_{};
};
} // namespace earthforge::detail

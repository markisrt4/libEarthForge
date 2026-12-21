#pragma once
#include "imagery_layers.hpp"
#include "imagery_prepare.hpp"
#include "earthforge/datasets/residency_coordinator.hpp"
#include "earthforge/interfaces/camera_types.hpp"
#include "earthforge/interfaces/renderer_types.hpp"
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
        : catalog_(std::move(catalog)), residency_(budget), base_(map), layers_(map),
          executor_(prepare_imagery, 1) {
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
        const double dy = (half_width * s + half_height * c / tilt) *
                          std::cos(pose.center.latitude_rad);
        // A non-wrapping catalog cannot represent a split antimeridian view.
        // Use a conservative full-longitude extent rather than dropping one side.
        const bool wraps = lon - dx < -180 || lon + dx > 180;
        const AssetSelection request{
            {wraps ? -180.0 : lon - dx, std::max(-90.0, lat - dy),
             wraps ? 180.0 : lon + dx, std::min(90.0, lat + dy)},
            dpp, residency_.budget_bytes(), 1};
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
            const auto& v = request.visible;
            const bool covered = v.west >= bounds.west && v.east <= bounds.east &&
                                 v.south >= bounds.south && v.north <= bounds.north;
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
            else {
                loading_ = true;
                std::cerr << "EarthForge imagery requested: " << id << '\n';
            }
        }
        if (auto done = executor_.poll()) {
            loading_ = false;
            const auto& id = done->id;
            if (!done->resource || residency_.phase(id) != ResidencyPhase::loading) {
                std::cerr << "EarthForge imagery preparation failed or cancelled: " << id << '\n';
                done->resource.reset();
                residency_.retired(id);
                return;
            }
            auto prepared = std::static_pointer_cast<PreparedImagery>(done->resource);
            const auto& asset = catalog_.at(id);
            if (!layers_.attach(id, prepared, asset.attribution)) {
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

    bool available() const { return catalog_.preferred(DatasetKind::imagery) != nullptr; }
    bool enabled() const { return layers_.visible(); }
    void toggle() { layers_.set_visible(!enabled()); }
    std::string status() const {
        if (!enabled())
            return "off";
        if (layers_.attached())
            return "visible";
        return loading_ ? "loading" : "unavailable here";
    }

    /** @brief Current imagery attribution. */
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
    std::string candidate_;
    std::chrono::steady_clock::time_point candidate_since_{};
    std::chrono::steady_clock::time_point next_{};
};
} // namespace earthforge::detail

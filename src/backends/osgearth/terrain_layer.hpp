#pragma once
#include "earthforge/datasets/terrain_pack.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <iostream>
#include <mutex>
#include <limits>
#include <numbers>
#include <osg/Shape>
#include <osgEarth/ElevationLayer>
#include <osgEarth/GeoCommon>
#include <osgEarth/Profile>
#include <osgEarth/Progress>
#include <osgEarth/TileKey>
#include <utility>

namespace earthforge::detail {
/** @brief Native geographic elevation adapter for an owned terrain pack.
 * Configure before opening; serialize reads to protect the provider cache.
 */
class TerrainLayer final : public osgEarth::ElevationLayer {
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winconsistent-missing-override"
#endif
    META_LayerNoOptions(earthforge, TerrainLayer, osgEarth::ElevationLayer, earthforge_terrain);
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

  public:
    /** @brief Assign an immutable source before opening the layer.
     * @param provider Owned geographic terrain provider.
     * @param exaggeration Initial visual multiplier in the range [1, 10].
     */
    void set_source(std::unique_ptr<TerrainPackProviderIf> provider, double exaggeration = 1.0) {
        if (isOpen())
            throw std::logic_error("Cannot replace an open terrain source");
        if (!std::isfinite(exaggeration) || exaggeration < 1 || exaggeration > 10)
            throw std::invalid_argument("Invalid terrain exaggeration");
        setTileSize(33);
        exaggeration_ = exaggeration;
        source_ = std::move(provider);
    }

    /// Stop provider work before releasing the scene. Queued tile jobs retain
    /// the layer and observe the same token when they acquire the lock.
    void cancel() {
        stop_.request_stop();
        std::lock_guard drain(mutex_);
    }
    /** @brief Inspect terrain exaggeration. @return Current visual multiplier. */
    double scale() const { return exaggeration_.load(); }
    /** @brief Change exaggeration and invalidate existing terrain presentation.
     * @param value Finite visual multiplier in the range [1, 10].
     */
    void set_scale(double value) {
        if (!std::isfinite(value) || value < 1 || value > 10)
            throw std::invalid_argument("Invalid terrain exaggeration");
        if (value == scale())
            return;
        ready_ = false;
        exaggeration_ = value;
        ++scale_revision_;
        dirty();
    }
    /** @brief Inspect terrain presentation. @return Static visibility or loading status text. */
    const char* status() const {
        if (!getVisible())
            return "off";
        if (ready_)
            return "enabled";
        return busy_ ? "loading" : "unavailable";
    }

    /** @brief Query cached source elevation without waiting for pager ownership.
     * @param point Geographic query location.
     * @param level Requested detail level.
     * @return Unscaled cached height in metres, or empty if unavailable or busy.
     */
    std::optional<double> height_at(GeographicPoint point, unsigned level) const {
        std::unique_lock lock(mutex_, std::try_to_lock);
        if (!lock || !source_)
            return {};
        try {
            return source_->cached_height(point, level);
        } catch (const std::exception&) {
            return {};
        }
    }

  protected:
    ~TerrainLayer() override {
        std::cerr << "EarthForge terrain paging requests=" << requests_.load()
                  << " valid=" << valid_.load() << " unavailable=" << unavailable_.load()
                  << " cancelled=" << cancelled_.load() << " errors=" << errors_.load() << '\n';
    }
    /** @brief Open the elevation layer and publish geographic coverage.
     * @return Native layer opening status.
     */
    osgEarth::Status openImplementation() override {
        auto status = osgEarth::ElevationLayer::openImplementation();
        if (status.isError())
            return status;
        setProfile(osgEarth::Profile::create(osgEarth::Profile::GLOBAL_GEODETIC));
        osgEarth::DataExtentList extents;
        if (source_) {
            constexpr double degrees = 180 / std::numbers::pi;
            for (const auto& area : terrain_pack_coverage(*source_)) {
                const auto [west, south] = area.southwest;
                const auto [east, north] = area.northeast;
                extents.emplace_back(osgEarth::GeoExtent(getProfile()->getSRS(), west * degrees,
                                                         south * degrees, east * degrees,
                                                         north * degrees));
            }
        }
        setDataExtents(extents);
        return status;
    }

    /** @brief Sample and convert a terrain grid for the native pager.
     * @param key Requested geographic tile.
     * @param progress Optional native cancellation callback.
     * @return Exaggerated height field, or invalid on failure or cancellation.
     */
    osgEarth::GeoHeightField
    createHeightFieldImplementation(const osgEarth::TileKey& key,
                                    osgEarth::ProgressCallback* progress) const override {
        ++requests_;
        try {
            std::lock_guard lock(mutex_);
            if (stop_.stop_requested() || (progress && progress->isCanceled())) {
                ++cancelled_;
                return osgEarth::GeoHeightField::INVALID;
            }
            if (!source_) {
                ++unavailable_;
                return osgEarth::GeoHeightField::INVALID;
            }
            struct Loading {
                std::atomic<bool>& flag;
                ~Loading() { flag = false; }
            } loading{busy_};
            busy_ = true;
            const auto revision = scale_revision_.load();
            const double multiplier = scale();
            const auto bounds = key.getExtent();
            constexpr double rad = std::numbers::pi / 180;
            auto tile = source_->load_partial_extent({{bounds.xMin() * rad, bounds.yMin() * rad},
                                              {bounds.xMax() * rad, bounds.yMax() * rad}},
                                             key.getLOD(), stop_.get_token());
            if (stop_.stop_requested() || (progress && progress->isCanceled())) {
                ++cancelled_;
                return osgEarth::GeoHeightField::INVALID;
            }
            if (!tile) {
                ++unavailable_;
                return osgEarth::GeoHeightField::INVALID;
            }
            const auto& grid = tile->content.grid;
            const auto& valid = tile->content.valid;
            if (grid.columns != 33 || grid.rows != 33 || grid.elevations_m.size() != 1089 ||
                valid.size() != 1089)
                throw std::runtime_error("Invalid partial terrain grid");
            const auto count = std::count(valid.begin(), valid.end(), true);
            if (!count) {
                ++unavailable_;
                return osgEarth::GeoHeightField::INVALID;
            }
            osg::ref_ptr<osg::HeightField> field = new osg::HeightField;
            field->allocate(grid.columns, grid.rows);
            field->setOrigin(osg::Vec3(bounds.xMin(), bounds.yMin(), 0));
            field->setXInterval((bounds.xMax() - bounds.xMin()) / (grid.columns - 1));
            field->setYInterval((bounds.yMax() - bounds.yMin()) / (grid.rows - 1));
            for (unsigned row = 0; row < grid.rows; ++row)
                for (unsigned col = 0; col < grid.columns; ++col)
                {
                    const auto index = row * grid.columns + col;
                    field->setHeight(col, grid.rows - 1 - row,
                                     valid[index] ? static_cast<float>(grid.elevations_m[index] * multiplier)
                                                  : NO_DATA_VALUE);
                }
            if (revision != scale_revision_.load() || multiplier != scale() ||
                stop_.stop_requested() ||
                (progress && progress->isCanceled())) {
                ++cancelled_;
                return osgEarth::GeoHeightField::INVALID;
            }
            osgEarth::GeoHeightField result(field.get(), bounds);
            if (result.valid()) {
                ready_ = true;
                if (++valid_ == 1) {
                    double low = std::numeric_limits<double>::infinity();
                    double high = -low;
                    for (std::size_t i = 0; i < valid.size(); ++i) {
                        if (valid[i]) {
                            low = std::min(low, grid.elevations_m[i]);
                            high = std::max(high, grid.elevations_m[i]);
                        }
                    }
                    std::cerr << "EarthForge first valid terrain lod=" << key.getLOD()
                              << " samples=" << count << "/1089"
                              << " min_m=" << low << " max_m=" << high << '\n';
                }
            } else {
                ++unavailable_;
            }
            return result;
        } catch (const std::exception& error) {
            ++errors_;
            if (!reported_error_.exchange(true))
                std::cerr << "EarthForge terrain paging error: " << error.what() << '\n';
            return osgEarth::GeoHeightField::INVALID;
        }
    }

  private:
    mutable std::mutex mutex_;
    mutable std::atomic<unsigned> requests_{0}, valid_{0}, unavailable_{0}, cancelled_{0},
        errors_{0};
    mutable std::atomic<bool> busy_{false}, ready_{false};
    mutable std::atomic<bool> reported_error_{false};
    std::stop_source stop_;
    std::atomic<double> exaggeration_{1.0};
    std::atomic<unsigned> scale_revision_{0};
    std::unique_ptr<TerrainPackProviderIf> source_;
};
} // namespace earthforge::detail

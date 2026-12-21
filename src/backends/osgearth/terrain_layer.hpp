#pragma once
#include "earthforge/datasets/terrain_pack.hpp"
#include <osg/Shape>
#include <osgEarth/ElevationLayer>
#include <osgEarth/Profile>
#include <osgEarth/Progress>
#include <mutex>
#include <iostream>
#include <atomic>
#include <osgEarth/TileKey>
#include <numbers>
#include <utility>

namespace earthforge::detail {
/** @brief Native geographic elevation adapter for an owned terrain pack.
 * Configure before opening; serialize reads to protect the provider cache.
 */
class TerrainLayer final : public osgEarth::ElevationLayer {
    META_LayerNoOptions(earthforge, TerrainLayer, osgEarth::ElevationLayer, earthforge_terrain);

  public:
    /** @brief Assign an immutable source before opening the layer.
     * @param provider Owned geographic terrain provider.
     */
    void set_source(std::unique_ptr<TerrainPackProviderIf> provider) {
        if (isOpen())
            throw std::logic_error("Cannot replace an open terrain source");
        source_ = std::move(provider);
    }

  protected:
    osgEarth::Status openImplementation() override {
        auto status = osgEarth::ElevationLayer::openImplementation();
        if (status.isError())
            return status;
        setProfile(osgEarth::Profile::create(osgEarth::Profile::GLOBAL_GEODETIC));
        return status;
    }

    osgEarth::GeoHeightField createHeightFieldImplementation(
        const osgEarth::TileKey& key, osgEarth::ProgressCallback* progress) const override {
        try {
        std::lock_guard lock(mutex_);
        if (!source_ || (progress && progress->isCanceled()))
            return osgEarth::GeoHeightField::INVALID;
        const auto bounds = key.getExtent();
        constexpr double rad = std::numbers::pi / 180;
        auto tile = source_->load_extent(
            {{bounds.xMin() * rad, bounds.yMin() * rad},
             {bounds.xMax() * rad, bounds.yMax() * rad}}, key.getLOD());
        if (!tile || (progress && progress->isCanceled()))
            return osgEarth::GeoHeightField::INVALID;
        const auto& grid = tile->content;
        osg::ref_ptr<osg::HeightField> field = new osg::HeightField;
        field->allocate(grid.columns, grid.rows);
        for (unsigned row = 0; row < grid.rows; ++row)
            for (unsigned col = 0; col < grid.columns; ++col)
                field->setHeight(col, grid.rows - 1 - row,
                                 static_cast<float>(grid.elevations_m[row * grid.columns + col]));
        return osgEarth::GeoHeightField(field.get(), bounds);
        } catch (const std::exception& error) {
            if (!reported_error_.exchange(true))
                std::cerr << "EarthForge terrain paging error: " << error.what() << '\n';
            return osgEarth::GeoHeightField::INVALID;
        }
    }

  private:
    mutable std::mutex mutex_;
    mutable std::atomic<bool> reported_error_{false};
    std::unique_ptr<TerrainPackProviderIf> source_;
};
} // namespace earthforge::detail

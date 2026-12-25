#pragma once
#include "imagery_prepare.hpp"
#include <algorithm>
#include <map>
#include <osg/observer_ptr>
#include <osg/ref_ptr>
#include <osgEarth/GDAL>
#include <osgEarth/ContourMap>
#include <osgEarth/Map>
#include <string>

namespace earthforge::detail {
/** @brief Own dynamically attached, georeferenced imagery layers on the render thread.
 * Input URLs must reference prepared georeferenced rasters or VRTs.
 * The map must outlive this adapter. Removal detaches map ownership but does
 * not prove that asynchronous pager or graphics caches have released memory.
 */
class ImageryLayers {
  public:
    /** @brief Bind the adapter to an existing map.
     * @param map Map retained for the adapter lifetime.
     */
    explicit ImageryLayers(osgEarth::Map& map) : map_(&map) {}
    ImageryLayers(const ImageryLayers&) = delete;
    ImageryLayers& operator=(const ImageryLayers&) = delete;

    /** @brief Detach all managed layers before releasing the map. */
    ~ImageryLayers() {
        for (const auto& entry : layers_)
            map_->removeLayer(entry.second.get());
    }

    /** @brief Set visibility of all managed layers and future attachments.
     * @param visible Requested visibility.
     */
    void set_visible(bool visible) {
        visible_ = visible;
        for (auto& entry : layers_)
            entry.second->setVisible(visible);
    }
    /** @brief Inspect requested visibility. @return Current visibility flag. */
    bool visible() const { return visible_; }
    /** @brief Inspect layer ownership. @return True if any layer is attached. */
    bool attached() const { return !layers_.empty(); }

    /** @brief Attach a prepared imagery source.
     * @param id Stable resource identity.
     * @param image Prepared VRT retained through native layer destruction.
     * @param name Display name including attribution.
     * @param finer Number of attached detail layers to keep above this source.
     * @return True if a new layer was attached.
     */
    bool attach(const std::string& id, const std::shared_ptr<PreparedImagery>& image,
                const std::string& name, unsigned finer = 0) {
        if (id.empty() || !image || image->vrt.empty() || layers_.contains(id))
            return false;
        osg::ref_ptr<osgEarth::GDALImageLayer> layer = new osgEarth::GDALImageLayer;
        layer->setName(name);
        // A native tile job may still own the detached layer at viewer exit.
        layer->setUserData(new Lease(image));
        layer->setURL(osgEarth::URI(image->vrt.string()));
        // Monolithic offline rasters can otherwise be decoded by each pager thread.
        // Share one serialized GDAL driver per layer instead.
        layer->setSingleThreaded(true);
        if (layer->open().isError())
            return false;
        layer->setVisible(visible_);
        layers_.emplace(id, layer);
        unsigned end = map_->getNumLayers();
        for (unsigned i = 0; i < end; ++i) {
            if (dynamic_cast<osgEarth::ContourMapLayer*>(map_->getLayerAt(i))) {
                end = i;
                break;
            }
        }
        map_->insertLayer(layer.get(), end - std::min(end, finer));
        return true;
    }

    /** @brief Detach a layer and drop adapter ownership.
     * @param id Resource identity.
     * @return Weak observer of detached layer, not a memory retirement acknowledgement.
     */
    osg::observer_ptr<osgEarth::GDALImageLayer> detach(const std::string& id) {
        const auto it = layers_.find(id);
        if (it == layers_.end())
            return {};
        osg::observer_ptr<osgEarth::GDALImageLayer> observer(it->second.get());
        map_->removeLayer(it->second.get());
        layers_.erase(it);
        return observer;
    }

  private:
    /// Retain prepared imagery until the native layer releases its user data.
    struct Lease final : osg::Referenced {
        explicit Lease(std::shared_ptr<PreparedImagery> value) : image(std::move(value)) {}
        std::shared_ptr<PreparedImagery> image;
    };
    bool visible_ = true;
    osg::ref_ptr<osgEarth::Map> map_;
    std::map<std::string, osg::ref_ptr<osgEarth::GDALImageLayer>> layers_;
};
} // namespace earthforge::detail

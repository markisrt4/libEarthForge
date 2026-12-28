#pragma once
#include "../../datasets/mvt.hpp"
#include "../../layers/road_paint.hpp"
#include "road_archive.hpp"
#include "road_stats.hpp"
#include "road_presentation.hpp"
#include <iostream>
#include <numbers>
#include <osgEarth/AltitudeSymbol>
#include <osgEarth/DrapeableNode>
#include <osgEarth/FeatureCursor>
#include <osgEarth/LineSymbol>
#include <osgEarth/MVT>
#include <osgEarth/Query>
#include <osgEarth/SimplePager>
#include <osgEarth/StyleSheet>
#include <osgEarth/TiledFeatureModelLayer>

namespace earthforge::detail {
#ifdef OSGEARTH_HAVE_MVT
// Keep each feature intact. A collection is eligible only when all leaves match.
struct GeometrySummary {
    osgEarth::Geometry::Type type;
    unsigned parts;
};

inline GeometrySummary geometry_summary(const osgEarth::Geometry& geometry) {
    using G = osgEarth::Geometry;
    if (auto* multi = dynamic_cast<const osgEarth::MultiGeometry*>(&geometry)) {
        GeometrySummary result{G::TYPE_UNKNOWN, 0};
        for (const auto& part : multi->getComponents()) {
            if (!part)
                return {G::TYPE_UNKNOWN, 0};
            const auto child = geometry_summary(*part);
            if (!child.parts)
                return {G::TYPE_UNKNOWN, 0};
            result.type = result.parts && result.type != child.type ? G::TYPE_MULTI : child.type;
            result.parts += child.parts;
        }
        return result;
    }
    return {geometry.getType(), geometry.isValid() ? 1u : 0u};
}

inline bool road_geometry(const osgEarth::Geometry& geometry) {
    const auto shape = geometry_summary(geometry);
    return shape.parts && shape.type == osgEarth::Geometry::TYPE_LINESTRING;
}

inline std::string road_style(const osgEarth::Feature& line, unsigned level, bool major = false) {
    GeographicFeature tags;
    for (const auto* name : {"class", "brunnel", "bridge", "tunnel"})
        tags.attributes.emplace(name, line.getString(name));
    if (!mvt::classify(tags, "transportation", false) || level < tags.minimum_zoom)
        return {};
    const auto& road = std::get<RoadFeature>(tags.data);
    if (major && road.classification != MapFeature::freeway &&
        road.classification != MapFeature::primary && road.classification != MapFeature::secondary)
        return {};
    if (road.bridge || road.tunnel || line.getBool("bridge") || line.getBool("tunnel"))
        return {};
    return road_key(road.classification, level);
}

// Only annotate native cursor results. SQLite, decompression and geometry stay in osgEarth.
class RoadSource final : public osgEarth::MVTFeatureSource {
  public:
    RoadSource(const Options& options, bool major, std::shared_ptr<RoadStats> stats)
        : MVTFeatureSource(options), major_(major), stats_(std::move(stats)) {}

    osgEarth::FeatureCursor* createFeatureCursorImplementation(
        const osgEarth::Query& query, osgEarth::ProgressCallback* progress) const override {
        if (!query.tileKey().isSet() || (progress && progress->isCanceled()))
            return nullptr;
        const auto& key = *query.tileKey();
        const auto& extent = getFeatureProfile()->getExtent();
        if (key.getLOD() < static_cast<unsigned>(getFeatureProfile()->getFirstLevel()) ||
            !extent.intersects(key.getExtent()))
            return nullptr;
        if (stats_)
            ++stats_->reads;
        osg::ref_ptr<osgEarth::FeatureCursor> input =
            MVTFeatureSource::createFeatureCursorImplementation(query, progress);
        osgEarth::FeatureList lines;
        std::uint64_t decoded = 0, vertices = 0;
        while (input.valid() && input->hasMore()) {
            if (progress && progress->isCanceled())
                return nullptr;
            auto* line = input->nextFeature();
            ++decoded;
            if (!line || !line->getGeometry() || !road_geometry(*line->getGeometry()))
                continue;
            const auto style = road_style(*line, key.getLOD(), major_);
            if (style.empty())
                continue;
            if (!extent.contains(line->getGeometry()->getBounds())) {
#ifdef OSGEARTH_HAVE_GEOS
                osg::ref_ptr<osgEarth::Geometry> clipped = line->getGeometry()->crop(extent.bounds());
                if (!clipped || !road_geometry(*clipped))
                    continue;
                line->setGeometry(clipped.get());
#else
                // Without a native clipper never expose geometry past declared coverage.
                continue;
#endif
            }
            line->set("ef_road_style", style);
            if (stats_)
                vertices += line->getGeometry()->getTotalPointCount();
            lines.push_back(line);
        }
        if (stats_) {
            stats_->decoded += decoded;
            stats_->selected += lines.size();
            stats_->vertices += vertices;
        }
        return lines.empty() ? nullptr : new osgEarth::FeatureListCursor(std::move(lines));
    }

  private:
    bool major_;
    std::shared_ptr<RoadStats> stats_;
};

// The globe camera maps a tile at its own zoom to 512 logical pixels.
// SimplePager compares projected bounding sphere diameter (not tile width).
inline constexpr float road_refine_px = 1024.0f;

inline void restrict_road_page(const osgEarth::GeoExtent& coverage,
                               const osgEarth::TileKey& key, osgEarth::Util::PagedNode2& node) {
    // A missing payload does not stop SimplePager from subdividing sparse data.
    // Only prune whole branches that cannot have any covered descendants.
    if (!coverage.intersects(key.getExtent()))
        node.setNodeMask(0u);
}

inline osg::ref_ptr<osgEarth::DrapeableNode> draped_tile(osg::Node& payload) {
    osg::ref_ptr<osgEarth::DrapeableNode> drape = new osgEarth::DrapeableNode;
    drape->addChild(&payload);
    // DrapeableNode disables culling by default, which also disables OSG
    // ancestor culling. Road geometry has a world bound in this tile.
    drape->setCullingActive(true);
    return drape;
}

// The pinned tiled compiler creates plain StyleGroups. Apply osgEarth's drape
// traversal to each completed payload, leaving tile creation and paging upstream.
class DrapedRoadLayer final : public osgEarth::TiledFeatureModelLayer {
  public:
    DrapedRoadLayer(const Options& options, std::shared_ptr<RoadStats> stats, bool batch,
                    RoadView* view)
        : TiledFeatureModelLayer(options), stats_(std::move(stats)), batch_(batch), view_(view) {}

  protected:
    void create() override {
        TiledFeatureModelLayer::create();
        // The native layer builds the root synchronously. Configure descendants
        // before the first cull, keeping the pager's own loader and lifecycle.
        const auto coverage = getExtent();
        for (unsigned i = 0; i < _root->getNumChildren(); ++i) {
            auto* pager = dynamic_cast<osgEarth::Util::SimplePager*>(_root->getChild(i));
            if (pager)
                pager->setConfigurePagedNodeFunction(
                    [coverage](const osgEarth::TileKey& key, osgEarth::Util::PagedNode2* node) {
                        restrict_road_page(coverage, key, *node);
                    });
        }
    }

    osg::ref_ptr<osg::Node> createTileImplementation(
        const osgEarth::TileKey& key, osgEarth::ProgressCallback* progress) const override {
        if (!getExtent().intersects(key.getExtent()))
            return {};
        RoadStats::Clock::time_point start;
        if (stats_) {
            stats_->begin(key.getLOD());
            start = RoadStats::Clock::now();
        }
        auto payload = TiledFeatureModelLayer::createTileImplementation(key, progress);
        RoadBatchCounts counts;
        if (payload && (batch_ || stats_) &&
            !road_batch::process(*payload, batch_, counts, progress))
            payload = nullptr;
        if (stats_) {
            const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                RoadStats::Clock::now() - start).count();
            stats_->elapsed_us += us;
            auto peak = stats_->max_us.load();
            while (peak < static_cast<std::uint64_t>(us) && !stats_->max_us.compare_exchange_weak(peak, us)) {}
            --stats_->active;
            if (progress && progress->isCanceled())
                ++stats_->cancelled;
            else if (payload)
                ++stats_->built;
            else
                ++stats_->empty;
        }
        if (!payload)
            return {};
        present_roads(*payload);
        // Capture the drape view before any tile-local transforms.
        osg::ref_ptr<osg::Group> world = new osg::Group;
        world->addChild(payload.get());
        auto* capture = new RoadDrapeView(view_.get());
        world->setCullCallback(capture);
        world->getOrCreateStateSet()->addUniform(capture->pixels.get());
        auto drape = draped_tile(*world);
        if (stats_)
            drape->setUserData(new RoadPayloadStats(stats_, key.getLOD(), *payload, counts));
        return drape.get();
    }

  private:
    std::shared_ptr<RoadStats> stats_;
    const bool batch_;
    osg::ref_ptr<RoadView> view_;
};

inline void regional_profile(osgEarth::MVTFeatureSource& source, const MapPack& pack) {
    const auto bounds = road_bounds(pack);
    if (!bounds || bounds->first.longitude_rad >= bounds->second.longitude_rad ||
        bounds->first.latitude_rad >= bounds->second.latitude_rad || pack.regional_credit.empty())
        throw std::runtime_error("Native roads require regional bounds and attribution");
    source.setURL(osgEarth::URI(pack.regional.string()));
    if (source.open().isError() || !source.getFeatureProfile())
        throw std::runtime_error("Cannot open regional MVT source");
    osg::ref_ptr<osgEarth::FeatureProfile> fp = new osgEarth::FeatureProfile(*source.getFeatureProfile());
    const auto* grid = fp->getTilingProfile();
    if (!grid || !grid->isEquivalentTo(osgEarth::Profile::create(osgEarth::Profile::SPHERICAL_MERCATOR)) ||
        fp->getFirstLevel() < 0 || fp->getMaxLevel() < fp->getFirstLevel() || fp->getMaxLevel() > 30)
        throw std::runtime_error("Unsupported regional tile profile");
    constexpr double deg = 180.0 / std::numbers::pi;
    const osgEarth::GeoExtent region(grid->getSRS()->getGeographicSRS(),
        bounds->first.longitude_rad * deg, bounds->first.latitude_rad * deg,
        bounds->second.longitude_rad * deg, bounds->second.latitude_rad * deg);
    fp->setExtent(region.transform(grid->getSRS()));
    if (!fp->getExtent().isValid())
        throw std::runtime_error("Invalid regional Mercator coverage");
    source.setFeatureProfile(fp.get());
    std::cerr << "Native transportation min_zoom=" << fp->getFirstLevel()
              << " max_zoom=" << fp->getMaxLevel() << '\n';
}

inline osg::ref_ptr<osgEarth::StyleSheet> road_styles(int maximum) {
    using namespace osgEarth;
    osg::ref_ptr<StyleSheet> sheet = new StyleSheet;
    for (int z = 2; z <= maximum; ++z) {
        for (auto kind : road_order) {
            const auto paint = road_paint(kind, z, nullptr);
            const auto rgb = paint.rgb;
            Style style(road_key(kind, z));
            auto* line = style.getOrCreate<LineSymbol>();
            line->stroke()->color() = Color(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f,
                                            (rgb & 255) / 255.f, static_cast<float>(paint.opacity));
            line->stroke()->width() = Expression<Distance>(Distance(paint.width_px, Units::PIXELS));
            auto* altitude = style.getOrCreate<AltitudeSymbol>();
            altitude->clamping() = AltitudeSymbol::CLAMP_TO_TERRAIN;
            altitude->technique() = AltitudeSymbol::TECHNIQUE_DRAPE;
            sheet->addStyle(style);
        }
    }
    sheet->addSelector(StyleSelector("roads", StringExpression(std::string("[ef_road_style]"))));
    return sheet;
}
#endif

// Keep the original mask across hide/show. VisibleLayer alone still traverses
// into an empty render bin, letting PagedNode2 submit loads and touch pages.
inline void road_visibility(osgEarth::VisibleLayer& layer, bool visible, osg::Node::NodeMask mask) {
    layer.setVisible(visible);
    layer.getNode()->setNodeMask(visible ? mask : 0u);
}

inline osg::ref_ptr<osgEarth::TiledFeatureModelLayer> road_layer(
    const MapPack& pack, bool major = false, std::shared_ptr<RoadStats> stats = {},
    bool batch = true, osg::ref_ptr<RoadView> view = new RoadView) {
#ifdef OSGEARTH_HAVE_MVT
    osgEarth::MVTFeatureSource::Options options;
    options.layers().push_back("transportation");
    osg::ref_ptr<RoadSource> source = new RoadSource(options, major, stats);
    regional_profile(*source, pack);
    auto styles = road_styles(source->getFeatureProfile()->getMaxLevel());
    osgEarth::TiledFeatureModelLayer::Options model;
#ifdef OSGEARTH_HAVE_GEOS
    model.cropFeaturesToTile() = true;
#else
    std::cerr << "Native roads using centroid tile selection (SDK lacks GEOS)\n";
#endif
    osg::ref_ptr<osgEarth::TiledFeatureModelLayer> layer =
        new DrapedRoadLayer(model, stats, batch, view.get());
    layer->setName("Regional roads");
    layer->setAdditive(false);
    layer->setLODMethod(osgEarth::LODMethod::SCREEN_SPACE);
    layer->setMinPixels(road_refine_px);
    layer->setFeatureSource(source.get());
    layer->setStyleSheet(styles.get());
    layer->setEnableLighting(false);
    layer->setAlphaBlending(true);
    if (layer->open().isError())
        throw std::runtime_error("Cannot open native road model");
    auto* root = layer->getNode();
    root->addCullCallback(view.get());
    root->getOrCreateStateSet()->addUniform(view->widths.get());
    install_road_projection(root->getOrCreateStateSet());
    return layer;
#else
    throw std::runtime_error("Native roads require osgEarth MVT support");
#endif
}
} // namespace earthforge::detail

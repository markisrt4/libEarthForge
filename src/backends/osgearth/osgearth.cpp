#include "../globe.hpp"
#include "asset_view.hpp"
#ifdef EARTHFORGE_VECTOR_PACK
#include "road_layer.hpp"
#endif
#include "earthforge/datasets/imagery_catalog.hpp"
#include "earthforge/datasets/residency_coordinator.hpp"
#include "imagery_layers.hpp"
#include "imagery_prepare.hpp"
#include "imagery_stream.hpp"
#include "terrain_layer.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
#include <osg/PolygonMode>
#include <osgDB/ReadFile>
#include <osgEarth/CachePolicy>
#include <osgEarth/Common>
#include <osgEarth/ContourMap>
#include <osgEarth/GLUtils>
#include <osgEarth/GeoData>
#include <osgEarth/Map>
#include <osgEarth/MapNode>
#include <osgEarth/Terrain>
#include <osgEarth/TerrainEngineNode>
#include <osgEarth/VirtualProgram>
#include <osgEarth/VisibleLayer>
#include <stdexcept>
#include <utility>

namespace earthforge {
namespace {
// Transparent elevation bands in source metres, mapped to the displayed height field.
void update_contours(osgEarth::ContourMapLayer& layer, double scale, unsigned interval) {
    osg::ref_ptr<osg::TransferFunction1D> ramp = new osg::TransferFunction1D;
    ramp->allocate(8192);
    const osg::Vec4 clear(0.0f, 0.0f, 0.0f, 0.0f);
    ramp->setColor(static_cast<float>(-1000 * scale), clear, false);
    for (int i = -1000 / static_cast<int>(interval) + 1;
         i < 9000 / static_cast<int>(interval); ++i) {
        if (i == 0)
            continue; // Avoid painting the flat ocean and missing-data fallback.
        const double height = i * static_cast<double>(interval);
        const double half = i % 5 == 0 ? 3.0 : 1.5;
        const osg::Vec4 ink(0.12f, 0.09f, 0.05f, i % 5 == 0 ? 0.9f : 0.65f);
        ramp->setColor(static_cast<float>((height - half) * scale), clear, false);
        ramp->setColor(static_cast<float>(height * scale), ink, false);
        ramp->setColor(static_cast<float>((height + half) * scale), clear, false);
    }
    ramp->setColor(static_cast<float>(9000 * scale), clear, false);
    ramp->updateImage();
    layer.setTransferFunction(ramp.get());
}

std::optional<double> intersect(osgEarth::MapNode& map, GeographicPoint point) {
    constexpr double degrees = 180 / std::numbers::pi;
    double hae = 0;
    const auto* terrain = map.getTerrain();
    if (terrain &&
        terrain->getHeight(osgEarth::SpatialReference::get("wgs84"), point.longitude_rad * degrees,
                           point.latitude_rad * degrees, nullptr, &hae) &&
        std::isfinite(hae))
        return hae;
    return {};
}

osg::Vec3d world(GeographicPoint point, double height_m) {
    constexpr double degrees = 180 / std::numbers::pi;
    const osgEarth::GeoPoint geo(osgEarth::SpatialReference::get("wgs84"),
                                 point.longitude_rad * degrees, point.latitude_rad * degrees,
                                 height_m);
    osg::Vec3d result;
    if (!geo.toWorld(result))
        throw std::runtime_error("osgEarth projection failed");
    return result;
}
} // namespace
std::unique_ptr<RendererIf> make_osgearth(CreditSink credit, bool embedded) {
    osgEarth::initialize();
    osgEarth::MapNode::Options options;
    osgEarth::TerrainOptions terrain;
    terrain.color() = osgEarth::Color(0.04f, 0.15f, 0.27f, 1.0f);
    options.terrain() = terrain;
    osg::ref_ptr<osgEarth::MapNode> map = new osgEarth::MapNode(options);
    if (!map->open())
        throw std::runtime_error("osgEarth map failed to open");
    return detail::globe(std::move(credit), map.get(), world, embedded, true);
}
std::unique_ptr<RendererIf> make_osgearth_scene(CreditSink credit, std::string scene_path,
                                                bool embedded) {
    osgEarth::initialize();
    auto root = osgDB::readRefNodeFile(scene_path);
    auto* map = root ? osgEarth::MapNode::findMapNode(root.get()) : nullptr;
    if (!map || !map->open())
        throw std::runtime_error("Unable to open osgEarth scene: " + scene_path);
    auto toggle = [map](unsigned index) {
        if (index >= map->getMap()->getNumLayers())
            return false;
        auto* layer = dynamic_cast<osgEarth::VisibleLayer*>(map->getMap()->getLayerAt(index));
        if (!layer)
            return false;
        layer->setVisible(!layer->getVisible());
        std::cerr << "EarthForge layer " << index + 1 << ": " << layer->getName()
                  << " visible=" << layer->getVisible() << '\n';
        return true;
    };
    for (unsigned i = 0; i < map->getMap()->getNumLayers(); ++i)
        std::cerr << "EarthForge layer " << i + 1 << ": " << map->getMap()->getLayerAt(i)->getName()
                  << '\n';
    auto layers = [map]() {
        std::vector<NativeLayerState> result;
        for (unsigned i = 0; i < map->getMap()->getNumLayers(); ++i) {
            auto* layer = map->getMap()->getLayerAt(i);
            if (!layer)
                continue;
            auto* visible = dynamic_cast<osgEarth::VisibleLayer*>(layer);
            result.push_back(
                {i, layer->getName(), visible && visible->getVisible(), visible != nullptr});
        }
        return result;
    };
    detail::TerrainHooks hooks;
    hooks.sample = [map](GeographicPoint point, unsigned) {
        return detail::Surface{intersect(*map, point), {}, 1};
    };
    return detail::globe(std::move(credit), root.get(), world, embedded, true, toggle, layers, {},
                         std::move(hooks));
}
std::unique_ptr<RendererIf> make_osgearth_assets(CreditSink credit, std::string root,
                                                 double latitude, double longitude, double zoom,
                                                 bool embedded, MemoryProfile profile,
                                                 bool enable_terrain, HeightConversion convert,
                                                 double exaggeration, bool relative_terrain) {
    return detail::asset_view(std::move(credit), std::move(root), latitude, longitude, zoom,
                              embedded, profile, enable_terrain, std::move(convert), exaggeration,
                              relative_terrain, nullptr);
}

std::unique_ptr<RendererIf> detail::asset_view(CreditSink credit, std::string root,
                                                 double latitude, double longitude, double zoom,
                                                 bool embedded, MemoryProfile profile,
                                                 bool enable_terrain, HeightConversion convert,
                                                 double exaggeration, bool relative_terrain,
                                                 const MapPack* pack) {
    if (!std::isfinite(exaggeration) || exaggeration < 1 || exaggeration > 10)
        throw std::invalid_argument("Terrain exaggeration must be between 1 and 10");
    if (!profile.imagery_bytes || !profile.terrain_workers || !profile.node_workers ||
        !profile.merges_per_frame)
        throw std::invalid_argument("Invalid memory profile");
    (void)latitude;
    (void)longitude;
    (void)zoom;
    osgEarth::initialize();
    osgEarth::MapNode::Options options;
    options.nodePagerConcurrency() = profile.node_workers;
    osgEarth::TerrainOptions terrain;
    terrain.color() = osgEarth::Color(0.04f, 0.15f, 0.27f, 1.0f);
    if (enable_terrain)
        terrain.tileSize() = 33;
    terrain.concurrency() = profile.terrain_workers;
    terrain.mergesPerFrame() = profile.merges_per_frame;
    options.terrain() = terrain;
    osg::ref_ptr<osgEarth::MapNode> map = new osgEarth::MapNode(options);
    std::string terrain_credit;
    osg::ref_ptr<detail::TerrainLayer> elevation;
    if (enable_terrain) {
        if (relative_terrain) {
            if (convert)
                throw std::invalid_argument(
                    "Relative terrain cannot combine with datum conversion");
            // Preserve source differences with a single zero reference. Never
            // subtract a different reference for each tile.
            convert = approximate_relief_height;
        }
        auto provider = discover_terrain(root, std::move(convert));
        terrain_credit = provider->source_attribution();
        if (relative_terrain && !terrain_credit.empty())
            terrain_credit += " | Approximate relief (unverified vertical datum)";
        if (!terrain_credit.empty()) {
            elevation = new detail::TerrainLayer;
            elevation->setName(relative_terrain ? "Approximate relief" : "Terrain elevation");
            elevation->setCachePolicy(osgEarth::CachePolicy::NO_CACHE);
            elevation->set_source(std::move(provider), exaggeration);
            if (elevation->open().isError())
                throw std::runtime_error("EarthForge elevation layer failed to open");
            map->getMap()->addLayer(elevation.get());
            std::cerr << (relative_terrain
                              ? "EarthForge approximate visual relief enabled exaggeration="
                              : "EarthForge strict ellipsoid terrain enabled exaggeration=")
                      << exaggeration << '\n';
        } else {
            std::cerr << "EarthForge no regional terrain packs discovered\n";
        }
    }
    // REX builds its root tiles synchronously during open.
    if (!map->open() || !map->getTerrainEngine() || !map->getTerrain())
        throw std::runtime_error("Asset map failed to open");
    std::cerr << "EarthForge pager terrain_workers=" << profile.terrain_workers
              << " node_workers=" << profile.node_workers
              << " merges_per_frame=" << profile.merges_per_frame << '\n';
    auto imagery = root.empty() && pack ? Catalog(pack->regional.parent_path(), {})
                                        : discover_imagery(root);
    auto stream = std::make_shared<detail::ImageryStream>(std::move(imagery), *map->getMap(),
                                                          profile.imagery_bytes);
    if (elevation) {
        // Shade the displaced surface before REX composites imagery (order 0.5).
        auto* surface = map->getTerrainEngine()->getSurfaceStateSet();
        osgEarth::VirtualProgram::getOrCreate(surface)->setFunction(
            "earthforge_relief", R"glsl(
                in vec3 vp_VertexView;
                void earthforge_relief(inout vec4 color) {
                    vec3 normal = normalize(cross(dFdx(vp_VertexView), dFdy(vp_VertexView)));
                    float light = max(dot(normal, normalize(vec3(-1.0, 1.0, 1.0))), 0.0);
                    color.rgb *= 0.45 + 1.5 * light;
                }
            )glsl",
            osgEarth::VirtualProgram::LOCATION_FRAGMENT_COLORING, 0.4f);
    }
    if (std::getenv("EARTHFORGE_WIREFRAME"))
        map->getOrCreateStateSet()->setAttributeAndModes(
            new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::LINE),
            osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE);

    osg::ref_ptr<osgEarth::ContourMapLayer> contours;
    if (elevation) {
        osgEarth::ContourMapLayer::Options contour_options;
        contour_options.vdatum() = std::string{};
        contours = new osgEarth::ContourMapLayer(contour_options);
        contours->setName("Topographic contours");
        // REX's non-bindless path uses GLSL 330. VirtualProgram extracts
        // varyings even from inactive GL4 branches of the stock contour shader.
        if (!osgEarth::GLUtils::useNVGL()) {
            auto* vp = osgEarth::VirtualProgram::getOrCreate(contours->getOrCreateStateSet());
            vp->removeShader("oe_contour_vertex");
            vp->removeShader("oe_contour_fragment");
            vp->setFunction("oe_contour_fragment", R"glsl(
                uniform sampler2D oe_contour_xfer;
                uniform float oe_contour_min;
                uniform float oe_contour_range;
                float oe_terrain_getElevation(in vec2 uv);
                in vec4 oe_layer_tilec;
                void oe_contour_fragment(inout vec4 color) {
                    float height = oe_terrain_getElevation(oe_layer_tilec.st);
                    float lookup = clamp((height - oe_contour_min) / oe_contour_range, 0.0, 1.0);
                    vec4 texel = texture(oe_contour_xfer, vec2(lookup, 0.5));
                    color = texel;
                }
            )glsl", osgEarth::VirtualProgram::LOCATION_FRAGMENT_COLORING);
        }
        update_contours(*contours, exaggeration, 50);
        contours->setVisible(false);
        map->getMap()->addLayer(contours.get());
    }
    osg::ref_ptr<osgEarth::VisibleLayer> roads;
    std::string road_credit;
    std::function<void(double)> update_roads;
    if (pack) {
#ifdef EARTHFORGE_VECTOR_PACK
        const auto* selection = std::getenv("EARTHFORGE_ROADS");
        const std::string_view mode = selection ? selection : "all";
        if (mode != "off" && mode != "major" && mode != "all")
            throw std::invalid_argument("EARTHFORGE_ROADS expects off, major or all");
        const auto* setting = std::getenv("EARTHFORGE_ROAD_BATCH");
        const bool batch = !setting || std::string_view(setting) != "0";
        std::cerr << "Native roads mode=" << mode << " batch=" << batch << '\n';
        if (mode != "off") {
            std::shared_ptr<detail::RoadStats> stats;
            const auto* trace = std::getenv("EARTHFORGE_ROAD_STATS");
            if (trace && std::string_view(trace) == "1")
                stats = std::make_shared<detail::RoadStats>();
            osg::ref_ptr<detail::RoadView> view = new detail::RoadView;
            roads = detail::road_layer(*pack, mode == "major", stats, batch, view);
            map->getMap()->addLayer(roads.get());
            if (roads->getStatus().isError())
                throw std::runtime_error("Failed to attach native roads");
            road_credit = pack->regional_credit;
            update_roads = [view, stats, roads](double zoom) {
                view->update(zoom);
                if (stats)
                    stats->report(roads->getVisible());
            };
        }
#else
        throw std::invalid_argument("Native roads require EARTHFORGE_ENABLE_VECTOR_PACK");
#endif
    }
    auto interval = std::make_shared<unsigned>(50);
    auto invalidate = [map, elevation] {
        if (auto* engine = map->getTerrainEngine())
            engine->invalidateRegion({elevation.get()}, osgEarth::GeoExtent::INVALID);
    };
    // Stable product IDs survive removal and replacement of individual GDAL layers.
    auto toggle = [stream, elevation, contours, interval, invalidate, roads,
                   road_mask = roads ? roads->getNode()->getNodeMask() : 0u](unsigned index) {
        if (index == 4 && roads) {
#ifdef EARTHFORGE_VECTOR_PACK
            detail::road_visibility(*roads, !roads->getVisible(), road_mask);
#else
            (void)road_mask;
#endif
            return true;
        }
        if (index == 2 && contours) {
            contours->setVisible(!contours->getVisible());
            return true;
        }
        if (index == 3 && contours) {
            *interval = *interval == 25 ? 50 : *interval == 50 ? 100 : *interval == 100 ? 250 : 25;
            update_contours(*contours, elevation->scale(), *interval);
            return true;
        }
        if (index == 1 && stream->available()) {
            stream->toggle();
            return true;
        }
        if (index != 0 || !elevation)
            return false;
        const bool visible = !elevation->getVisible();
        elevation->setVisible(visible);
        elevation->dirty();
        invalidate();
        return elevation->getVisible() == visible;
    };
    auto enumerate = [stream, elevation, contours, interval, relative_terrain, roads]() {
        std::vector<NativeLayerState> result;
        if (elevation) {
            const bool enabled = elevation->getVisible();
            result.push_back({0,
                              std::string(relative_terrain ? "Approx relief / " : "Terrain / ") +
                                  elevation->status(),
                              enabled, true});
        }
        if (roads)
            result.push_back({4, "Regional roads", roads->getVisible(), true});
        if (stream->available())
            result.push_back({1, "Satellite / " + stream->status(), stream->enabled(), true});
        if (contours) {
            result.push_back({2, "Topographic contours", contours->getVisible(), true});
            result.push_back({3, "Contour interval: " + std::to_string(*interval) + " m", true, true});
        }
        return result;
    };
    detail::TerrainHooks hooks;
    if (elevation) {
        hooks.state = [elevation] {
            return TerrainPresentation{elevation->getVisible(), elevation->scale(), 1.0, 10.0};
        };
        hooks.change = [elevation, contours, interval, invalidate](double value) {
            if (value == elevation->scale())
                return;
            elevation->set_scale(value);
            if (contours)
                update_contours(*contours, value, *interval);
            invalidate();
        };
        hooks.cancel = [elevation] { elevation->cancel(); };
        hooks.sample = [map, elevation, relative_terrain](GeographicPoint point, unsigned level) {
            detail::Surface result;
            result.mesh = intersect(*map, point);
            if (elevation->getVisible()) {
                result.scale = elevation->scale();
                if (!relative_terrain)
                    result.source = elevation->height_at(point, level);
            }
            return result;
        };
    }
    auto attributed = [credit = std::move(credit), stream, terrain_credit, roads, road_credit](std::string_view value) {
        if (credit) {
            std::string attribution = stream->attribution();
            for (const auto part : {std::string_view(terrain_credit),
                                    roads && roads->getVisible() ? std::string_view(road_credit)
                                                                 : std::string_view{}, value}) {
                if (!part.empty()) {
                    if (!attribution.empty())
                        attribution += " | ";
                    attribution += part;
                }
            }
            credit(attribution);
        }
    };
    auto update = [stream, update_roads](const MapCamera& pose, Viewport viewport) {
        if (update_roads)
            update_roads(pose.zoom_level);
        stream->update(pose, viewport);
    };
    return detail::globe(std::move(attributed), map.get(), world, embedded, true, toggle, enumerate,
                         update, std::move(hooks));
}
} // namespace earthforge

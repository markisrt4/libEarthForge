#include <iostream>
#include <osgDB/ObjectWrapper>
#include <osgDB/Registry>
#include <osgEarth/AltitudeSymbol>
#include <osgEarth/ExtrusionSymbol>
#include <osgEarth/MVT>
#include <osgEarth/StyleSheet>
#include <osgEarth/TiledFeatureModelLayer>

#if defined(EARTHFORGE_VECTOR_PACK) && defined(OSGEARTH_HAVE_MVT) && defined(OSGEARTH_HAVE_SQLITE3)
#include "../tests/fixtures/vector.hpp"
#include "../src/backends/osgearth/road_layer.hpp"
#include "earthforge/datasets/vector_pack.hpp"
#include "earthforge/datasets/map_pack.hpp"
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <osgEarth/FeatureCursor>
#include <osgEarth/Profile>
#include <osgEarth/Query>
#include <sqlite3.h>
#include <unistd.h>

namespace {
using namespace osgEarth;

void require(bool ok, const char* reason) {
    if (!ok)
        throw std::runtime_error(reason);
}

unsigned number(std::string_view text) {
    unsigned value{};
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    require(result.ec == std::errc{} && result.ptr == end, "Invalid XYZ argument");
    return value;
}

void inspect(const char* path, const char* dataset, const char* revision, const char* credit,
             unsigned z, unsigned x, unsigned y, bool fixture) {
    require(z <= 30 && x < (1u << z) && y < (1u << z), "XYZ outside Mercator grid");
    const auto archive = std::filesystem::canonical(path);
    // Validate provenance and archive access without requesting any shared decoder tiles.
    earthforge::detail::road_archive(archive, dataset, revision, credit, "");
    const auto bounds = earthforge::vector_pack_bounds(archive);
    std::cout << "valid_declared_bounds=" << bounds.has_value() << '\n';
    require(!fixture || bounds.has_value(), "Missing fixture bounds");

    MVTFeatureSource::Options options;
    if (fixture)
        options.layers() = {"transportation", "building"};
    osg::ref_ptr<MVTFeatureSource> source = new MVTFeatureSource(options);
    source->setURL(URI(archive.string()));
    require(!source->open().isError(), "Native archive open failed");
    const auto* profile = source->getFeatureProfile();
    require(profile && profile->getTilingProfile(), "Missing tiling profile");
    const auto* grid = profile->getTilingProfile();
    require(grid->isEquivalentTo(Profile::create(Profile::SPHERICAL_MERCATOR)),
            "Expected Web Mercator");
    const int low = profile->getFirstLevel(), high = profile->getMaxLevel();
    std::cout << "min_zoom=" << low << " max_zoom=" << high << '\n';
    require(low <= static_cast<int>(z) && static_cast<int>(z) <= high, "Outside archive zooms");
    require(!fixture || (low == 2 && high == 3), "Wrong fixture levels");

    auto check = [&](unsigned level, unsigned row, bool missing) {
        auto cursor = source->createFeatureCursor(Query(osgEarth::TileKey(level, x, row, grid)));
        std::map<std::string, unsigned> counts;
        unsigned roads = 0, buildings = 0;
        while (cursor.valid() && cursor->hasMore()) {
            auto* feature = cursor->nextFeature();
            require(feature && feature->getGeometry(), "Missing native geometry");
            auto* geometry = feature->getGeometry();
            const auto layer = feature->getString("mvt_layer");
            const auto shape = earthforge::detail::geometry_summary(*geometry);
            require(!layer.empty() && shape.parts, "Malformed native feature");
            const bool road = layer == "transportation" && shape.type == Geometry::TYPE_LINESTRING &&
                              !earthforge::detail::road_style(*feature, level).empty();
            const bool building = layer == "building" && shape.type == Geometry::TYPE_POLYGON;
            const auto kind = (dynamic_cast<MultiGeometry*>(geometry) ? "Multi" : "") +
                              Geometry::toString(shape.type);
            auto key = layer + "." + kind;
            if (layer == "transportation")
                key += "." + feature->getString("class");
            ++counts[key + (road || building ? ".supported" : ".skipped")];
            counts[key + ".components"] += shape.parts;
            if (!fixture && layer == "building") {
                for (const auto& attr : feature->getAttrs())
                    ++counts["building." + attr.first];
                for (const auto* field : {"render_height", "render_min_height"})
                    if (feature->hasAttr(field) &&
                        std::isfinite(feature->getDouble(field, NAN)))
                        ++counts[std::string("numeric.") + field];
            }
            if (!road && !building) {
                if (fixture)
                    require(level == 3 && layer == "transportation" && geometry->isPointSet(),
                            "Unexpected fixture geometry");
                ++counts["skipped"];
                continue;
            }
            if (road) {
                require(!fixture || shape.parts == (level == 3 ? 2u : 1u), "Lost road component");
                require(!fixture || feature->getString("class") == "motorway", "Lost road class");
                ++roads;
            } else {
                if (fixture) {
                    require(feature->getDouble("height") == 20 && feature->getDouble("min_height") == 3,
                            "Lost building heights");
                    auto* multi = dynamic_cast<MultiGeometry*>(geometry);
                    require(multi && multi->getComponents().size() == 2, "Lost building part");
                    auto* outer = dynamic_cast<Polygon*>(multi->getComponents().front().get());
                    require(outer && outer->getHoles().size() == 1, "Lost courtyard");
                }
                ++buildings;
            }
        }
        for (const auto& [key, count] : counts)
            std::cout << key << '=' << count << '\n';
        std::cout << "zoom=" << level << " roads=" << roads << " buildings=" << buildings << '\n';
        if (missing)
            require(counts.empty(), "Unexpected missing-row features");
        else if (fixture)
            require(roads == 1 && buildings == 1 && counts["skipped"] == (level == 3 ? 1u : 0u),
                    "Incomplete native fixture");
        else
            require(roads != 0, "No eligible native roads (coverage, schema, zoom or decode)");
    };
    check(z, y, false);
    if (fixture) {
        check(3, 0, false);
        check(2, 3, true);
    }
    source->close();
}

double radians(std::string_view text, double limit) {
    double value{};
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    require(result.ec == std::errc{} && result.ptr == end && std::abs(value) <= limit,
            "Invalid survey coordinate");
    return value * std::numbers::pi / 180;
}

void survey_pack(char** argv) {
    const auto pack = earthforge::open_map_pack(argv[2]);
    const earthforge::GeographicPoint point{radians(argv[4], 180), radians(argv[3], 85)};
    const auto zoom = number(argv[5]);
    require(zoom <= 22, "Invalid survey zoom");
    const auto bounds = earthforge::vector_pack_bounds(pack.regional);
    require(bounds && point.latitude_rad >= bounds->first.latitude_rad &&
                point.latitude_rad <= bounds->second.latitude_rad &&
                point.longitude_rad >= bounds->first.longitude_rad &&
                point.longitude_rad <= bounds->second.longitude_rad,
            "Missing bounds or survey outside regional coverage");
    const auto key = earthforge::neighbourhood(point, zoom, 0).front();
    for (const auto& asset : pack.assets) {
        if (asset.path != pack.regional || asset.format != "mvt-mbtiles")
            continue;
        const auto revision = asset.sha256.empty() ? std::to_string(std::filesystem::file_size(asset.path))
                                                   : asset.sha256;
        std::cout << "regional attribution=" << pack.regional_credit << '\n';
        inspect(asset.path.c_str(), asset.id.c_str(), revision.c_str(), pack.regional_credit.c_str(),
                zoom, key.x, key.y, false);
        return;
    }
    throw std::runtime_error("Missing regional MVT descriptor");
}

// CPU-only construction of the native strip layout, including on headless SDKs.
void check_road_presentation() {
    using namespace earthforge::detail;
    using enum earthforge::MapFeature;
    osg::ref_ptr<RoadView> view = new RoadView;
    float width = 0;
    view->update(14.75);
    require(view->widths->getElement(5, width) && width == 6.5f, "Fractional motorway stroke lost");
    view->update(18);
    view->update(std::numeric_limits<double>::quiet_NaN());
    require(view->widths->getElement(5, width) && width == 10.f, "Overzoom width frozen at archive LOD");
    require(view->widths->getElement(2, width) && width == 4.5f, "Residential overzoom width");

    // Compare two orthogonal unit displacements at a tilted, translated
    // target. The shader uses twice the viewport pixel displacement (NDC).
    for (double height : {720., 2100.}) {
        const double aspect = height == 720. ? 16. / 9. : 0.5;
        const auto origin = osg::Matrixd::translate(-4200000., 0., -4700000.);
        const auto tilt = osg::Matrixd::rotate(std::numbers::pi / 3, osg::Vec3d(1, 0, 0));
        view->project(origin * tilt * osg::Matrixd::translate(0., 0., -height),
                      osg::Matrixd::perspective(90., aspect, 1., 10000.), height * aspect, height);
        const osg::Matrixf screen(osg::Matrixd::inverse(origin) * view->world_to_pixels);
        require(std::abs(screen(0, 0) - height) < 0.01 &&
                    std::abs(screen(1, 1) - height * 0.5) < 0.01 &&
                    std::abs(screen(3, 3) - height) < 0.01, "Road screen projection distorted");
    }

    int previous = -1;
    for (auto kind : {paths, service, residential, secondary, primary, freeway}) {
        osg::ref_ptr<StyleGroup> style = new StyleGroup(Style(road_key(kind, 14)));
        osg::ref_ptr<LineGroup> lines = new LineGroup;
        osg::ref_ptr<LineDrawable> strip = new LineDrawable;
        strip->setUseGPU(true);
        strip->setLineWidth(6.5f);
        lines->addChild(strip.get());
        style->addChild(lines.get());
        present_roads(*style);
        auto* state = lines->getStateSet();
        require(state && state->getBinNumber() > previous && state->getUniform("ef_nativeWidth") &&
                    state->getUniform("ef_nativeWidth")->get(width) &&
                    width == (strip->getLineSmooth() ? 7.f : 6.f) &&
                    lines->getChild(0) == strip.get(), "Road hierarchy or stroke normalization");
        previous = state->getBinNumber();
    }
    std::cout << "Native road viewport, overzoom and intersection state OK\n";
}

void check_batches() {
    using namespace earthforge::detail;
    auto strip = [](float x, float width) {
        osg::ref_ptr<LineDrawable> line = new LineDrawable;
        line->setUseGPU(true);
        line->setLineWidth(width);
        line->setColor(osg::Vec4(1, 0.7f, 0.5f, 0.6f));
        line->pushVertex(osg::Vec3(x, 0, 0));
        line->pushVertex(osg::Vec3(x + 1, 0, 0));
        line->pushVertex(osg::Vec3(x + 1, 1, 0));
        line->dirty();
        return line;
    };
    auto first = strip(0, 6.5f);
    auto second = strip(20, 6.5f);
    auto narrow = strip(30, 1.5f);
    osg::ref_ptr<LineGroup> group = new LineGroup;
    group->addChild(first.get());
    group->addChild(second.get());
    group->addChild(narrow.get());
    RoadBatchCounts baseline;
    require(road_batch::process(*group, false, baseline, nullptr) && baseline.lines == 3 &&
                baseline.primitives == 3 && !baseline.removed && group->getNumChildren() == 3,
            "Unbatched diagnostic changed native strips");

    osg::ref_ptr<ProgressCallback> stop = new ProgressCallback;
    stop->cancel();
    RoadBatchCounts cancelled;
    require(!road_batch::process(*group, true, cancelled, stop.get()) &&
                group->getChild(0) == first.get(), "Cancelled batch changed the group");
    RoadBatchCounts counts;
    require(road_batch::process(*group, true, counts, nullptr) && counts.removed == 1 &&
                group->getNumChildren() == 2 && group->getChild(1) == narrow.get(),
            "Expected one merge and a separate width bucket");
    auto* batch = dynamic_cast<LineDrawable*>(group->getChild(0));
    require(batch && batch->getLineWidth() == 6.5f && batch->getNumVerts() == 6 &&
                batch->getGPUStateSet() == first->getGPUStateSet(), "Lost line shader or width");
    auto* output = road_batch::GeometryView(*batch).geometry;
    require(output && output->getNumPrimitiveSets() == 1 &&
                output->getPrimitiveSet(0)->getNumIndices() == 24, "Incorrect batch topology");
    unsigned base = 0;
    for (auto* original : {first.get(), second.get()}) {
        auto* input = road_batch::GeometryView(*original).geometry;
        require(input && input->getVertexArray()->getNumElements() == 12,
                "Batch mutated an input strip");
        auto* colors = dynamic_cast<osg::Vec4Array*>(output->getColorArray());
        require(colors && colors->size() == 24 && (*colors)[base] == original->getColor(),
                "Changed batch color or opacity");
        for (unsigned i = 0; i < 3; ++i)
            require(batch->getVertex(base / 4 + i) == original->getVertex(i),
                    "Changed road vertex");
        for (unsigned i = 0; i < 12; ++i) {
            require(output->getPrimitiveSet(0)->index(base + i) ==
                        input->getPrimitiveSet(0)->index(i) + base,
                    "Cross-strip triangle or changed provoking vertex");
            for (const auto slot : {LineDrawable::PreviousVertexAttrLocation,
                                    LineDrawable::NextVertexAttrLocation}) {
                auto* a = dynamic_cast<osg::Vec3Array*>(input->getVertexAttribArray(slot));
                auto* b = dynamic_cast<osg::Vec3Array*>(output->getVertexAttribArray(slot));
                require(a && b && b->size() == 24 && (*a)[i] == (*b)[base + i],
                        "Changed native join or cap");
            }
        }
        base += 12;
    }
    auto stats = std::make_shared<RoadStats>();
    {
        osg::ref_ptr<RoadPayloadStats> lease = new RoadPayloadStats(stats, 14, *group, counts);
        require(stats->input_lines == 3 && stats->output_lines == 2 && stats->input_sets == 3 &&
                    stats->output_sets == 2 && stats->live_vertices == 9,
                "Incorrect batch diagnostics");
    }
    require(stats->output_sets == 0 && stats->input_lines == 0, "Batch counters not retired");
    std::cout << "Native GPU road batch boundaries, state and counters OK\n";
}

void check_roads(const std::string& path) {
    using namespace earthforge::detail;
    using enum earthforge::MapFeature;
    auto pack = road_archive(path, "fixture", "v1", "Synthetic", "-136,60,1,85.05112");
    require(pack.regional_credit == "Synthetic", "Lost direct archive credit");
    bool rejected = false;
    try {
        road_archive(path, "fixture", "v1", " ", "");
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected, "Accepted blank road attribution");
    rejected = false;
    try {
        road_bounds(road_archive(path, "fixture", "v1", "Synthetic", "-140,60,1,85"));
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected, "Expanded regional coverage");
    auto stats = std::make_shared<RoadStats>();
    auto layer = road_layer(pack, false, stats);
    auto* source = layer->getFeatureSource();
    const auto* grid = source->getFeatureProfile()->getTilingProfile();
    require(!layer->getAdditive() && layer->getLODMethod() == LODMethod::SCREEN_SPACE &&
                layer->getMinPixels() == 1024.0f && layer->getMaxLevel() == 3,
            "Road refinement or archive maximum changed");
    const auto& coverage = source->getFeatureProfile()->getExtent();
    osg::ref_ptr<osgEarth::Util::PagedNode2> page = new osgEarth::Util::PagedNode2;
    restrict_road_page(coverage, osgEarth::TileKey(2, 1, 0, grid), *page);
    require(page->getNodeMask() != 0, "Partially covered page pruned");
    restrict_road_page(coverage, osgEarth::TileKey(2, 3, 0, grid), *page);
    require(page->getNodeMask() == 0, "Disjoint page can still refine");
    osg::ref_ptr<osg::Group> payload = new osg::Group;
    payload->setInitialBound(osg::BoundingSphere(osg::Vec3(), 10.0f));
    auto wrapper = draped_tile(*payload);
    page->addChild(wrapper.get());
    require(wrapper->isCullingActive() && !page->getNumChildrenWithCullingDisabled(),
            "Road payload disabled ancestor culling");
    auto cursor = source->createFeatureCursor(Query(osgEarth::TileKey(2, 1, 0, grid)));
    require(cursor.valid() && cursor->hasMore(), "Missing native road");
    auto* line = cursor->nextFeature();
    require(line && !cursor->hasMore() && line->getString("class") == "motorway",
            "Road selection changed source attributes");
    auto* sheet = layer->getStyleSheet();
    const auto style = line->getString("ef_road_style");
    require(style == road_key(freeway, 2) && sheet->getStyle(style, false) &&
                sheet->getSelectors().size() == 1, "Missing road style");
    osg::ref_ptr<Feature> sample = new Feature(*line);
    auto check = [&](const char* name, unsigned z, earthforge::MapFeature kind) {
        sample->set("class", std::string(name));
        require(road_style(*sample, z - 1).empty() && road_style(*sample, z) == road_key(kind, z),
                "Incorrect road visibility threshold");
    };
    check("trunk", 2, freeway);
    check("primary", 8, primary);
    check("secondary", 10, secondary);
    check("tertiary", 10, secondary);
    check("residential", 13, residential);
    check("service", 14, service);
    check("path", 14, paths);
    require(road_style(*sample, 14, true).empty(), "Major mode accepted path");
    sample->set("class", "tertiary");
    require(road_style(*sample, 14, true) == road_key(secondary, 14), "Major mode lost tertiary");
    for (const auto* tag : {"bridge", "tunnel"}) {
        sample->set("brunnel", std::string(tag));
        require(road_style(*sample, 14).empty(), "Unsupported road structure draped");
    }
    auto mixed = source->createFeatureCursor(Query(osgEarth::TileKey(3, 1, 0, grid)));
    require(mixed && mixed->hasMore(), "Multipart motorway rejected");
    auto* multipart = mixed->nextFeature();
    require(multipart && multipart->getGeometry() &&
                geometry_summary(*multipart->getGeometry()).parts == 2 && !mixed->hasMore(),
            "Multipart road lost or non-line accepted");
    require(stats->reads.load() == 2 && stats->selected.load() == 2 &&
                stats->vertices.load() == 6, "Unexpected road cursor metrics");
    {
        osg::ref_ptr<osg::Group> node = new osg::Group;
        osg::ref_ptr<osg::Group> other = new osg::Group;
        osg::ref_ptr<LineDrawable> shared = new LineDrawable;
        node->addChild(shared.get());
        other->addChild(shared.get());
        node->addChild(other.get());
        stats->begin(3);
        node->setUserData(new RoadPayloadStats(stats, 3, *node));
        --stats->active;
        require(stats->levels[3].requests == 1 && stats->levels[3].live == 1 &&
                    stats->levels[2].live == 0 && stats->live == 1,
                "Incorrect road tile LOD accounting");
        require(stats->drawables == 1 && stats->line_refs == 2, "Shared line counted twice");
    }
    require(stats->live == 0 && stats->retired == 1 && stats->levels[3].retired == 1 &&
                stats->levels[3].live == 0 && stats->drawables == 0 && stats->line_refs == 0,
            "Leaked road metric");
    mixed = nullptr;
    auto outside = source->createFeatureCursor(Query(osgEarth::TileKey(2, 1, 3, grid)));
    require(!outside || !outside->hasMore(), "Unexpected road outside sample");
    const auto mask = layer->getNode()->getNodeMask();
    road_visibility(*layer, false, mask);
    require(!layer->getVisible() && !layer->getNode()->getNodeMask(), "Hidden pager still active");
    road_visibility(*layer, true, mask);
    require(mask && layer->getVisible() && layer->getNode()->getNodeMask() == mask,
            "Road traversal mask lost");
    cursor = nullptr;
    layer->close();
    require(!layer->isOpen(), "Road layer did not close");
    std::cout << "Native road selection, styles and visibility OK\n";
}

void synthetic() {
    using namespace earthforge::fixtures;
    auto path = (std::filesystem::temp_directory_path() / "ef-mvt-XXXXXX").string();
    const int fd = mkstemp(path.data());
    require(fd >= 0, "Cannot create fixture");
    close(fd);
    struct Cleanup {
        const char* path;
        ~Cleanup() { unlink(path); }
    } cleanup{path.c_str()};
    sqlite3* raw = nullptr;
    const int status = sqlite3_open(path.c_str(), &raw);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    require(status == SQLITE_OK, "Cannot open fixture");
    require(sqlite3_exec(raw, "CREATE TABLE metadata(name TEXT,value TEXT);"
                              "INSERT INTO metadata VALUES('bounds','-136,60,1,85.05112');"
                              "CREATE TABLE tiles(zoom_level,tile_column,tile_row,tile_data);",
                         nullptr, nullptr, nullptr) == SQLITE_OK, "Cannot create schema");
    const auto tile = motorway() + shapes();
    for (int z : {2, 3}) {
        const auto bytes = z == 2 ? tile : gzip(mixed_transportation() + shapes());
        sqlite3_stmt* stmt = nullptr;
        require(sqlite3_prepare_v2(raw, "INSERT INTO tiles VALUES(?,1,?,?)", -1, &stmt,
                                   nullptr) == SQLITE_OK, "Cannot prepare fixture");
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> owner(stmt, sqlite3_finalize);
        sqlite3_bind_int(stmt, 1, z);
        sqlite3_bind_int(stmt, 2, (1 << z) - 1);
        sqlite3_bind_blob(stmt, 3, bytes.data(), static_cast<int>(bytes.size()), SQLITE_STATIC);
        require(sqlite3_step(stmt) == SQLITE_DONE, "Cannot insert fixture");
    }
    db.reset();
    check_batches();
    check_road_presentation();
    check_roads(path);
    inspect(path.c_str(), "fixture", "v1", "Synthetic", 2, 1, 0, true);
}
} // namespace
#endif
int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) try {
    using namespace osgEarth;
    initialize();
    osg::ref_ptr<TiledFeatureModelLayer> layer = new TiledFeatureModelLayer;
    osg::ref_ptr<StyleSheet> styles = new StyleSheet;
    osg::ref_ptr<AltitudeSymbol> altitude = new AltitudeSymbol;
    osg::ref_ptr<ExtrusionSymbol> extrusion = new ExtrusionSymbol;
    std::cout << "Constructed TiledFeatureModelLayer StyleSheet AltitudeSymbol ExtrusionSymbol\n";
#ifndef OSGEARTH_HAVE_SQLITE3
    std::cerr << "SDK lacks SQLite support\n";
    return 1;
#elif !defined(OSGEARTH_HAVE_MVT)
    std::cerr << "SDK lacks MVT support (check Protobuf and protoc at SDK configuration)\n";
    return 1;
#else
    osg::ref_ptr<MVTFeatureSource> source = new MVTFeatureSource;
    if (!osgDB::Registry::instance()->getObjectWrapperManager()->findCompressor("zlib")) {
        std::cerr << "Missing OSG zlib compressor required by MVT::readTile\n";
        return 1;
    }
    std::cout << "MVTFeatureSource SQLite zlib available\n";
#ifdef EARTHFORGE_VECTOR_PACK
    if (argc == 2 && std::string_view(argv[1]) == "--fixture")
        synthetic();
    else if (argc == 6 && std::string_view(argv[1]) == "--pack")
        survey_pack(argv);
    else if (argc == 8)
        inspect(argv[1], argv[2], argv[3], argv[4], number(argv[5]), number(argv[6]),
                number(argv[7]), false);
    else
#endif
    if (argc != 1) {
        std::cerr << "Enable VECTOR_PACK for --fixture, --pack root lat lon zoom or archive dataset revision credit z x y\n";
        return 2;
    }
    return 0;
#endif
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

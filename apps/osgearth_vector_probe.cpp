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
#include "earthforge/datasets/vector_pack.hpp"
#include <charconv>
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
    earthforge::open_vector_pack(archive, dataset, revision, credit);
    const auto bounds = earthforge::vector_pack_bounds(archive);
    std::cout << "valid_declared_bounds=" << bounds.has_value() << '\n';
    require(!fixture || bounds.has_value(), "Missing fixture bounds");

    MVTFeatureSource::Options options;
    options.layers().push_back("transportation");
    options.layers().push_back("building");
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
        unsigned roads = 0, buildings = 0;
        while (cursor.valid() && cursor->hasMore()) {
            auto* feature = cursor->nextFeature();
            require(feature && feature->getGeometry(), "Missing native geometry");
            auto* geometry = feature->getGeometry();
            const auto layer = feature->getString("mvt_layer");
            if (layer == "transportation") {
                require(geometry->isLineString(), "Expected transportation line");
                require(!fixture || feature->getString("class") == "motorway", "Lost road class");
                ++roads;
            } else {
                require(layer == "building" && geometry->isPolygon(), "Unexpected layer or geometry");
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
        std::cout << "zoom=" << level << " roads=" << roads << " buildings=" << buildings << '\n';
        if (missing)
            require(!roads && !buildings, "Unexpected missing-row features");
        else if (fixture)
            require(roads == 1 && buildings == 1, "Incomplete native fixture");
        else
            require(roads || buildings, "No selected features (coverage, schema or decode)");
    };
    check(z, y, false);
    if (fixture) {
        check(3, 0, false);
        check(2, 3, true);
    }
    source->close();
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
                              "INSERT INTO metadata VALUES('bounds','-180,-85,180,85');"
                              "CREATE TABLE tiles(zoom_level,tile_column,tile_row,tile_data);",
                         nullptr, nullptr, nullptr) == SQLITE_OK, "Cannot create schema");
    const auto tile = motorway() + shapes();
    for (int z : {2, 3}) {
        const auto bytes = z == 2 ? tile : gzip(tile);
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
    else if (argc == 8)
        inspect(argv[1], argv[2], argv[3], argv[4], number(argv[5]), number(argv[6]),
                number(argv[7]), false);
    else
#endif
    if (argc != 1) {
        std::cerr << "Enable VECTOR_PACK for --fixture or archive dataset revision credit z x y\n";
        return 2;
    }
    return 0;
#endif
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

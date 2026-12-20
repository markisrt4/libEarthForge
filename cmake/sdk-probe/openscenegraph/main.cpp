// SPDX-License-Identifier: MIT
#include <cmath>
#include <vector>
#include <fstream>
#include <iomanip>
#include <algorithm>
#include <sys/resource.h>
#include <cstdlib>
#include <osg/Geode>
#include <osg/NodeVisitor>
#include <osg/observer_ptr>
#include <osg/ShapeDrawable>
#include <osgDB/ReadFile>
#include <osgDB/Registry>
#include <osgText/Font>
#include <osgViewer/Viewer>
#ifdef WITH_EARTH
#include <osgEarth/Common>
#include <osgEarth/GLUtils>
#include <osgEarth/ElevationLayer>
#include <osgEarth/ImageLayer>
#include <osgEarth/Layer>
#include <osgEarth/ThreeDTilesLayer>
#include <osgEarth/TileKey>
#include <osgEarth/Map>
#include <osgEarth/MapNode>
#endif

#include "../graphics.hpp"

namespace earthforge {
namespace {
void decode(const std::string& file) {
    const auto image = osgDB::readRefImageFile(file);
    if (!image || image->s() != 16 || image->t() != 8)
        throw std::runtime_error("Invalid dimensions for " + file);
    for (unsigned x : {0U, 8U, 15U}) {
        const auto pixel = image->getColor(x, 4);
        if (!(std::abs(pixel.r() - 225.f / 255) < .08f && std::abs(pixel.g() - 40.f / 255) < .08f &&
              std::abs(pixel.b() - 15.f / 255) < .08f))
            throw std::runtime_error("Invalid pixels for " + file);
    }
    std::cout << "PASS decode " << file << std::endl;
}

#ifdef WITH_EARTH
class TileResidency final : public osg::NodeVisitor {
public:
    TileResidency() : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN) {}
    void apply(osg::Node& node) override {
        using namespace osgEarth::Contrib;
        if (auto* content = dynamic_cast<ThreeDTiles::ThreeDTilesetContentNode*>(&node)) {
            auto* tile = content->getTileNode();
            if (tile && tile->isContentReady() && tile->getContent())
                ++ready;
        }
        traverse(node);
    }
    unsigned ready = 0;
};

void check_tiles(osgEarth::Map& map) {
    using namespace osgEarth::Contrib;
    auto* layer = map.getLayerByName<ThreeDTilesLayer>("tiles");
    auto* group = layer && layer->isOpen() ? dynamic_cast<osg::Group*>(layer->getNode()) : nullptr;
    if (!group || !group->getNumChildren())
        throw std::runtime_error("Local 3D Tiles layer unavailable");
    // The pinned loader synchronously resolves the root tile, even without a GL context.
    auto* content = dynamic_cast<ThreeDTiles::ThreeDTilesetContentNode*>(group->getChild(0));
    auto* tile = content ? content->getTileNode() : nullptr;
    if (!tile || !tile->hasContent() || !tile->isContentReady() ||
        !tile->getContent()->getBound().valid())
        throw std::runtime_error("Local GLB root tile failed to load");
    std::cout << "PASS local 3D Tiles root content" << std::endl;
}

osg::ref_ptr<osg::Node> globe(bool tiles, bool hierarchy = false, bool stream = false) {
    auto root = osgDB::readRefNodeFile(stream ? "stream.earth" : hierarchy ? "hierarchy.earth" : tiles ? "tiles.earth" : "local.earth");
    if (!root)
        throw std::runtime_error("Local .earth reader failed");
    auto* node = osgEarth::MapNode::findMapNode(root.get());
    if (!node || !node->open() || node->getMap()->getNumLayers() < 2)
        throw std::runtime_error("Could not open offline globe");
    for (unsigned i = 0; i < 2; ++i)
        if (!node->getMap()->getLayerAt(i)->isOpen())
            throw std::runtime_error("Local GDAL layer unavailable");
    auto* map = node->getMap();
    if (tiles)
        check_tiles(*map);
    auto* imagery = map->getLayerByName<osgEarth::ImageLayer>("local");
    auto* terrain = map->getLayerByName<osgEarth::ElevationLayer>("height");
    if (!imagery || !terrain)
        throw std::runtime_error("Incorrect GDAL layer types");
    const osgEarth::TileKey tile(0, 0, 0, map->getProfile());
    const auto color = imagery->createImage(tile);
    const auto height = terrain->createHeightField(tile);
    if (!color.valid() || !color.getImage() || !height.valid() || !height.getHeightField())
        throw std::runtime_error("Offline tile read failed");
    const auto* grid = height.getHeightField();
    const auto elevation_m = grid->getHeight(grid->getNumColumns() / 2, grid->getNumRows() / 2);
    if (!(std::abs(elevation_m - 120.f) < .1f))
        throw std::runtime_error("Incorrect local elevation sample");
    return root;
}
#endif

class FrameObserver final : public osg::Camera::DrawCallback {
  public:
    explicit FrameObserver(bool tiles, bool hierarchy, bool stream) : requireTiles(tiles), hierarchy(hierarchy), stream(stream) {}
    void operator()(osg::RenderInfo&) const override {
        if (++frames == 1)
            graphics_info();
        if (!visible) {
            unsigned char pixel[4]{};
            glReadPixels(320, 240, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
            visible = pixel[0] || pixel[1] || pixel[2];
        }
        if (requireTiles && (hierarchy || !tileVisible) && (frames == 1 || frames % 30 == 0)) {
            std::vector<unsigned char> pixels(640 * 480 * 4);
            glReadPixels(0, 0, 640, 480, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            unsigned count = 0, child = 0, cyan = 0, red = 0, blue = 0;
            for (std::size_t i = 0; i < pixels.size(); i += 4) {
                const auto r = pixels[i], g = pixels[i+1], b = pixels[i+2];
                if (g > 180 && b > 180 && r < 80) ++cyan;
                if (r > 180 && g < 80 && b < 80) ++red;
                if (b > 180 && r < 80 && g < 80) ++blue;
            }
            for (std::size_t i = 0; i < pixels.size(); i += 4)
                if (pixels[i] > 120 && pixels[i+1] > 120 &&
                    pixels[i] > 2 * pixels[i+2] && pixels[i+1] > 2 * pixels[i+2])
                    ++child;
            for (std::size_t i = 0; i < pixels.size(); i += 4)
                if (pixels[i] > 120 && pixels[i+2] > 120 &&
                    pixels[i] > 2 * pixels[i+1] && pixels[i+2] > 2 * pixels[i+1])
                    ++count;
            if (hierarchy && !phasePassed[phase]) {
                const unsigned level = stream ? (phase % 4 <= 2 ? phase % 4 : 4 - phase % 4) : phase % 2;
                const bool expected = stream ?
                    (level == 0 ? count >= 32 && child < 32 && cyan < 32 && red < 32 && blue < 32 :
                     level == 1 ? child >= 32 && cyan >= 32 && count < 32 && red < 32 && blue < 32 :
                     red >= 32 && blue >= 32 && count < 32 && child < 32 && cyan < 32) :
                    (level == 1 ? child >= 32 && count < 32 : count >= 32 && child < 32);
                if (expected) {
                    phasePassed[phase] = true;
                    std::cout << "PASS hierarchy phase=" << phase << " parent_pixels=" << count
                              << " child_pixels=" << child << " cyan_pixels=" << cyan << " red_pixels=" << red << " blue_pixels=" << blue
                              << " refinement_ms=" << (elapsed_s(Clock::time_point{}) - phase_started) * 1000
                              << std::endl;
                }
            }
            if (count >= 32 && !tileVisible) {
                tileVisible = true;
                std::cout << "PASS visible magenta tile pixels=" << count << std::endl;
            }
        }
    }
    const bool requireTiles;
    const bool hierarchy;
    const bool stream;
    unsigned phase = 0;
    double phase_started = 0;
    mutable std::vector<bool> phasePassed = std::vector<bool>(3, false);
    mutable bool tileVisible = false;
    mutable unsigned frames = 0;
    mutable bool visible = false;
};

int render(int duration_s, [[maybe_unused]] bool tiles, bool hierarchy = false, bool stream = false) {
    const auto start = Clock::now();
    osgViewer::Viewer viewer;
    viewer.setThreadingModel(osgViewer::Viewer::SingleThreaded);
    viewer.setUpViewInWindow(20, 20, 640, 480);
#ifdef WITH_EARTH
    viewer.setRealizeOperation(new osgEarth::GL3RealizeOperation());
    auto root = globe(tiles, hierarchy, stream);
    constexpr double radius_m = 6378137.;
#else
    osg::ref_ptr<osg::Geode> root = new osg::Geode;
    constexpr double radius_m = 1.;
    root->addDrawable(new osg::ShapeDrawable(new osg::Box(osg::Vec3(), 1.f)));
#endif
    viewer.setSceneData(root.get());
    osg::ref_ptr<FrameObserver> observer = new FrameObserver(tiles, hierarchy, stream);
    auto* camera = viewer.getCamera();
    camera->setClearColor(osg::Vec4(0, 0, 0, 1));
    camera->setFinalDrawCallback(observer.get());
    viewer.realize();
    if (!viewer.isRealized())
        return 3;
    #ifdef WITH_EARTH
    const auto* state = camera->getGraphicsContext()->getState();
    if (!state || !state->getUseVertexAttributeAliasing() ||
        !state->getUseModelViewAndProjectionUniforms())
        throw std::runtime_error("osgEarth GL3 state initialization failed");
    #endif
    double first_s = 0;
    std::vector<double> frameTimes;
    double previous_s = 0;
    const double phaseStart = elapsed_s(start);
    const unsigned phases = stream ? 9U : hierarchy && duration_s >= 60 ? 2U * (duration_s / 10) + 1U : 3U;
    observer->phasePassed.resize(phases, false);
    observer->phase_started = elapsed_s(Clock::time_point{});
    unsigned reportedPhase = 0;
    if (stream) std::cout << "STREAM phase=0 monotonic_s=" << std::fixed << std::setprecision(6) << observer->phase_started << std::endl;
    while (!viewer.done() && elapsed_s(start) < phaseStart + duration_s) {
        if (hierarchy) {
            observer->phase = std::min(phases - 1, static_cast<unsigned>(phases * (elapsed_s(start) - phaseStart) / duration_s));
            if (observer->phase != reportedPhase) {
#ifdef WITH_EARTH
                if (stream) {
                    TileResidency residency;
                    root->accept(residency);
                    std::cout << "RESIDENCY phase=" << reportedPhase << " ready_tileset_roots=" << residency.ready << std::endl;
                }
#endif
                std::ifstream stat("/proc/self/status");
                std::string line;
                while (std::getline(stat, line))
                    if (line.rfind("VmRSS:", 0) == 0) {
                        std::cout << "phase_end=" << reportedPhase << " " << line << std::endl;
                        break;
                    }
                reportedPhase = observer->phase;
                observer->phase_started = elapsed_s(Clock::time_point{});
                if (stream) std::cout << "STREAM phase=" << observer->phase << " monotonic_s=" << std::fixed << std::setprecision(6) << observer->phase_started << std::endl;
            }
        }
        const auto angle_rad = stream ? 0. : tiles ? .002 * std::sin(elapsed_s(start)) : elapsed_s(start) * .3;
        const auto range_m = radius_m * (3. + .5 * std::sin(angle_rad));
        const unsigned level = stream ? (observer->phase % 4 <= 2 ? observer->phase % 4 : 4 - observer->phase % 4) : 0;
        const double distance_m = stream ? radius_m + (level == 0 ? 2500000. : level == 1 ? 180000. : 30000.) : hierarchy ? radius_m + (observer->phase % 2 == 1 ? 180000. : 2500000.) :
                                  tiles ? radius_m + 180000. : range_m;
        camera->setViewMatrixAsLookAt(
            osg::Vec3d(distance_m * std::cos(angle_rad), distance_m * std::sin(angle_rad),
                       tiles ? 0. : .2 * radius_m),
            osg::Vec3d(), osg::Vec3d(0, 0, 1));
        viewer.frame();
        const double now_s = elapsed_s(start);
        if (previous_s > 0) frameTimes.push_back((now_s - previous_s) * 1000);
        previous_s = now_s;
        if (observer->frames && !first_s)
            first_s = elapsed_s(start);
    }
    const double total_s = elapsed_s(start);
    report_frames(first_s, observer->frames, total_s);
    std::sort(frameTimes.begin(), frameTimes.end());
    if (!frameTimes.empty()) {
        const auto percentile = [&](double p) {
            return frameTimes[static_cast<std::size_t>(p * (frameTimes.size() - 1))];
        };
        std::cout << "frame_ms_p50=" << percentile(.50)
                  << " frame_ms_p95=" << percentile(.95)
                  << " frame_ms_p99=" << percentile(.99) << std::endl;
    }
    struct rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0)
        std::cout << "peak_rss_kib=" << usage.ru_maxrss << std::endl;
    viewer.setDone(true);
#ifdef WITH_EARTH
    if (stream) {
        TileResidency residency;
        root->accept(residency);
        std::cout << "RESIDENCY phase=" << reportedPhase << " ready_tileset_roots=" << residency.ready << std::endl;
        std::ifstream stat("/proc/self/status");
        std::string line;
        while (std::getline(stat, line))
            if (line.rfind("VmRSS:", 0) == 0) {
                std::cout << "phase_end=" << reportedPhase << " " << line << std::endl;
                break;
            }
        osg::observer_ptr<osg::Node> lifetime(root.get());
        viewer.setSceneData(nullptr);
        root = nullptr;
        std::cout << "RESIDENCY scene_released=" << !lifetime.valid() << std::endl;
    }
#endif
    if (hierarchy && !std::all_of(observer->phasePassed.begin(), observer->phasePassed.end(), [](bool passed) { return passed; })) {
        std::cerr << "FAIL hierarchy parent/child/parent sequence" << std::endl;
        return 1;
    }
    if (tiles && !observer->tileVisible) {
        std::cerr << "FAIL no distinctive tile geometry pixels" << std::endl;
        return 1;
    }
    return observer->visible && observer->frames > 1 && total_s >= duration_s ? 0 : 1;
}
} // namespace
} // namespace earthforge

int main(int argc, char** argv) try {
    if (argc < 3)
        return 2;
    const std::string action = argv[1];
    const auto* paths = std::getenv("OSG_LIBRARY_PATH");
    if (!paths)
        return 2;
    osgDB::Registry::instance()->setLibraryFilePathList(std::string(paths));
#ifdef WITH_EARTH
    osgEarth::initialize();
#endif
    if (action == "--graphics" || action == "--tiles" || action == "--hierarchy" || action == "--stream")
        return earthforge::render(std::stoi(argv[2]), action != "--graphics", action == "--hierarchy" || action == "--stream", action == "--stream");
    if (argc != 4 || action != "--offline")
        return 2;
    for (const auto* file : {"sample.png", "sample.jpeg", "sample.tiff", "sample.gif",
                             "sample.png.gz", "sample.zip"})
        earthforge::decode(file);
    earthforge::decode(argv[3]);
    if (!osgText::readRefFontFile(argv[2]))
        throw std::runtime_error("Font load failed");
    std::cout << "PASS font load" << std::endl;
#ifdef WITH_EARTH
    earthforge::decode("sample.webp");
    earthforge::globe(false);
    earthforge::globe(true);
    std::cout << "PASS local imagery and 120 m elevation sample" << std::endl;
#endif
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << std::endl;
    return 1;
}

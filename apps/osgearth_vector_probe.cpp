#include <iostream>
#include <osgDB/ObjectWrapper>
#include <osgDB/Registry>
#include <osgEarth/AltitudeSymbol>
#include <osgEarth/ExtrusionSymbol>
#include <osgEarth/MVT>
#include <osgEarth/StyleSheet>
#include <osgEarth/TiledFeatureModelLayer>

int main() {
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
    return 0;
#endif
}

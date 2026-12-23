#pragma once
#include "earthforge/datasets/geojson_boundary_provider.hpp"
#include <string>

namespace earthforge::fixtures {
inline BoundaryDocuments boundaries() {
    // Adjacent unit squares with 49 distinct shared vertical edges.
    std::string states = R"({"type":"FeatureCollection","features":[)";
    int x = 0;
    for (int id = 1; id <= 56; ++id) {
        if (id == 3 || id == 7 || id == 11 || id == 14 || id == 43 || id == 52)
            continue;
        if (x)
            states += ",";
        const auto a = std::to_string(x);
        const auto b = std::to_string(++x);
        const auto ring = "[[" + a + ",0],[" + b + ",0],[" + b + ",1],[" + a + ",1],[" + a + ",0]]";
        states += R"({"type":"Feature","properties":{"GEOID":")";
        states += std::to_string(100 + id).substr(1);
        states += R"("},"geometry":{)";
        if (id == 26)
            states += R"("type":"MultiPolygon","coordinates":[[)" + ring + "]]}}";
        else
            states += R"("type":"Polygon","coordinates":[)" + ring + "]}}";
    }
    return {states + "]}",
            R"json({"type":"FeatureCollection","features":[
          {"type":"Feature","properties":{"FEATURECLA":"International boundary (verify)"},
           "geometry":{"type":"LineString","coordinates":[[-180,90,5],[180,-90]]}},
          {"type":"Feature","properties":{},
           "geometry":{"type":"MultiLineString","coordinates":[[[0,0],[1,1]],[[2,2],[3,3]]]}}
        ]})json",
            R"({"type":"FeatureCollection","features":[{"type":"Feature","properties":{},
           "geometry":{"type":"LineString","coordinates":[[-120,49],[-120,66]]}}]})",
            "Synthetic credit", StateEmphasis{"26", "Michigan"}};
}
} // namespace earthforge::fixtures

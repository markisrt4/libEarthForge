#include "../failure.hpp"
#include "earthforge/datasets/terrain_pack.hpp"
#include <cmath>
#include <fstream>

int main() {
    namespace fs = std::filesystem;
    const fs::path root = "fixtures/relief";
    fs::create_directories(root / "base");
    fs::create_directories(root / "fine");
    std::ofstream(root / "manifest.json")
        << R"({"schema":3,"layers":["terrain"],"attribution":"Test","tiles":[
 {"path":"base","bounds_deg":[-180,-90,180,90]},
 {"path":"fine","minimum_zoom":1,"detail_level":2,"bounds_deg":[-180,-90,180,90]}]})";
    std::ofstream(root / "base/terrain.json")
        << R"({"vertical_datum":"orthometric","width":2,"height":2,"heights_m":[0,10,20,30]})";
    std::ofstream(root / "fine/terrain.json")
        << R"({"vertical_datum":"WGS84 ellipsoid","width":2,"height":2,"heights_m":[44,44,44,44]})";
    auto unconverted = earthforge::open_terrain_pack(root, "sample");
    if (unconverted->load({0, 0, 0}))
        return earthforge::test_failure(1);
    auto provider =
        earthforge::open_terrain_pack(root, "sample",
                                      [](std::string_view datum, earthforge::GeographicPoint,
                                         double value) -> std::optional<double> {
                                          if (datum != "orthometric")
                                              return {};
                                          return value + 2;
                                      });
    auto coarse = provider->load({0, 0, 0});
    if (!coarse || coarse->attribution != "Test" ||
        std::abs(coarse->content.elevations_m[544] - 17) > 1e-9)
        return earthforge::test_failure(2);
    auto fine = provider->load({1, 0, 0});
    if (!fine || fine->content.elevations_m.front() != 44)
        return earthforge::test_failure(3);
    std::stop_source cancelled;
    cancelled.request_stop();
    if (provider->load({1, 0, 0}, cancelled.get_token()))
        return earthforge::test_failure(4);
}

#include "../failure.hpp"
#include "scenario.hpp"
#include <sstream>

int main() {
    std::istringstream data("# route\n-3 0 0 1 0 1000 2 0 0\n3 0 1 2 0 999 1 0.1 -0.2\n");
    const auto frames = earthforge::read_scenario(data);
    if (frames.size() != 2 || frames.back().plane.roll_rad != -0.2 ||
        frames.front().plane.altitude->altitude_m != 1000 ||
        frames.back().vehicle.heading_rad != 1) return earthforge::test_failure(1);
    for (auto text : {"", "0 0", "4 0 0 0 0 0 0 0 0", "0 0 0 0 0 nan 0 0 0",
                      "0 0 0 0 0 0 0 0 0 junk"}) {
        std::istringstream invalid(text);
        try {
            earthforge::read_scenario(invalid);
            return earthforge::test_failure(2);
        } catch (const std::invalid_argument&) {}
    }
}

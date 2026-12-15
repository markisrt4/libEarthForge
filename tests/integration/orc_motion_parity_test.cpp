// The reference implementation is included from an unmodified OpenRoadCode checkout.
#include "earthforge/camera/navigation_runtime.hpp"
#include <vehicle_motion.hpp>
#include <cmath>
#include <iostream>
#include <numbers>

int main() {
    std::string error;
    auto runtime = earthforge::NavigationRuntime::start(error);
    if (!runtime) { std::cerr << error << '\n'; return 1; }
    orc::VehicleMotion reference;
    earthforge::VehicleMotion port(earthforge::navigation_math());
    constexpr double rad = std::numbers::pi / 180;
    auto update = [&](double lon_deg, double heading_deg, double speed_m_s, bool smooth, double time_s) {
        reference.update(0,lon_deg,heading_deg,90,speed_m_s,smooth,time_s);
        port.update({{lon_deg*rad,0},heading_deg*rad},90*rad,speed_m_s,smooth,time_s);
    };
    auto matches = [&](double time_s) {
        const auto expected = reference.sample(time_s);
        const auto actual = port.sample(time_s);
        if (!expected || !actual || !expected->heading || !actual->heading_rad) return false;
        const auto close = [&](double degrees, double radians) {
            return std::abs(std::remainder(degrees*rad-radians,2*std::numbers::pi)) < 1e-11;
        };
        return close(expected->longitude,actual->position.longitude_rad) &&
               close(expected->latitude,actual->position.latitude_rad) &&
               close(*expected->heading,*actual->heading_rad);
    };
    update(179.9999,359,30,true,0);
    for (int i=1; i<=60; ++i) if (!matches(i/60.0)) return 2;
    update(-179.9998,1,1.5,true,1);
    for (int i=0; i<=120; ++i) if (!matches(1+i/60.0)) return 3;
    update(1,90,1.49,true,4);
    if (!matches(4) || !matches(6)) return 4;
    update(2,120,20,false,7);
    if (!matches(8)) return 5;
}

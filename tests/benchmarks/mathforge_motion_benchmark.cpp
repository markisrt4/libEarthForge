// SPDX-License-Identifier: MIT
// Legacy geodesy adapted from ORC; see docs/OpenRoadCode-LICENSE.
#include "earthforge/scene/vehicle_motion.hpp"
#include "earthforge/camera/navigation_runtime.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>

using namespace earthforge;
namespace {
constexpr double turn = 2 * std::numbers::pi;
MotionMath legacy_math() {
    constexpr double radius = 6378137.0;
    return {[](GeographicPoint a, GeographicPoint b) {
                if (!valid_point(a) || !valid_point(b))
                    throw std::invalid_argument("Invalid distance coordinates");
                const double lat = std::sin((b.latitude_rad - a.latitude_rad) / 2);
                const double lon = std::sin((b.longitude_rad - a.longitude_rad) / 2);
                const double h = std::clamp(lat * lat + std::cos(a.latitude_rad) *
                                                            std::cos(b.latitude_rad) * lon * lon,
                                            0.0, 1.0);
                return 2 * radius * std::atan2(std::sqrt(h), std::sqrt(1 - h));
            },
            [](GeographicPoint a, double bearing, double distance) {
                if (!valid_point(a) || !std::isfinite(bearing) || !std::isfinite(distance) ||
                    distance < 0)
                    throw std::invalid_argument("Invalid destination request");
                const double angle = std::remainder(distance / radius, turn);
                const double lat = std::asin(
                    std::clamp(std::sin(a.latitude_rad) * std::cos(angle) +
                                   std::cos(a.latitude_rad) * std::sin(angle) * std::cos(bearing),
                               -1.0, 1.0));
                const double lon =
                    a.longitude_rad +
                    std::atan2(std::sin(bearing) * std::sin(angle) * std::cos(a.latitude_rad),
                               std::cos(angle) - std::sin(a.latitude_rad) * std::sin(lat));
                return GeographicPoint{std::remainder(lon, turn), lat};
            }};
}
using Clock = std::chrono::steady_clock;
constexpr int count = 100000;
struct Input {
    GeographicPoint start, end;
    double bearing, distance;
};
enum class Operation { distance, destination, combined };
double run(MotionMath math, const std::array<Input, 256>& inputs, Operation op, int iterations) {
    double sum = 0;
    for (int i = 0; i < iterations; ++i) {
        const auto& input = inputs[static_cast<unsigned>(i) % inputs.size()];
        if (op == Operation::distance)
            sum += math.distance_m(input.start, input.end);
        else {
            const auto point = math.destination(input.start, input.bearing, input.distance);
            sum += op == Operation::combined ? math.distance_m(input.start, point)
                                             : point.latitude_rad + point.longitude_rad;
        }
    }
    return sum;
}
} // namespace
int main() {
    std::array<Input, 256> inputs{};
    for (unsigned i = 0; i < inputs.size(); ++i) {
        const double t = static_cast<double>(i) / inputs.size();
        inputs[i] = {{-3.0 + 6 * t, -1.2 + 2.4 * t},
                     {-2.9 + 6 * t, -1.19 + 2.4 * t}, turn * t, 10 + 1000 * t};
    }
    std::string error;
    const auto start = Clock::now();
    auto runtime = NavigationRuntime::start(error);
    const auto startup = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    if (!runtime) {
        std::cerr << error << '\n';
        return 1;
    }
    std::cout << "Interpreter startup_ms=" << startup << '\n';
    const std::array<MotionMath, 3> adapters{legacy_math(), native_motion_math(), navigation_math()};
    const std::array<const char*, 3> names{"legacy_cpp", "mathforge_cpp", "embedded_python"};
    const std::array<const char*, 3> operations{"distance", "destination", "combined"};
    std::cout << std::fixed << std::setprecision(3);
    for (unsigned op = 0; op < operations.size(); ++op) {
        const auto operation = static_cast<Operation>(op);
        std::array<std::array<double, 5>, 3> timings{};
        std::array<double, 3> checksums{};
        for (const auto& adapter : adapters)
            if (!std::isfinite(run(adapter, inputs, operation, 1000)))
                return 2;
        for (unsigned repeat = 0; repeat < 5; ++repeat) {
            for (unsigned offset = 0; offset < adapters.size(); ++offset) {
                const unsigned i = (repeat + offset) % adapters.size();
                const auto begin = Clock::now();
                const double sum = run(adapters[i], inputs, operation, count);
                timings[i][repeat] = std::chrono::duration<double, std::nano>(
                    Clock::now() - begin).count() / count;
                checksums[i] = sum;
                if (!std::isfinite(sum))
                    return 2;
            }
        }
        for (auto& times : timings)
            std::sort(times.begin(), times.end());
        for (unsigned i = 0; i < adapters.size(); ++i) {
            const double median = timings[i][2];
            std::cout << operations[op] << ' ' << names[i]
                      << " median_ns=" << median << " min_ns=" << timings[i][0]
                      << " max_ns=" << timings[i][4] << " ops_s=" << 1e9 / median
                      << " speedup_vs_python=" << timings[2][2] / median
                      << " checksum=" << std::setprecision(12) << checksums[i]
                      << std::setprecision(3) << '\n';
            if (std::abs(checksums[i] - checksums[0]) >
                1e-6 * std::max(1.0, std::abs(checksums[0])))
                return 3;
        }
    }
}

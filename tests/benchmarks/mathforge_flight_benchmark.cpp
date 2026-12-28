// SPDX-License-Identifier: MIT
#include "earthforge/camera/navigation_runtime.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numbers>

using namespace earthforge;
namespace {
using Clock = std::chrono::steady_clock;
constexpr int count = 100000;
struct Input {
    Aircraft plane;
    double elapsed;
};
using Inputs = std::array<Input, 256>;
using Checksum = std::array<double, 6>;
Checksum run(FlightProjector project, const Inputs& inputs, FlightMode mode, int iterations) {
    Checksum sum{};
    for (int i = 0; i < iterations; ++i) {
        const auto& input = inputs[static_cast<unsigned>(i) % inputs.size()];
        const auto view = project(input.plane, mode, input.elapsed);
        sum[0] += view.eye.latitude_rad;
        sum[1] += view.eye.longitude_rad;
        sum[2] += view.altitude_m;
        sum[3] += view.heading_rad;
        sum[4] += view.pitch_rad;
        sum[5] += view.roll_rad;
    }
    return sum;
}
bool matches(const Checksum& a, const Checksum& b) {
    for (unsigned i = 0; i < a.size(); ++i)
        if (!std::isfinite(a[i]) || !std::isfinite(b[i]) ||
            std::abs(a[i] - b[i]) > 1e-6 * std::max(1.0, std::abs(b[i])))
            return false;
    return true;
}
} // namespace
int main() {
    Inputs inputs{};
    for (unsigned i = 0; i < inputs.size(); ++i) {
        const double t = static_cast<double>(i) / inputs.size();
        auto& input = inputs[i];
        input.plane.position = {-3 + 6 * t, -1.2 + 2.4 * t};
        input.plane.altitude = AircraftAltitude{1000 + 8000 * t, AltitudeReference::ellipsoid};
        input.plane.heading_rad = -2.9 + 5.8 * t;
        input.plane.course_rad = -2.8 + 5.6 * t;
        input.plane.pitch_rad = -0.3 + 0.6 * t;
        input.plane.roll_rad = -0.6 + 1.2 * t;
        input.elapsed = 0.13 + 31 * t;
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
    const std::array<FlightProjector, 2> adapters{native_flight_view, navigation_flight_view};
    const std::array<const char*, 2> names{"mathforge_cpp", "embedded_python"};
    const std::array<FlightMode, 3> modes{FlightMode::cockpit, FlightMode::chase, FlightMode::orbit};
    const std::array<const char*, 3> labels{"cockpit", "chase", "orbit"};
    for (unsigned op = 0; op < modes.size(); ++op) {
        std::array<std::array<double, 5>, 2> timings{};
        std::array<Checksum, 2> sums{};
        if (!matches(run(adapters[0], inputs, modes[op], 1000),
                     run(adapters[1], inputs, modes[op], 1000))) {
            std::cerr << labels[op] << " warmup checksum mismatch\n";
            return 2;
        }
        for (unsigned repeat = 0; repeat < 5; ++repeat) {
            for (unsigned offset = 0; offset < adapters.size(); ++offset) {
                const unsigned i = (repeat + offset) % adapters.size();
                const auto begin = Clock::now();
                sums[i] = run(adapters[i], inputs, modes[op], count);
                timings[i][repeat] = std::chrono::duration<double, std::nano>(
                    Clock::now() - begin).count() / count;
            }
            if (!matches(sums[0], sums[1])) {
                std::cerr << labels[op] << " checksum mismatch at repeat " << repeat << '\n';
                return 3;
            }
        }
        for (auto& times : timings)
            std::sort(times.begin(), times.end());
        for (unsigned i = 0; i < adapters.size(); ++i) {
            const double median = timings[i][2];
            std::cout << std::fixed << std::setprecision(3) << labels[op] << ' ' << names[i]
                      << " median_ns=" << median << " min_ns=" << timings[i][0]
                      << " max_ns=" << timings[i][4] << " ops_s=" << 1e9 / median
                      << " speedup_vs_python=" << timings[1][2] / median
                      << " checksum=" << std::setprecision(12);
            for (double value : sums[i])
                std::cout << ' ' << value;
            std::cout << '\n';
        }
    }
    std::cout << "PASS: Flight benchmark\n";
}

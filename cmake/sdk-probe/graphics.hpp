// SPDX-License-Identifier: MIT
#pragma once

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>

namespace earthforge {
using Clock = std::chrono::steady_clock;

inline double elapsed_s(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

inline void graphics_info() {
    const auto field = [](GLenum key) {
        const auto* value = glGetString(key);
        if (!value)
            throw std::runtime_error("Graphics context unavailable");
        return std::string(reinterpret_cast<const char*>(value));
    };
    const auto renderer = field(GL_RENDERER);
    const bool software = renderer.find("llvmpipe") != std::string::npos ||
                          renderer.find("softpipe") != std::string::npos ||
                          renderer.find("SwiftShader") != std::string::npos;
    const bool hardware = renderer.find("Adreno") != std::string::npos ||
                          renderer.find("NVIDIA") != std::string::npos ||
                          renderer.find("V3D") != std::string::npos ||
                          renderer.find("Radeon") != std::string::npos ||
                          renderer.find("Intel") != std::string::npos;
    std::cout << "vendor=" << field(GL_VENDOR) << " renderer=" << renderer
              << " GL=" << field(GL_VERSION) << " GLSL=" << field(GL_SHADING_LANGUAGE_VERSION)
              << " acceleration=" << (software ? "software" : hardware ? "hardware" : "unknown")
              << std::endl;
}

inline void report_frames(double first_s, unsigned frames, double duration_s) {
    std::cout << "first_frame_s=" << first_s << " frames=" << frames << " elapsed_s=" << duration_s
              << " fps=" << frames / duration_s << std::endl;
}
} // namespace earthforge

// SPDX-License-Identifier: MIT
#include <GLES2/gl2.h>
#include <mbgl/gfx/backend_scope.hpp>
#include <mbgl/gfx/headless_frontend.hpp>
#include <mbgl/map/map.hpp>
#include <mbgl/style/style.hpp>
#include <mbgl/util/run_loop.hpp>

#include "graphics.hpp"

int main(int argc, char** argv) {
    if (argc != 2)
        return 2;
    const auto duration_s = std::stoi(argv[1]);
    const auto start = earthforge::Clock::now();
    mbgl::util::RunLoop loop;
    mbgl::HeadlessFrontend frontend(mbgl::Size{640, 480}, 1.0f);
    mbgl::Map map(frontend, mbgl::MapObserver::nullObserver(),
                  mbgl::MapOptions().withMapMode(mbgl::MapMode::Static).withSize({640, 480}),
                  mbgl::ResourceOptions());
    map.getStyle().loadJSON(R"({"version":8,"sources":{},"layers":[
        {"id":"land","type":"background","paint":{"background-color":"#338855"}}]})");
    unsigned frames = 0;
    double first_s = 0;
    do {
        auto image = frontend.render(map).image;
        if (!image.valid() || image.data[1] < 100)
            return 1;
        if (++frames == 1) {
            first_s = earthforge::elapsed_s(start);
            mbgl::gfx::BackendScope scope{*frontend.getBackend()};
            earthforge::graphics_info();
        }
    } while (earthforge::elapsed_s(start) < duration_s);
    earthforge::report_frames(first_s, frames, earthforge::elapsed_s(start));
}

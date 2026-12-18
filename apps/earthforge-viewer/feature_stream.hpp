#pragma once
#include "earthforge/datasets/vector_pack.hpp"
#include "earthforge/datasets/map_pack.hpp"
#include "earthforge/geography/repository.hpp"
#include "earthforge/interfaces/renderer_if.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace earthforge {
// The existing administrative overlay remains authoritative in the viewer.
class FeatureStream {
    std::unique_ptr<FeatureRepository> regional_,national_;
    std::optional<TileKey> last_;
    std::future<std::shared_ptr<const Geography>> pending_;
    std::stop_source stop_;
public:
    explicit FeatureStream(const MapPack& pack) {
        auto open=[](const auto& file,bool corridors) {
            const auto version=std::to_string(std::filesystem::file_size(file))+"-"+
                std::to_string(std::filesystem::last_write_time(file).time_since_epoch().count());
            auto source=open_vector_pack(file,corridors ? "national" : "regional",version,
                "© OpenStreetMap contributors · ODbL",corridors,false);
            if (corridors) source=generalized_corridors(std::move(source));
            return std::make_unique<FeatureRepository>(std::move(source));
        };
        regional_=open(pack.regional,false);
        if (!pack.national.empty()) national_=open(pack.national,true);
    }
    void advance(RendererIf& renderer,MapCamera camera) {
        const auto z=static_cast<unsigned>(std::clamp(std::floor(camera.zoom_level),2.,14.));
        const auto center=neighbourhood(camera.center,z,0).front();
        if (!last_ || last_->x!=center.x || last_->y!=center.y || last_->level!=z) {
            stop_.request_stop();
            stop_=std::stop_source{};
            auto& repository=national_ && z<7 ? national_ : regional_;
            auto keys=neighbourhood(camera.center,z,2);
            auto warm=neighbourhood(camera.center,z,3);
            warm.erase(warm.begin(),warm.begin()+keys.size());
            pending_=repository->request(std::move(keys),stop_.get_token(),std::move(warm));
            last_=center;
        }
        if (pending_.valid() && pending_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            if (auto scene=pending_.get(); scene && !renderer.set_geography(std::move(scene)))
                throw std::runtime_error("Backend rejected shared features");
        }
    }
};
}

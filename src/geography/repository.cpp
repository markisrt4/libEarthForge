#include "earthforge/geography/repository.hpp"
#include <condition_variable>
#include <deque>
#include <list>
#include <mutex>
#include <set>
#include <thread>
#include <algorithm>
#include <tuple>
#include <stdexcept>

namespace earthforge {
namespace {
using Key=std::tuple<unsigned,unsigned,unsigned>;
Key identity(TileKey key) { return {key.level,key.x,key.y}; }
std::size_t bytes(const FeatureTile& tile) {
    std::size_t size=sizeof(tile)+tile.dataset_id.capacity()+tile.attribution.capacity()
        +tile.content.capacity()*sizeof(GeographicFeature);
    for (const auto& f : tile.content) {
        size+=f.id.capacity()+f.name.capacity()+f.paths.capacity()*sizeof(Polyline);
        for (const auto& p : f.paths) size+=p.capacity()*sizeof(GeographicPoint);
        for (const auto& [k,v] : f.attributes) size+=128+k.capacity()+v.capacity();
        if (auto r=std::get_if<RoadFeature>(&f.data)) size+=r->reference.capacity()+r->surface.capacity();
        if (auto b=std::get_if<BuildingFeature>(&f.data)) size+=b->material.capacity()+b->roof_shape.capacity();
        if (auto p=std::get_if<PoliticalFeature>(&f.data)) size+=p->left.capacity()+p->right.capacity();
        if (auto c=std::get_if<CustomFeature>(&f.data)) size+=c->category.capacity();
    }
    return size;
}
}
struct FeatureRepository::State {
    struct Job {
        std::vector<TileKey> visible, prefetch;
        std::stop_token stop;
        std::promise<std::shared_ptr<const Geography>> result;
    };
    struct Item { FeatureLease tile; std::size_t size; std::list<Key>::iterator age; };
    std::unique_ptr<VectorTileProviderIf> provider;
    std::size_t budget=0,used=0;
    std::string revision;
    std::list<Key> ages;
    std::map<Key,Item> cache;
    std::mutex mutex;
    std::condition_variable_any ready;
    std::deque<Job> jobs;
    std::jthread worker;

    FeatureLease fetch(TileKey key,std::stop_token stop) {
        const auto id=identity(key);
        if (auto it=cache.find(id);it!=cache.end()) {
            ages.splice(ages.begin(),ages,it->second.age);
            return it->second.tile;
        }
        auto raw=provider->load(key,stop);
        if (stop.stop_requested()) return {};
        auto tile=raw ? retain(std::move(*raw)) : FeatureLease{};
        const auto cost=256+(tile ? bytes(*tile) : 0);
        if (cost<=budget) {
            while (used>budget-cost) {
                used-=cache.at(ages.back()).size;
                cache.erase(ages.back());
                ages.pop_back();
            }
            ages.push_front(id);
            cache.emplace(id,Item{tile,cost,ages.begin()});
            used+=cost;
        }
        return tile;
    }
    void run(std::stop_token shutdown) {
        while (true) {
            std::unique_lock lock(mutex);
            ready.wait(lock,shutdown,[&]{return !jobs.empty();});
            if (shutdown.stop_requested()) {
                for (auto& job : jobs) job.result.set_value(nullptr);
                return;
            }
            auto job=std::move(jobs.front());
            jobs.pop_front();
            lock.unlock();
            std::stop_source cancel;
            std::stop_callback quit(shutdown,[&]{cancel.request_stop();});
            std::stop_callback aborted(job.stop,[&]{cancel.request_stop();});
            try {
                const auto current=provider->revision();
                if (current.empty()) throw std::runtime_error("Missing dataset revision");
                if (current!=revision) {
                    cache.clear();
                    ages.clear();
                    used=0;
                    revision=current;
                }
                std::vector<FeatureLease> tiles;
                std::set<Key> seen;
                for (auto k : job.visible) {
                    if (cancel.stop_requested()) break;
                    if (seen.insert(identity(k)).second)
                        if (auto tile=fetch(k,cancel.get_token())) tiles.push_back(std::move(tile));
                }
                std::shared_ptr<const Geography> snapshot;
                if (!cancel.stop_requested()) snapshot=std::make_shared<const Geography>(std::move(tiles));
                if (provider->revision()!=revision) throw std::runtime_error("Dataset changed during request");
                job.result.set_value(cancel.stop_requested() ? nullptr : std::move(snapshot));
            } catch (...) {
                job.result.set_exception(std::current_exception());
                continue;
            }
            for (auto key : job.prefetch) {
                { std::lock_guard guard(mutex); if (!jobs.empty() || cancel.stop_requested()) break; }
                try { fetch(key,cancel.get_token()); } catch (...) { break; }
            }
        }
    }
};
FeatureRepository::FeatureRepository(std::unique_ptr<VectorTileProviderIf> provider,std::size_t budget_bytes)
    : state_(std::make_unique<State>()) {
    if (!provider) throw std::invalid_argument("Missing vector provider");
    state_->provider=std::move(provider);
    state_->budget=budget_bytes;
    state_->worker=std::jthread([s=state_.get()](std::stop_token stop){s->run(stop);});
}
FeatureRepository::~FeatureRepository()=default;
std::future<std::shared_ptr<const Geography>> FeatureRepository::request(
    std::vector<TileKey> visible,std::stop_token stop,std::vector<TileKey> prefetch) {
    if (visible.size()>4096 || prefetch.size()>4096) throw std::invalid_argument("Excessive tile request");
    for (auto k : visible) tile_extent(k);
    for (auto k : prefetch) tile_extent(k);
    State::Job job{std::move(visible),std::move(prefetch),stop,{}};
    auto future=job.result.get_future();
    {
        std::lock_guard guard(state_->mutex);
        std::erase_if(state_->jobs,[](State::Job& pending) {
            if (!pending.stop.stop_requested()) return false;
            pending.result.set_value(nullptr);
            return true;
        });
        if (state_->jobs.size()>=32) throw std::runtime_error("Geography queue full");
        state_->jobs.push_back(std::move(job));
    }
    state_->ready.notify_one();
    return future;
}
}

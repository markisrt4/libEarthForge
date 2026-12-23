#pragma once
#include "earthforge/datasets/catalog.hpp"
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <vector>

namespace earthforge {
/** @brief CPU-side prepared resource; graphics ownership stays on the coordinator thread. */
using PreparedResource = std::shared_ptr<void>;
/** @brief Prepare one resource cooperatively; null indicates failure. */
using ResourcePrepare = std::function<PreparedResource(const Dataset&, std::stop_token)>;

/** @brief Bounded multi-worker preparation queue.
 * Poll completions on the coordinator thread. Cancellation does not return
 * residency capacity until the completion has been consumed and discarded.
 */
class ResourceExecutor {
  public:
    /** @brief Completed CPU-side work. */
    struct Completion {
        std::string id;            ///< Resource identity.
        PreparedResource resource; ///< Null on failure or cancellation.
    };

    /** @brief Start up to two workers with a bounded outstanding request count.
     * @param prepare Thread-safe CPU-only preparation callback.
     * @param capacity Maximum queued, running and completed requests combined.
     */
    ResourceExecutor(ResourcePrepare prepare, std::size_t capacity)
        : prepare_(std::move(prepare)), capacity_(capacity) {
        for (std::size_t i = 0; i < std::min<std::size_t>(2, capacity); ++i)
            workers_.emplace_back([this](std::stop_token stop) { run(stop); });
    }

    /** @brief Cancel all work and join before destroying callback or results. */
    ~ResourceExecutor() {
        for (auto& worker : workers_)
            worker.request_stop();
        {
            std::lock_guard lock(mutex_);
            for (auto& [id, source] : active_)
                source.request_stop();
        }
        ready_.notify_all();
        workers_.clear();
    }

    /** @brief Submit a reserved resource.
     * @param asset Owned metadata for preparation.
     * @return False if duplicate or capacity exhausted.
     */
    bool submit(Dataset asset) {
        std::lock_guard lock(mutex_);
        if (active_.size() >= capacity_ || active_.contains(asset.id))
            return false;
        auto [it, inserted] = active_.try_emplace(asset.id);
        try {
            queue_.push_back(Job{std::move(asset), it->second.get_token()});
        } catch (...) {
            active_.erase(it);
            throw;
        }
        ready_.notify_one();
        return true;
    }

    /** @brief Request cancellation, including completed but unconsumed work.
     * @param id Resource identity.
     */
    void cancel(const std::string& id) {
        std::lock_guard lock(mutex_);
        if (auto it = active_.find(id); it != active_.end())
            it->second.request_stop();
    }

    /** @brief Consume one completion without blocking.
     * @return Owned completion or null when no result is ready.
     */
    std::optional<Completion> poll() {
        std::unique_lock lock(mutex_);
        if (completed_.empty())
            return std::nullopt;
        auto result = std::move(completed_.front());
        completed_.pop_front();
        const bool cancelled = active_.at(result.id).stop_requested();
        active_.erase(result.id);
        lock.unlock();
        if (cancelled)
            result.resource.reset();
        return result;
    }

  private:
    /// Queued resource preparation request with its cancellation token.
    struct Job {
        Dataset asset;
        std::stop_token stop;
    };
    void run(std::stop_token stop) {
        while (!stop.stop_requested()) {
            std::unique_lock lock(mutex_);
            ready_.wait(lock, stop, [this] { return !queue_.empty(); });
            if (stop.stop_requested())
                return;
            auto job = std::move(queue_.front());
            queue_.pop_front();
            lock.unlock();
            PreparedResource resource;
            try {
                if (!job.stop.stop_requested())
                    resource = prepare_(job.asset, job.stop);
            } catch (...) {
                resource.reset();
            }
            if (job.stop.stop_requested())
                resource.reset();
            lock.lock();
            completed_.push_back({std::move(job.asset.id), std::move(resource)});
        }
    }
    ResourcePrepare prepare_;
    std::size_t capacity_;
    std::mutex mutex_;
    std::condition_variable_any ready_;
    std::map<std::string, std::stop_source> active_;
    std::deque<Job> queue_;
    std::deque<Completion> completed_;
    std::vector<std::jthread> workers_;
};
} // namespace earthforge

// The naive baseline the benchmark compares the striped cache against:
// one cache of the same policy behind a single mutex, so every get and put
// from every thread takes the same lock.
#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "cache.h"
#include "lfu_cache.h"
#include "lru_cache.h"

class NaiveCache {
public:
    enum class Policy { Lru, Lfu };

    NaiveCache(std::size_t capacity, Policy policy = Policy::Lru)
        : capacity_(capacity), cache_(make_cache(policy, capacity)) {}

    std::size_t capacity() const { return capacity_; }

    std::optional<std::string> get(const std::string& key) {
        std::lock_guard<std::mutex> lock(mutex_);
        return cache_->get(key);
    }

    void put(const std::string& key, const std::string& value) {
        std::lock_guard<std::mutex> lock(mutex_);
        cache_->put(key, value);
    }

    bool contains(const std::string& key) {
        std::lock_guard<std::mutex> lock(mutex_);
        return cache_->contains(key);
    }

    std::size_t size() {
        std::lock_guard<std::mutex> lock(mutex_);
        return cache_->size();
    }

private:
    std::size_t capacity_;
    std::mutex mutex_;
    std::unique_ptr<Cache> cache_;

    static std::unique_ptr<Cache> make_cache(Policy policy,
                                             std::size_t capacity) {
        if (policy == Policy::Lfu) {
            return std::make_unique<LfuCache>(capacity);
        }
        return std::make_unique<LruCache>(capacity);
    }
};

// Thread-safe cache built by sharding across N stripes.
//
// Each stripe is an independent single-threaded cache (LRU or LFU, chosen
// at construction) behind its own mutex. A key is assigned to exactly one
// stripe by hashing, so gets and puts on different keys usually take
// different locks and do not serialize. Eviction is per stripe: each stripe
// holds its share of the total capacity, so a stripe evicts its own least
// valuable entry when its share is full, not the globally least valuable
// one. See DECISIONS.md for why per-stripe eviction was chosen over a
// global eviction order.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "cache.h"
#include "lfu_cache.h"
#include "lru_cache.h"

class StripedCache {
public:
    enum class Policy { Lru, Lfu };

    // Total capacity is split across the stripes as evenly as possible;
    // the first stripes get one extra slot each when it does not divide
    // evenly, so the sum of the stripe capacities is exactly capacity.
    // stripes defaults to 16.
    StripedCache(std::size_t capacity, Policy policy = Policy::Lru,
                 std::size_t stripes = 16)
        : capacity_(capacity), stripes_(stripes == 0 ? 1 : stripes) {
        const std::size_t base = capacity_ / stripes_.size();
        const std::size_t extra = capacity_ % stripes_.size();
        for (std::size_t i = 0; i < stripes_.size(); ++i) {
            const std::size_t stripe_capacity =
                base + (i < extra ? 1 : 0);
            auto stripe = std::make_unique<Stripe>();
            stripe->cache = make_cache(policy, stripe_capacity);
            stripes_[i] = std::move(stripe);
        }
    }

    std::size_t capacity() const { return capacity_; }
    std::size_t stripe_count() const { return stripes_.size(); }

    std::optional<std::string> get(const std::string& key) {
        Stripe& stripe = stripe_for(key);
        std::lock_guard<std::mutex> lock(stripe.mutex);
        return stripe.cache->get(key);
    }

    void put(const std::string& key, const std::string& value) {
        Stripe& stripe = stripe_for(key);
        std::lock_guard<std::mutex> lock(stripe.mutex);
        stripe.cache->put(key, value);
    }

    bool contains(const std::string& key) {
        Stripe& stripe = stripe_for(key);
        std::lock_guard<std::mutex> lock(stripe.mutex);
        return stripe.cache->contains(key);
    }

    // Total number of entries across all stripes.
    std::size_t size() {
        std::size_t total = 0;
        for (auto& stripe : stripes_) {
            std::lock_guard<std::mutex> lock(stripe->mutex);
            total += stripe->cache->size();
        }
        return total;
    }

private:
    struct Stripe {
        std::mutex mutex;
        std::unique_ptr<Cache> cache;
    };

    std::size_t capacity_;
    std::vector<std::unique_ptr<Stripe>> stripes_;

    static std::unique_ptr<Cache> make_cache(Policy policy,
                                             std::size_t capacity) {
        if (policy == Policy::Lfu) {
            return std::make_unique<LfuCache>(capacity);
        }
        return std::make_unique<LruCache>(capacity);
    }

    Stripe& stripe_for(const std::string& key) {
        const std::size_t stripe =
            std::hash<std::string>{}(key) % stripes_.size();
        return *stripes_[stripe];
    }
};

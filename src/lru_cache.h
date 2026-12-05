// Fixed-capacity in-memory LRU cache.
//
// Recency order is kept in a doubly linked list (front = most recently
// used, back = least recently used). The custom hash map indexes keys to
// their list position, so get and put are both O(1) on average. When a put
// would exceed capacity, the back of the list is evicted.
#pragma once

#include <cstddef>
#include <list>
#include <optional>
#include <string>
#include <utility>

#include "cache.h"
#include "hash_map.h"

class LruCache : public Cache {
public:
    explicit LruCache(std::size_t capacity) : capacity_(capacity) {}

    std::size_t capacity() const override { return capacity_; }
    std::size_t size() const override { return order_.size(); }
    bool empty() const { return order_.empty(); }

    std::optional<std::string> get(const std::string& key) override {
        auto entry = index_.get(key);
        if (!entry.has_value()) {
            return std::nullopt;
        }
        // Move the hit entry to the front: most recently used.
        order_.splice(order_.begin(), order_, *entry);
        return (*entry)->second;
    }

    void put(const std::string& key, const std::string& value) override {
        auto entry = index_.get(key);
        if (entry.has_value()) {
            // Updating an existing key refreshes its value and its recency,
            // and never evicts anything.
            (*entry)->second = value;
            order_.splice(order_.begin(), order_, *entry);
            return;
        }
        if (capacity_ == 0) {
            return;
        }
        if (order_.size() == capacity_) {
            // Evict the least recently used entry (back of the list).
            const std::string& victim = order_.back().first;
            index_.erase(victim);
            order_.pop_back();
        }
        order_.emplace_front(key, value);
        index_.put(key, order_.begin());
    }

    bool contains(const std::string& key) const override {
        return index_.contains(key);
    }

private:
    using Entry = std::pair<std::string, std::string>;
    using List = std::list<Entry>;

    std::size_t capacity_;
    List order_;
    HashMap<std::string, List::iterator> index_;
};

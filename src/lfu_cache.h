// Fixed-capacity in-memory LFU cache.
//
// Each entry carries a use count. A get or a put of an existing key counts
// as a use and bumps the count. When a put would exceed capacity, the entry
// with the lowest count is evicted; ties are broken by recency, evicting
// the least recently used entry among the least frequently used, so the
// policy degrades to LRU when every entry has been used the same number of
// times.
//
// Frequencies are kept in per-frequency lists (front = most recently used
// in that frequency), and min_freq_ always names the lowest frequency that
// still holds entries, so eviction is O(1). The custom hash map indexes
// keys to their nodes.
#pragma once

#include <cstddef>
#include <list>
#include <map>
#include <optional>
#include <string>

#include "cache.h"
#include "hash_map.h"

class LfuCache : public Cache {
public:
    explicit LfuCache(std::size_t capacity) : capacity_(capacity) {}

    std::size_t capacity() const override { return capacity_; }
    std::size_t size() const override { return index_.size(); }
    bool empty() const { return index_.empty(); }

    std::optional<std::string> get(const std::string& key) override {
        auto entry = index_.get(key);
        if (!entry.has_value()) {
            return std::nullopt;
        }
        bump(*entry, key);
        return entry->value;
    }

    void put(const std::string& key, const std::string& value) override {
        auto entry = index_.get(key);
        if (entry.has_value()) {
            // Updating an existing key refreshes its value and counts as a
            // use, and never evicts anything.
            entry->value = value;
            bump(*entry, key);
            return;
        }
        if (capacity_ == 0) {
            return;
        }
        if (index_.size() == capacity_) {
            evict();
        }
        Node node;
        node.value = value;
        node.freq = 1;
        freq_lists_[1].emplace_front(key);
        node.freq_it = freq_lists_[1].begin();
        index_.put(key, node);
        min_freq_ = 1;
    }

    bool contains(const std::string& key) const override {
        return index_.contains(key);
    }

private:
    struct Node {
        std::string value;
        std::size_t freq = 1;
        std::list<std::string>::iterator freq_it;
    };

    std::size_t capacity_;
    HashMap<std::string, Node> index_;
    std::map<std::size_t, std::list<std::string>> freq_lists_;
    std::size_t min_freq_ = 1;

    // Move an entry up one frequency after a use. The caller passes the
    // node copy returned by the index; the updated node is written back.
    void bump(Node& node, const std::string& key) {
        auto& old_list = freq_lists_[node.freq];
        old_list.erase(node.freq_it);
        if (old_list.empty()) {
            freq_lists_.erase(node.freq);
            if (node.freq == min_freq_) {
                ++min_freq_;
            }
        }
        ++node.freq;
        freq_lists_[node.freq].emplace_front(key);
        node.freq_it = freq_lists_[node.freq].begin();
        index_.put(key, node);
    }

    // Evict the least recently used entry among the least frequently used.
    void evict() {
        auto& victims = freq_lists_[min_freq_];
        const std::string& victim = victims.back();
        index_.erase(victim);
        victims.pop_back();
        if (victims.empty()) {
            freq_lists_.erase(min_freq_);
        }
    }
};

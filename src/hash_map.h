// Custom open-addressing hash map with linear probing.
//
// Keys and values are stored in a flat array of slots. A slot is empty,
// occupied, or a tombstone left behind by an erase. Lookups probe linearly
// from the home bucket until the key is found or an empty slot is reached.
// The table grows (doubling) when the load factor passes 0.7, which keeps
// probe chains short in practice.
#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

template <typename K, typename V, typename Hash = std::hash<K>>
class HashMap {
public:
    explicit HashMap(std::size_t initial_capacity = 16)
        : buckets_(next_power_of_two(initial_capacity)), size_(0) {}

    std::size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    std::size_t capacity() const { return buckets_.size(); }

    // Insert or replace. Returns true if a new key was inserted.
    bool put(const K& key, const V& value) {
        if ((size_ + 1) * 10 > buckets_.size() * 7) {
            rehash(buckets_.size() * 2);
        }
        std::size_t index = find_slot(key);
        Slot& slot = buckets_[index];
        if (slot.state == State::Occupied) {
            slot.value = value;
            return false;
        }
        slot.key = key;
        slot.value = value;
        slot.state = State::Occupied;
        ++size_;
        return true;
    }

    std::optional<V> get(const K& key) const {
        std::size_t index = find_slot(key);
        const Slot& slot = buckets_[index];
        if (slot.state == State::Occupied) {
            return slot.value;
        }
        return std::nullopt;
    }

    bool contains(const K& key) const { return get(key).has_value(); }

    // Erase a key. Returns true if the key was present.
    bool erase(const K& key) {
        std::size_t index = find_slot(key);
        Slot& slot = buckets_[index];
        if (slot.state != State::Occupied) {
            return false;
        }
        slot.state = State::Tombstone;
        --size_;
        return true;
    }

private:
    enum class State { Empty, Occupied, Tombstone };

    struct Slot {
        K key{};
        V value{};
        State state = State::Empty;
    };

    std::vector<Slot> buckets_;
    std::size_t size_;
    Hash hasher_{};

    static std::size_t next_power_of_two(std::size_t n) {
        std::size_t p = 1;
        while (p < n) {
            p *= 2;
        }
        return p;
    }

    std::size_t home(const K& key) const {
        return hasher_(key) & (buckets_.size() - 1);
    }

    // Index of the slot holding key, or the first empty/tombstone slot where
    // the key would go. Tombstones are reused for insertion but do not stop
    // a lookup, since a key probed past a tombstone may live further on.
    std::size_t find_slot(const K& key) const {
        std::size_t index = home(key);
        std::size_t first_tombstone = buckets_.size();
        while (true) {
            const Slot& slot = buckets_[index];
            if (slot.state == State::Empty) {
                return first_tombstone == buckets_.size() ? index
                                                          : first_tombstone;
            }
            if (slot.state == State::Tombstone) {
                if (first_tombstone == buckets_.size()) {
                    first_tombstone = index;
                }
            } else if (slot.key == key) {
                return index;
            }
            index = (index + 1) & (buckets_.size() - 1);
        }
    }

    void rehash(std::size_t new_capacity) {
        std::vector<Slot> old = std::move(buckets_);
        buckets_.assign(next_power_of_two(new_capacity), Slot{});
        size_ = 0;
        for (const Slot& slot : old) {
            if (slot.state == State::Occupied) {
                std::size_t index = find_slot(slot.key);
                buckets_[index].key = slot.key;
                buckets_[index].value = slot.value;
                buckets_[index].state = State::Occupied;
                ++size_;
            }
        }
    }
};

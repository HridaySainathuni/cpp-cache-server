// Tests for the cache core: the custom hash map and the LRU cache.
// No external test framework; each check prints PASS/FAIL and the process
// exits non-zero if any check fails.
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "hash_map.h"
#include "lru_cache.h"

namespace {

int failures = 0;

void check(bool condition, const std::string& name) {
    if (condition) {
        std::cout << "PASS: " << name << '\n';
    } else {
        std::cout << "FAIL: " << name << '\n';
        ++failures;
    }
}

// A hash that sends every key to the same bucket, to force collisions.
struct ConstantHash {
    std::size_t operator()(const std::string&) const { return 0; }
};

void test_put_get_round_trip() {
    LruCache cache(3);
    cache.put("a", "1");
    cache.put("b", "2");
    cache.put("c", "3");
    check(cache.get("a") == std::optional<std::string>("1"),
          "put/get round trip: a");
    check(cache.get("b") == std::optional<std::string>("2"),
          "put/get round trip: b");
    check(cache.get("c") == std::optional<std::string>("3"),
          "put/get round trip: c");
    check(!cache.get("missing").has_value(),
          "put/get round trip: missing key returns nothing");
    check(cache.size() == 3, "put/get round trip: size is 3");
}

void test_eviction_of_least_recently_used() {
    LruCache cache(2);
    cache.put("a", "1");
    cache.put("b", "2");
    cache.put("c", "3");  // Cache is full; "a" is least recently used.
    check(!cache.contains("a"), "eviction: least recently used entry evicted");
    check(cache.contains("b"), "eviction: other entries kept (b)");
    check(cache.contains("c"), "eviction: other entries kept (c)");
    check(cache.size() == 2, "eviction: size stays at capacity");
}

void test_get_refreshes_recency() {
    LruCache cache(2);
    cache.put("a", "1");
    cache.put("b", "2");
    cache.get("a");       // "a" is now most recently used; "b" is least.
    cache.put("c", "3");  // Evicts "b", not "a".
    check(cache.contains("a"), "recency: a recent get protects the entry");
    check(!cache.contains("b"),
          "recency: entry not touched since is evicted");
}

void test_update_does_not_evict() {
    LruCache cache(2);
    cache.put("a", "1");
    cache.put("b", "2");
    cache.put("a", "10");  // Update, not a new entry.
    check(cache.size() == 2, "update: size unchanged");
    check(cache.get("a") == std::optional<std::string>("10"),
          "update: value is replaced");
    check(cache.contains("b"), "update: no entry evicted by an update");
}

void test_hash_map_collisions() {
    HashMap<std::string, std::string, ConstantHash> map(4);
    std::vector<std::string> keys = {"alpha", "beta", "gamma", "delta",
                                     "epsilon", "zeta"};
    for (const std::string& key : keys) {
        map.put(key, "v-" + key);
    }
    bool all_found = true;
    for (const std::string& key : keys) {
        if (map.get(key) != std::optional<std::string>("v-" + key)) {
            all_found = false;
        }
    }
    check(all_found, "hash map: all keys retrievable under forced collisions");
    check(map.size() == keys.size(), "hash map: size correct after collisions");
    check(map.erase("gamma"), "hash map: erase of a collided key succeeds");
    check(!map.contains("gamma"), "hash map: erased key is gone");
    check(map.get("delta") == std::optional<std::string>("v-delta"),
          "hash map: keys after an erased one still retrievable");
    map.put("gamma", "v-gamma-again");
    check(map.get("gamma") == std::optional<std::string>("v-gamma-again"),
          "hash map: erased slot can be reused");
}

void test_hash_map_growth() {
    HashMap<std::string, int> map(4);
    for (int i = 0; i < 100; ++i) {
        map.put("key" + std::to_string(i), i);
    }
    bool all_found = true;
    for (int i = 0; i < 100; ++i) {
        if (map.get("key" + std::to_string(i)) != std::optional<int>(i)) {
            all_found = false;
        }
    }
    check(all_found, "hash map: all entries survive growth past 0.7 load");
    check(map.size() == 100, "hash map: size is 100 after growth");
}

}  // namespace

int main() {
    test_put_get_round_trip();
    test_eviction_of_least_recently_used();
    test_get_refreshes_recency();
    test_update_does_not_evict();
    test_hash_map_collisions();
    test_hash_map_growth();

    if (failures == 0) {
        std::cout << "All tests passed.\n";
        return 0;
    }
    std::cout << failures << " test(s) failed.\n";
    return 1;
}

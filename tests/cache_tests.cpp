// Tests for the cache core: the custom hash map and the LRU cache.
// No external test framework; each check prints PASS/FAIL and the process
// exits non-zero if any check fails.
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "hash_map.h"
#include "lfu_cache.h"
#include "lru_cache.h"
#include "striped_cache.h"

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

void test_lfu_evicts_least_frequently_used() {
    LfuCache cache(2);
    cache.put("a", "1");
    cache.put("b", "2");
    cache.get("a");
    cache.get("a");  // a used 3 times, b used once.
    cache.put("c", "3");
    check(!cache.contains("b"), "lfu: least frequently used entry evicted");
    check(cache.contains("a"), "lfu: frequently used entry kept (a)");
    check(cache.contains("c"), "lfu: new entry kept (c)");
    check(cache.size() == 2, "lfu: size stays at capacity");
}

void test_lfu_get_bumps_frequency() {
    LfuCache cache(2);
    cache.put("a", "1");
    cache.put("b", "2");
    cache.get("b");  // b used twice, a once; a is now the victim.
    cache.put("c", "3");
    check(!cache.contains("a"), "lfu: untouched entry evicted after a get");
    check(cache.contains("b"), "lfu: entry protected by a get is kept");
}

void test_lfu_put_of_existing_key_counts_as_use() {
    LfuCache cache(2);
    cache.put("a", "1");
    cache.put("b", "2");
    cache.put("a", "10");  // Updating a counts as a use of a.
    cache.put("c", "3");
    check(!cache.contains("b"),
          "lfu: update counts as a use, so b is evicted");
    check(cache.get("a") == std::optional<std::string>("10"),
          "lfu: updated value is kept");
}

void test_lfu_tie_breaks_by_recency() {
    LfuCache cache(2);
    cache.put("a", "1");
    cache.put("b", "2");  // Both used once; a is the older of the two.
    cache.put("c", "3");
    check(!cache.contains("a"),
          "lfu: tied frequencies evict the least recently used");
    check(cache.contains("b"), "lfu: tied frequencies keep the newer entry");
}

void test_striped_parallel_puts_and_gets() {
    constexpr int kThreads = 8;
    constexpr int kKeysPerThread = 1000;
    // Capacity is twice the key count: capacity is split per stripe, and
    // the hash spreads keys unevenly, so a stripe can fill and evict while
    // other stripes still have room. The headroom keeps every stripe below
    // its share, so no entry is evicted and the test checks the locking,
    // not the eviction.
    StripedCache cache(2 * kThreads * kKeysPerThread);

    std::vector<std::thread> workers;
    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([&, t] {
            for (int i = 0; i < kKeysPerThread; ++i) {
                const std::string key =
                    "t" + std::to_string(t) + "-" + std::to_string(i);
                cache.put(key, "v" + std::to_string(i));
            }
        });
    }
    for (auto& worker : workers) {
        worker.join();
    }

    bool all_present = true;
    for (int t = 0; t < kThreads; ++t) {
        for (int i = 0; i < kKeysPerThread; ++i) {
            const std::string key =
                "t" + std::to_string(t) + "-" + std::to_string(i);
            if (cache.get(key) !=
                std::optional<std::string>("v" + std::to_string(i))) {
                all_present = false;
            }
        }
    }
    check(all_present,
          "striped: parallel puts from 8 threads lose no entries");
    check(cache.size() == static_cast<std::size_t>(kThreads * kKeysPerThread),
          "striped: size is exact after parallel puts");

    // Concurrent gets of the same keys from every thread.
    std::vector<std::thread> readers;
    std::vector<bool> ok(kThreads, true);
    for (int t = 0; t < kThreads; ++t) {
        readers.emplace_back([&, t] {
            for (int i = 0; i < kKeysPerThread; ++i) {
                const std::string key =
                    "t" + std::to_string(t) + "-" + std::to_string(i);
                if (cache.get(key) !=
                    std::optional<std::string>("v" + std::to_string(i))) {
                    ok[t] = false;
                }
            }
        });
    }
    for (auto& reader : readers) {
        reader.join();
    }
    bool all_ok = true;
    for (bool value : ok) {
        all_ok = all_ok && value;
    }
    check(all_ok, "striped: concurrent gets return the right values");
}

void test_striped_matches_single_threaded_lru() {
    // A fixed operation sequence, applied to both a one-stripe striped
    // cache and a plain LRU cache. With one stripe the eviction order is
    // identical, so every result must match exactly.
    const std::vector<std::pair<std::string, std::string>> ops = {
        {"a", "1"}, {"b", "2"}, {"c", "3"}, {"a", "10"},
        {"d", "4"}, {"b", "20"}, {"e", "5"}, {"c", "30"},
    };
    StripedCache striped(3, StripedCache::Policy::Lru, 1);
    LruCache plain(3);
    bool matches = true;
    for (const auto& [key, value] : ops) {
        striped.put(key, value);
        plain.put(key, value);
        for (const std::string& probe : {"a", "b", "c", "d", "e"}) {
            if (striped.get(probe) != plain.get(probe)) {
                matches = false;
            }
        }
        if (striped.size() != plain.size()) {
            matches = false;
        }
    }
    check(matches,
          "striped: one stripe returns the same results as the plain LRU");

    // With 16 stripes and a capacity big enough that nothing evicts, the
    // striped cache must also agree with the plain cache on every get.
    StripedCache wide(100, StripedCache::Policy::Lru, 16);
    LruCache plain_wide(100);
    for (const auto& [key, value] : ops) {
        wide.put(key, value);
        plain_wide.put(key, value);
    }
    bool wide_matches = true;
    for (const std::string& probe : {"a", "b", "c", "d", "e"}) {
        if (wide.get(probe) != plain_wide.get(probe)) {
            wide_matches = false;
        }
    }
    check(wide_matches,
          "striped: 16 stripes match plain LRU when nothing evicts");
}

void test_striped_lfu_policy() {
    // One stripe so the LFU eviction order is fully determined.
    StripedCache cache(2, StripedCache::Policy::Lfu, 1);
    cache.put("a", "1");
    cache.put("b", "2");
    cache.get("a");
    cache.get("a");  // a is the frequently used entry.
    cache.put("c", "3");
    check(!cache.contains("b"),
          "striped lfu: least frequently used entry evicted");
    check(cache.contains("a"), "striped lfu: frequently used entry kept");
}

void test_striped_capacity_is_exact() {
    // With one stripe the whole capacity sits in that stripe, so all 100
    // keys fit exactly.
    StripedCache single(100, StripedCache::Policy::Lru, 1);
    for (int i = 0; i < 100; ++i) {
        single.put("key" + std::to_string(i), "v");
    }
    check(single.size() == 100,
          "striped: one stripe holds the full capacity");
    check(single.capacity() == 100, "striped: reported capacity is exact");

    // With 16 stripes the split is per stripe, so a stripe can fill and
    // evict while other stripes have room. The hard guarantee is that the
    // cache never holds more than its total capacity.
    StripedCache cache(100, StripedCache::Policy::Lru, 16);
    for (int i = 0; i < 200; ++i) {
        cache.put("key" + std::to_string(i), "v");
    }
    check(cache.size() <= 100,
          "striped: size never exceeds total capacity");
}

}  // namespace

int main() {
    test_put_get_round_trip();
    test_eviction_of_least_recently_used();
    test_get_refreshes_recency();
    test_update_does_not_evict();
    test_hash_map_collisions();
    test_hash_map_growth();
    test_lfu_evicts_least_frequently_used();
    test_lfu_get_bumps_frequency();
    test_lfu_put_of_existing_key_counts_as_use();
    test_lfu_tie_breaks_by_recency();
    test_striped_parallel_puts_and_gets();
    test_striped_matches_single_threaded_lru();
    test_striped_lfu_policy();
    test_striped_capacity_is_exact();

    if (failures == 0) {
        std::cout << "All tests passed.\n";
        return 0;
    }
    std::cout << failures << " test(s) failed.\n";
    return 1;
}

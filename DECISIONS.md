# Decisions

## 2026-12-03: Project 5 pick — C++ cache server

**Choice:** Build the C++ in-memory LRU/LFU cache server (Option A in the
portfolio plan), not the Java rate limiter library.

**Alternatives considered:** Java rate limiter library (token bucket, sliding
window) with JMH benchmarks.

**Why:** C++ is the language Hriday most wants interview practice in, and a
cache server with a custom hash map and lock striping is the stronger systems
story for Track A interviews.

## 2026-12-04: Milestone 1 — custom hash map design

**Choice:** Open addressing with linear probing, in a header-only template
(`src/hash_map.h`). Keys and values sit in a flat array of slots; each slot
is empty, occupied, or a tombstone left by an erase. Lookups probe linearly
from the home bucket until the key is found or an empty slot is reached.
Tombstones are reused for insertion but do not stop a lookup. The table
doubles when the load factor passes 0.7, keeping probe chains short. The
LRU cache (`src/lru_cache.h`) keeps recency order in a doubly linked list
and indexes keys to list positions in the hash map, so get and put are O(1)
on average. The build is CMake, C++17, with a `cache_core` library target
and a `cache_tests` test target run by ctest.

**Alternatives considered:** Chaining with a linked list per bucket
(simpler erase, but an allocation per entry and worse cache locality);
`std::unordered_map` as the backing store (rejected: the point of the
project is the custom map); a splay tree keyed by recency (O(log n)
operations with no benefit over the list plus map).

**Why:** Open addressing stores entries in one contiguous array, which is
cache-friendly for the hot get/put path, and the doubling growth rule keeps
the average probe length small. Linear probing is the simplest probing
scheme to reason about and to test, including the tombstone behavior that
the tests exercise with a constant hash function.

## 2026-12-04: Milestone 2 — lock striping design

**Choice:** Shard the cache across N stripes (configurable, default 16) in
`src/striped_cache.h`. Each stripe is an independent single-threaded cache
(LRU or LFU, chosen at construction) behind its own `std::mutex`, and a key
is assigned to exactly one stripe by `std::hash`. Total capacity is split
across the stripes as evenly as possible, so the sum of the stripe
capacities is exactly the requested capacity. Eviction is per stripe: a
stripe evicts its own least valuable entry when its share is full. LRU and
LFU share a small `Cache` interface (`src/cache.h`) so the striped cache
and the naive single-mutex baseline (`src/naive_cache.h`) can hold either
policy. LFU (`src/lfu_cache.h`) keeps per-frequency lists with the lowest
non-empty frequency tracked, so eviction is O(1); ties break by recency,
degrading to LRU when all frequencies are equal, and a put of an existing
key counts as a use. The benchmark (`benchmarks/bench.cpp`) runs the same
deterministic 90% get / 10% put workload against the striped cache and the
naive cache and prints throughput for 1, 4, and 8 threads.

**Alternatives considered:** One global mutex around a single cache
(kept as the benchmark baseline: simple and correct, but every thread
serializes on one lock); a global recency/frequency order shared across
stripes (keeps eviction globally exact, but every operation would touch
shared ordering state, which needs a global lock and defeats the striping);
per-bucket locking inside the hash map (finer-grained, but eviction order
still needs a shared structure, and it complicates the map that Milestone 1
kept simple); a lock-free design with atomics (much harder to get right,
and out of scope for this milestone).

**Why:** Per-stripe locking is the standard sharding approach: operations
on different keys take different locks and run in parallel, while each
stripe stays a simple single-threaded cache that the existing tests already
cover. The cost is eviction quality — a stripe can evict an entry that is
more valuable than an entry in another stripe — but with a uniform hash the
stripes hold roughly equal shares, so the loss is small, and the design
keeps the hot path to one hash, one lock, and one O(1) cache operation.
One consequence to know: because capacity is split per stripe and the hash
spreads keys unevenly, a stripe can fill and evict while other stripes
still have room, so the effective capacity can sit below the nominal total
under a skewed key distribution. The tests cover the hard guarantee (size
never exceeds total capacity) rather than assuming every key fits.

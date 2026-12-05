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

## 2026-12-05: Milestone 3 — benchmark interpretation

**Choice:** Report the benchmark as measured on this machine (4 vCPUs,
g++ 13.3, `-O2` Release build) and interpret the numbers as a contention
story, not a claim about the cache algorithm itself.

**What the numbers show:** The workload is 90% gets / 10% puts over a
50,000-key space with the cache pre-filled to capacity, 500,000 operations
per thread, LRU policy, 16 stripes. Three runs of the Release binary:

| Threads | Naive single-mutex | Striped (16) | Speedup |
| ------: | -----------------: | -----------: | ------: |
| 1 | 3,394,212 ops/s | 2,770,855 ops/s | 0.82x |
| 4 | 916,411 ops/s | 2,647,186 ops/s | 2.89x |
| 8 | 605,817 ops/s | 2,560,631 ops/s | 4.23x |

Run-to-run variation was small for the multi-threaded cases: 4-thread
speedup ranged 2.88x-3.13x and 8-thread speedup 3.76x-4.39x across the
three runs; the 1-thread speedup ranged 0.55x-0.85x. The 8-thread case
runs on 4 vCPUs, so it is oversubscribed and its speedup is capped by
scheduling, not by the cache.

**Alternatives considered:** Reporting a single best run (would overstate
the gain); averaging the three runs (hides the spread, and the spread is
the honest signal for the noisy 1-thread case); running only the
multi-threaded cases (would hide the single-threaded cost of striping).

**Why:** The pattern is the point. With one thread, striping is slower:
there is no contention to remove, and the striped path pays an extra hash
and lock acquisition per operation. With 4 threads the naive cache
collapses from about 3.4M to 0.92M ops/s because every thread queues on
one mutex, while the striped cache holds about 2.6M ops/s because most
operations take different locks. At 8 threads the naive cache gets worse
again (0.61M ops/s) while the striped cache stays flat, which is what
removing the single serialization point looks like. The takeaway is that
lock striping buys throughput under contention and costs a little when
there is none, so the right stripe count depends on the expected thread
count, not on a single headline number.

## 2026-12-05: Milestone 3 — profiling findings

**Choice:** Profile with gprof (`-pg` build, `gprof -b`), since `perf`
is not installed on this VM, and report what the profile can and cannot
show.

**What the profile shows:** On the instrumented build, `LruCache::get`
is 58% of sampled CPU time (2.00 s of 3.44 s), across both caches — the
get path is the hotspot, not the locking code and not eviction. The next
largest entry is `key_for`, the benchmark harness function that builds
each key string with `std::to_string`, at 19% of sampled time: nearly a
fifth of the CPU in the benchmark is string formatting in the harness,
not cache work. `LruCache::put` is 6% of sampled time. The call graph
puts the naive workload lambda at 63% of total time and the striped one
at 34%, consistent with the wall-clock gap, but gprof samples only
running threads: it cannot see time threads spend blocked on the mutex.
The wall-clock benchmark numbers, not the profile, are the evidence for
lock contention. What the profile does establish is that once contention
is removed, the remaining cost is the get path itself — the hash lookup
plus the linked-list splice that moves the entry to the front — and the
harness's own key construction.

**Alternatives considered:** Installing `perf` (not available on this
VM without kernel-matching tools packages, and the benchmark does not
need it: the question the profile answers is where CPU time goes, and
gprof answers that); `valgrind --tool=callgrind` (far slower, and the
same sampling answer); adding timers inside the cache (would change the
code being measured and would not separate harness cost from cache
cost as cleanly).

**Why:** The finding points at the next optimization if one is ever
wanted: make gets cheaper (avoid the string key, or keep the recency
list update out of the get path), and fix the harness first, since its
key construction is a fifth of the measured time and inflates every
number equally. No code changes were made on the strength of this
profile: the slice is measurement and documentation, and the numbers
above are the record to measure any future change against.

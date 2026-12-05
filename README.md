# C++ Cache Server

An in-memory LRU/LFU cache server in C++, built around a custom hash map with
lock striping for concurrency. Benchmarks compare the striped design against a
naive single-mutex version, with profiling output explaining each optimization.

## Status

Milestones 1 and 2 are built: the cache core (custom hash map, LRU) and the
concurrency layer (lock striping, LFU, benchmarks). Milestone 3 adds the
benchmark results and profiling writeup below. See
[DECISIONS.md](DECISIONS.md) for the design choices and the interpretation
of the numbers.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
./build/cache_bench
```

The test suite has 42 checks and passes. The benchmark binary runs the same
workload against the striped cache and a naive single-mutex cache and prints
throughput for 1, 4, and 8 threads.

## How it works

- **Custom hash map** (`src/hash_map.h`): open addressing with linear
  probing and tombstones, in one flat array, doubling at load factor 0.7.
  No `std::unordered_map` anywhere: the map is the point of the project.
- **LRU** (`src/lru_cache.h`): a doubly linked list for recency order,
  indexed by the hash map, so get and put are O(1) on average. A get
  moves the entry to the front of the list.
- **LFU** (`src/lfu_cache.h`): per-frequency lists with the lowest
  non-empty frequency tracked, so eviction is O(1). Ties break by recency.
  A put of an existing key counts as a use.
- **Lock striping** (`src/striped_cache.h`): the cache is sharded across
  16 stripes (configurable), each an independent single-threaded cache
  behind its own mutex. A key is assigned to exactly one stripe by
  `std::hash`, so operations on different keys take different locks and
  run in parallel. Total capacity is split across the stripes as evenly as
  possible, and eviction is per stripe. The cost is eviction quality: a
  stripe can evict an entry that is more valuable than an entry in another
  stripe, and under a skewed key distribution a stripe can fill and evict
  while other stripes still have room.
- **Naive baseline** (`src/naive_cache.h`): one cache behind one global
  mutex. Simple and correct, and every thread serializes on the lock.
  It exists so the benchmark measures what striping actually buys.

## Benchmark results

Workload: 90% gets / 10% puts over a 50,000-key space, cache pre-filled
to capacity, 500,000 operations per thread, LRU policy, 16 stripes.
Measured on a 4-vCPU VM with g++ 13.3, `-O2` Release build. The table
below is one run; across three runs the 4-thread speedup ranged
2.88x-3.13x and the 8-thread speedup 3.76x-4.39x, while the 1-thread
speedup ranged 0.55x-0.85x.

| Threads | Naive single-mutex | Striped (16) | Speedup |
| ------: | -----------------: | -----------: | ------: |
| 1 | 3,394,212 ops/s | 2,770,855 ops/s | 0.82x |
| 4 | 916,411 ops/s | 2,647,186 ops/s | 2.89x |
| 8 | 605,817 ops/s | 2,560,631 ops/s | 4.23x |

What the numbers mean:

- **Striping removes the serialization point.** With 4 threads the naive
  cache falls from about 3.4M to 0.92M ops/s because every thread queues
  on one mutex, while the striped cache holds about 2.6M ops/s because
  most operations take different locks. At 8 threads the naive cache gets
  worse again while the striped cache stays flat.
- **Striping costs a little with no contention.** With one thread there is
  nothing to parallelize, and the striped path pays an extra hash and lock
  acquisition per operation, so it runs slower than the naive cache. The
  right stripe count depends on the expected thread count.
- **The 8-thread case is oversubscribed.** It runs 8 threads on 4 vCPUs,
  so its speedup is capped by scheduling, not by the cache.

## Profiling

`perf` is not installed on this VM, so the profile comes from gprof
(`-pg` build, `gprof -b`). Two things to know about reading it: gprof
samples only running threads, so it cannot see time threads spend
blocked on the mutex — the wall-clock numbers above, not the profile,
are the evidence for lock contention. And the instrumented build is
slower than the Release build, so its speedups (1.53x at 4 threads,
2.02x at 8) are not the benchmark numbers.

What the profile shows:

- **`LruCache::get` is the hotspot: 58% of sampled CPU time** (2.00 s of
  3.44 s), across both caches. The get path — hash lookup plus the
  linked-list splice that moves the entry to the front — is where the CPU
  goes once contention is removed, not the locking code and not eviction.
- **The harness itself costs 19%.** `key_for`, which builds each key
  string with `std::to_string`, is the second-largest entry. Nearly a
  fifth of the CPU in the benchmark is string formatting in the harness,
  not cache work.
- **`LruCache::put` is 6% of sampled time.** Puts are 10% of the workload
  and cheaper than their share suggests, because most puts in this
  workload hit existing keys.

The next optimization, if one is ever wanted, is to make gets cheaper
and to fix the harness first, since its key construction inflates every
number equally. No code was changed on the strength of this profile:
these numbers are the baseline to measure any future change against.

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

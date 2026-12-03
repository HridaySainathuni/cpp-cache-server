# C++ Cache Server

An in-memory LRU/LFU cache server in C++, built around a custom hash map with
lock striping for concurrency. Benchmarks compare the striped design against a
naive single-mutex version, with profiling output explaining each optimization.

## Status

In progress. See [DECISIONS.md](DECISIONS.md) for the design choices so far.

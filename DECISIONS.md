# Decisions

## 2026-12-03: Project 5 pick — C++ cache server

**Choice:** Build the C++ in-memory LRU/LFU cache server (Option A in the
portfolio plan), not the Java rate limiter library.

**Alternatives considered:** Java rate limiter library (token bucket, sliding
window) with JMH benchmarks.

**Why:** C++ is the language Hriday most wants interview practice in, and a
cache server with a custom hash map and lock striping is the stronger systems
story for Track A interviews.

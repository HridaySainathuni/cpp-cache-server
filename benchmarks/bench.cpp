// Benchmark: striped cache vs naive single-mutex cache on the same
// workload.
//
// Each thread runs a fixed mix of 90% gets and 10% puts over a 50,000-key
// space, with the cache pre-filled to capacity so the run measures lock
// contention rather than eviction. The same deterministic per-thread
// operation stream is used for both caches, so the only difference is how
// the cache serializes concurrent access. Prints throughput in operations
// per second for each thread count, plus the striped/naive speedup.
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "naive_cache.h"
#include "striped_cache.h"

namespace {

constexpr std::size_t kKeySpace = 50000;
constexpr std::size_t kOpsPerThread = 500000;

std::string key_for(std::size_t index) {
    return "key" + std::to_string(index);
}

// Run the workload against a cache-like object with get/put. Returns the
// elapsed time; the checksum keeps the compiler from discarding the gets.
template <typename CacheT>
double run_workload(CacheT& cache, std::size_t threads) {
    std::vector<std::thread> workers;
    workers.reserve(threads);
    std::vector<std::size_t> checksums(threads, 0);

    const auto start = std::chrono::steady_clock::now();
    for (std::size_t t = 0; t < threads; ++t) {
        workers.emplace_back([&, t] {
            std::mt19937 rng(1234 + static_cast<unsigned>(t));
            std::uniform_int_distribution<std::size_t> key_dist(0,
                                                                kKeySpace - 1);
            std::uniform_int_distribution<int> op_dist(0, 9);
            std::size_t checksum = 0;
            for (std::size_t i = 0; i < kOpsPerThread; ++i) {
                const std::string key = key_for(key_dist(rng));
                if (op_dist(rng) == 0) {
                    cache.put(key, "v" + std::to_string(i));
                } else {
                    auto value = cache.get(key);
                    if (value.has_value()) {
                        checksum += value->size();
                    }
                }
            }
            checksums[t] = checksum;
        });
    }
    for (auto& worker : workers) {
        worker.join();
    }
    const auto end = std::chrono::steady_clock::now();

    std::size_t total_checksum = 0;
    for (std::size_t checksum : checksums) {
        total_checksum += checksum;
    }
    std::printf("  (checksum %zu, to keep the gets honest)\n", total_checksum);
    return std::chrono::duration<double>(end - start).count();
}

}  // namespace

int main() {
    std::printf("cpp-cache-server benchmark\n");
    std::printf("key space %zu, capacity %zu, %zu ops per thread, ",
                kKeySpace, kKeySpace, kOpsPerThread);
    std::printf("90%% gets / 10%% puts, LRU policy, 16 stripes\n\n");

    for (std::size_t threads : {1, 4, 8}) {
        const std::size_t total_ops = threads * kOpsPerThread;

        NaiveCache naive(kKeySpace, NaiveCache::Policy::Lru);
        for (std::size_t i = 0; i < kKeySpace; ++i) {
            naive.put(key_for(i), "v0");
        }
        const double naive_seconds = run_workload(naive, threads);
        const double naive_ops =
            static_cast<double>(total_ops) / naive_seconds;

        StripedCache striped(kKeySpace, StripedCache::Policy::Lru, 16);
        for (std::size_t i = 0; i < kKeySpace; ++i) {
            striped.put(key_for(i), "v0");
        }
        const double striped_seconds = run_workload(striped, threads);
        const double striped_ops =
            static_cast<double>(total_ops) / striped_seconds;

        std::printf("%zu thread(s), %zu ops:\n", threads, total_ops);
        std::printf("  naive single-mutex: %10.0f ops/s (%.3f s)\n",
                    naive_ops, naive_seconds);
        std::printf("  striped (16):       %10.0f ops/s (%.3f s)\n",
                    striped_ops, striped_seconds);
        std::printf("  speedup: %.2fx\n\n", striped_ops / naive_ops);
    }
    return 0;
}

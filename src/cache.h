// Common interface for the single-threaded cache implementations (LRU,
// LFU). The striped cache and the naive single-mutex cache both hold a
// Cache behind a lock; the implementations themselves are not thread-safe.
#pragma once

#include <cstddef>
#include <optional>
#include <string>

class Cache {
public:
    virtual ~Cache() = default;

    virtual std::optional<std::string> get(const std::string& key) = 0;
    virtual void put(const std::string& key, const std::string& value) = 0;
    virtual bool contains(const std::string& key) const = 0;
    virtual std::size_t size() const = 0;
    virtual std::size_t capacity() const = 0;
};

cmake_minimum_required(VERSION 3.16)
project(cpp-cache-server CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Threads REQUIRED)

add_library(cache_core
  src/lru_cache.cpp
  src/lfu_cache.cpp
)
target_include_directories(cache_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(cache_core PUBLIC Threads::Threads)

enable_testing()

add_executable(cache_tests
  tests/cache_tests.cpp
)
target_link_libraries(cache_tests PRIVATE cache_core)
add_test(NAME cache_tests COMMAND cache_tests)

add_executable(cache_bench
  benchmarks/bench.cpp
)
target_link_libraries(cache_bench PRIVATE cache_core)

#pragma once
#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace wz {

// Calls f(0) to f(n - 1) on several threads and waits for all of them. f must not throw.
template <class F> void parallel(size_t n, F&& f) {
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t i; (i = next++) < n;) f(i);
    };
    std::vector<std::thread> threads;
    for (size_t i = 1; i < std::min({n, size_t(8), size_t(std::max(1u, std::thread::hardware_concurrency()))}); ++i) threads.emplace_back(work);
    work();
    for (std::thread& t : threads) t.join();
}

} // namespace wz

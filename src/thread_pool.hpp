#pragma once
#include <algorithm>
#include <atomic>
#include <barrier>
#include <cstddef>
#include <memory>
#include <thread>
#include <type_traits>
#include <vector>

// Worker threads for data-parallel loops, started once and reused. The calling thread
// works alongside them, so a pool of N threads starts N - 1 workers. Not for use by
// several threads at once.
class ThreadPool {
public:
    explicit ThreadPool(unsigned threads = std::thread::hardware_concurrency())
        : threads_(std::max(threads, 1u)), sync_(threads_) {
        workers_.reserve(threads_ - 1);
        for (unsigned i = 1; i < threads_; ++i)
            workers_.emplace_back([this] { work(); });
    }

    ~ThreadPool() {
        stopping_ = true;
        if (!workers_.empty())
            sync_.arrive_and_wait();   // the workers see stopping_ and return
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    unsigned size() const { return threads_; }

    // Calls body(begin, end) for chunks that together cover [0, count) once, spread over
    // the threads, and returns when they are all done. The body must not throw.
    template <class Body>
    void parallelFor(std::size_t count, Body&& body) {
        if (workers_.empty()) {
            body(std::size_t{0}, count);
            return;
        }
        body_ = const_cast<void*>(static_cast<const void*>(std::addressof(body)));
        run_ = [](void* b, std::size_t begin, std::size_t end) {
            (*static_cast<std::remove_reference_t<Body>*>(b))(begin, end);
        };
        count_ = count;
        chunk_ = std::max<std::size_t>(1, count / (std::size_t{threads_} * 8));   // several per thread, for balance
        next_.store(0, std::memory_order_relaxed);

        sync_.arrive_and_wait();   // start: the workers take on the loop
        runChunks();
        sync_.arrive_and_wait();   // finish: nobody uses the body any more
    }

private:
    void work() {
        for (;;) {
            sync_.arrive_and_wait();
            if (stopping_)
                return;
            runChunks();
            sync_.arrive_and_wait();
        }
    }

    void runChunks() {
        for (std::size_t begin; (begin = next_.fetch_add(chunk_, std::memory_order_relaxed)) < count_;)
            run_(body_, begin, std::min(begin + chunk_, count_));
    }

    const unsigned threads_;
    std::barrier<> sync_;                 // workers and the caller meet here before and after a loop
    std::vector<std::jthread> workers_;   // after sync_: joined before it goes away

    // The current loop. Written before the start barrier, so the workers see it.
    void* body_ = nullptr;
    void (*run_)(void*, std::size_t, std::size_t) = nullptr;
    std::size_t count_ = 0, chunk_ = 1;
    std::atomic<std::size_t> next_{0};
    bool stopping_ = false;
};

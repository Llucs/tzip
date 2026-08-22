/*
   TZIP — Turbo ZIP. Header-only, zero-dependency lossless compression
   library and archive format for C++26.
   Copyright (c) Llucs. All rights reserved.

   BSD 2-Clause License (http://www.opensource.org/licenses/bsd-license.php)

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are
   met:

       * Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
       * Redistributions in binary form must reproduce the above
   copyright notice, this list of conditions and the following disclaimer
   in the documentation and/or other materials provided with the
   distribution.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
   A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
   OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
   SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
   DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
   THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
   (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - TZIP source repository : https://github.com/Llucs/tzip
*/

#ifndef TZIP_DETAIL_THREAD_POOL_HPP
#define TZIP_DETAIL_THREAD_POOL_HPP

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "error.hpp"

namespace tzip {

// A minimal thread pool for block-parallel compression and decompression.
// Blocks are independent LZ77/Huffman units by design (each carries its own
// header, CRC-32 and end-of-block marker), so there is no shared state
// between jobs and no wire-format change: output is reassembled in the
// original block order before being written or read back.

class thread_pool {
  public:
    // workers == 0 means "hardware_concurrency", clamped to at least 1.
    // The pool is disabled (all work runs inline) when workers == 1.
    explicit thread_pool(std::uint32_t workers = 0) {
        std::uint32_t n = workers;
        if (n == 0) {
            n = std::max<std::uint32_t>(1u, std::thread::hardware_concurrency());
        }
        if (n <= 1) {
            return;
        }
        for (std::uint32_t i = 0; i < n; ++i) {
            workers_.emplace_back([this] { worker_loop(); });
        }
    }

    thread_pool(const thread_pool &) = delete;
    thread_pool &operator=(const thread_pool &) = delete;
    thread_pool(thread_pool &&) = delete;
    thread_pool &operator=(thread_pool &&) = delete;

    ~thread_pool() {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            stop_ = true;
        }
        cv_.notify_all();
        for (auto &w : workers_) {
            if (w.joinable()) {
                w.join();
            }
        }
    }

    [[nodiscard]] bool enabled() const noexcept {
        return !workers_.empty();
    }

    [[nodiscard]] std::uint32_t worker_count() const noexcept {
        return static_cast<std::uint32_t>(workers_.size());
    }

    // Submit a task and obtain a future for its result. Safe to call from any
    // thread; tasks may complete in any order but futures are delivered in
    // submission order (the caller reassembles output sequentially).
    template <typename F>
    auto submit(F &&task) -> std::future<std::invoke_result_t<F>> {
        using R = std::invoke_result_t<F>;
        auto fn = std::make_shared<std::packaged_task<R()>>(std::forward<F>(task));
        std::future<R> future = fn->get_future();
        {
            std::lock_guard<std::mutex> lock(mtx_);
            tasks_.push_back([fn] { (*fn)(); });
        }
        cv_.notify_one();
        return future;
    }

    // Wait for every submitted task to finish (blocking).
    void drain() {
        std::unique_lock<std::mutex> lock(mtx_);
        done_cv_.wait(lock, [this] { return tasks_.empty() && running_ == 0; });
    }

  private:
    void worker_loop() {
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mtx_);
                cv_.wait(lock, [this] { return stop_ || !tasks_.empty(); });
                if (stop_ && tasks_.empty()) {
                    return;
                }
                task = std::move(tasks_.front());
                tasks_.pop_front();
                ++running_;
            }
            task();
            {
                std::lock_guard<std::mutex> lock(mtx_);
                --running_;
            }
            done_cv_.notify_all();
        }
    }

    std::vector<std::thread> workers_{};
    std::mutex mtx_{};
    std::condition_variable cv_{};
    std::condition_variable done_cv_{};
    std::deque<std::function<void()>> tasks_{};
    std::uint32_t running_{0};
    bool stop_{false};
};

// Compute the effective worker count for a given settings parallelism value.
// parallelism == 0 resolves to hardware_concurrency, 1 disables parallelism,
// and any larger value pins the pool to that many workers.
inline std::uint32_t effective_parallelism(std::uint32_t parallelism) noexcept {
    if (parallelism == 0) {
        return std::max<std::uint32_t>(1u, std::thread::hardware_concurrency());
    }
    return parallelism;
}

} // namespace tzip

#endif // TZIP_DETAIL_THREAD_POOL_HPP

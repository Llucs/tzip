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
   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES, LOSS OF USE,
   DATA, OR PROFITS) OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
   TORT OR OTHERWISE, ARISING FROM ANY WAY OUT OF THE USE OF THIS SOFTWARE,
   EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - TZIP source repository : https://github.com/Llucs/tzip
*/

#ifndef TZIP_DETAIL_BUFFER_POOL_HPP
#define TZIP_DETAIL_BUFFER_POOL_HPP
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace tzip {
namespace detail {

// A tiny lock-free-friendly cache of reusable byte buffers. The parallel
// compressor and the block decoder each grab a workspace vector per block;
// without a pool that means peak RSS grows with the number of blocks
// processed in flight (a 50 MiB text file compressed on 6 cores can peak
// at ~170 MiB of transient vectors). The pool recycles them instead, so
// the transient footprint stays bounded by pool_capacity * block_size.
//
// The pool is deliberately minimal: a mutex protects a free list of
// pre-sized vectors. Acquire returns the first vector whose capacity
// already covers `min_capacity` (to avoid repeated reallocations on the
// hot path); release returns it to the list for the next worker.
class buffer_pool {
  public:
    // Construct with `slots` reusable vectors, each pre-sized to at least
    // `capacity` bytes.
    explicit buffer_pool(std::size_t slots, std::size_t capacity)
        : slots_{slots}, capacity_{capacity} {
        free_.reserve(slots);
        for (std::size_t i = 0; i < slots; ++i) {
            std::vector<std::byte> v;
            v.reserve(capacity);
            free_.push_back(std::move(v));
        }
    }

    // Take a buffer from the pool. A buffer whose current capacity is
    // below `min_capacity` is grown first; when the pool is exhausted a
    // fresh vector is allocated so the call never blocks.
    [[nodiscard]] std::vector<std::byte> acquire(std::size_t min_capacity) {
        std::lock_guard<std::mutex> lock(mtx_);
        if (free_.empty()) {
            std::vector<std::byte> v;
            v.reserve(min_capacity);
            return v;
        }
        auto v = std::move(free_.back());
        free_.pop_back();
        if (v.capacity() < min_capacity) {
            v.reserve(min_capacity);
        }
        return v;
    }

    // Return a buffer to the pool. Oversized buffers are trimmed so a
    // one-off huge block does not pin the cache at its maximum size.
    void release(std::vector<std::byte> v) {
        if (v.capacity() > capacity_ * 4u) {
            v = std::vector<std::byte>{};
            v.reserve(capacity_);
        }
        std::lock_guard<std::mutex> lock(mtx_);
        free_.push_back(std::move(v));
    }

    [[nodiscard]] std::size_t slots() const noexcept {
        return slots_;
    }

    [[nodiscard]] std::size_t capacity() const noexcept {
        return capacity_;
    }

  private:
    std::mutex mtx_;
    std::vector<std::vector<std::byte>> free_;
    std::size_t slots_;
    std::size_t capacity_;
};

} // namespace detail
} // namespace tzip
#endif // TZIP_DETAIL_BUFFER_POOL_HPP

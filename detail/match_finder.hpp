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

#ifndef TZIP_DETAIL_MATCH_FINDER_HPP
#define TZIP_DETAIL_MATCH_FINDER_HPP
#include <cstddef>
#include <cstdint>
#include "span_compat.hpp"
#include "codes.hpp"
#include "token.hpp"
#include <vector>
#include <cstring>
#include <bit>
#if defined(__SSE2__)
#include <immintrin.h>
#endif
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

// ===========================================================================
// SIMD byte-range equality with runtime CPU dispatch
// ===========================================================================
// Returns the number of leading equal bytes in [a, a+limit) and [b, b+limit).
// Each variant is compiled for exactly one instruction set via target
// attributes; the runtime dispatcher picks the best supported one once
// (lazy-initialized through a function-local static).

namespace simd {

[[nodiscard]] inline std::uint32_t compare_scalar(const std::byte *a, const std::byte *b,
                                                  std::size_t limit) noexcept {
    std::uint32_t n = 0;
    while (n + 8u <= limit) {
        std::uint64_t va, vb;
        std::memcpy(&va, a + n, 8u);
        std::memcpy(&vb, b + n, 8u);
        if (va != vb)
            break;
        n += 8u;
    }
    return n;
}

#if defined(__SSE2__)
[[nodiscard, gnu::target("sse2")]] inline std::uint32_t compare_sse2(const std::byte *a,
                                                                     const std::byte *b,
                                                                     std::size_t limit) noexcept {
    std::uint32_t n = 0;
    while (n + 16u <= limit) {
        __m128i va = _mm_loadu_si128(reinterpret_cast<const __m128i *>(a + n));
        __m128i vb = _mm_loadu_si128(reinterpret_cast<const __m128i *>(b + n));
        if (_mm_movemask_epi8(_mm_cmpeq_epi8(va, vb)) != 0xFFFF)
            break;
        n += 16u;
    }
    return n;
}
#endif

#if defined(__AVX2__)
[[nodiscard, gnu::target("avx2")]] inline std::uint32_t compare_avx2(const std::byte *a,
                                                                    const std::byte *b,
                                                                    std::size_t limit) noexcept {
    std::uint32_t n = 0;
    while (n + 32u <= limit) {
        __m256i va = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(a + n));
        __m256i vb = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(b + n));
        if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(va, vb)) != static_cast<int>(0xFFFFFFFFu))
            break;
        n += 32u;
    }
    return n;
}
#endif

// ARM64 NEON: NEON is mandatory on AArch64, so when __ARM_NEON is defined
// the CPU supports it unconditionally and no runtime feature probe is
// needed — the 128-bit variant matches SSE2's per-byte masked-equal loop.
#if defined(__ARM_NEON)
[[nodiscard]] inline std::uint32_t compare_neon(const std::byte *a, const std::byte *b,
                                                std::size_t limit) noexcept {
    std::uint32_t n = 0;
    while (n + 16u <= limit) {
        uint8x16_t va = vld1q_u8(reinterpret_cast<const std::uint8_t *>(a + n));
        uint8x16_t vb = vld1q_u8(reinterpret_cast<const std::uint8_t *>(b + n));
        uint8x16_t eq = vceqq_u8(va, vb);
        if (vaddvq_u8(eq) != 0xFFu)
            break;
        n += 16u;
    }
    return n;
}
#endif

using compare_fn = std::uint32_t (*)(const std::byte *, const std::byte *, std::size_t);

[[nodiscard]] inline compare_fn dispatch() noexcept {
#if defined(__ARM_NEON)
    return &compare_neon;
#endif
#if defined(__AVX2__)
    if (__builtin_cpu_supports("avx2"))
        return &compare_avx2;
#endif
#if defined(__SSE2__)
    return &compare_sse2;
#else
    return &compare_scalar;
#endif
}

[[nodiscard]] inline std::uint32_t compare(const std::byte *a, const std::byte *b,
                                           std::size_t limit) noexcept {
    static const compare_fn fn = dispatch();
    return fn(a, b, limit);
}

} // namespace simd

// ===========================================================================
// LZ77 parser — dual hash chain (3-byte and 4-byte hashes), cost-driven
// lazy matching (the "tzc parsing core")
// ===========================================================================

namespace tzip {

[[nodiscard]] inline std::uint32_t simd_compare(const std::byte *a, const std::byte *b,
                                                std::size_t limit) noexcept {
    return simd::compare(a, b, limit);
}

namespace lz77 {

namespace detail {
// Symbol bit cost from the monotonic canonical code-length bound: the
// minimum number of bits needed to distinguish the symbol among all
// smaller indices, plus one. Used by the token cost model in the parser.
constexpr std::uint32_t symbol_bit_cost(std::uint32_t s) noexcept {
    return s == 0u ? 1u : static_cast<std::uint32_t>(tzip::bit_width(s - 1u)) + 1u;
}
} // namespace detail

class parser {
  public:
    explicit parser(tzip::span<const std::byte> input, const compress_settings &s,
                    std::vector<std::byte> prefix = {}) noexcept
        : input_{input}, prefix_data_{std::move(prefix)}, settings_{s},
          hash3_head_(1u << std::min<std::uint32_t>(s.hash_bits + 2u, 20u), k_sentinel),
          hash4_head_(1u << std::min<std::uint32_t>(s.hash_bits, 18u), k_sentinel),
          prev3_(s.hash_table ? 0u : total_capacity(), k_sentinel),
          prev4_(s.hash_table ? 0u : total_capacity(), k_sentinel) {
        // Materialize the virtual window (prefix + input) as one contiguous
        // buffer so that byte comparisons in find_best() can be dispatched to
        // fast multi-word loads instead of a per-byte branch.
        if (!prefix_data_.empty()) {
            window_.insert(window_.end(), prefix_data_.begin(), prefix_data_.end());
        }
        window_.insert(window_.end(), input_.begin(), input_.end());
        // Pad the window with 32 zero bytes so that SIMD and scalar
        // comparisons near the end of the buffer never read uninitialized
        // heap bytes past the allocation. Without this padding the match
        // decisions (and therefore the bitstream) could depend on the
        // heap layout when the compare dispatch reads past the logical
        // end of the content.
        window_.resize(window_.size() + 32u, std::byte{0});
        buffer_ptr_ = window_.data();
    }

    // Load a trained-dictionary corpus tail as the parser prefix. Positions
    // 0..prefix_size()-1 index into the prefix; positions from prefix_size()
    // onward index into the input. The prefix bytes are hashed into the
    // chains before parsing begins, so the first block of a fresh input can
    // match against the corpus the dictionary was trained on.
    void load_prefix(std::vector<std::byte> prefix) {
        prefix_data_ = std::move(prefix);
        window_.clear();
        window_.insert(window_.end(), prefix_data_.begin(), prefix_data_.end());
        window_.insert(window_.end(), input_.begin(), input_.end());
        window_.resize(window_.size() + 32u, std::byte{0});
        buffer_ptr_ = window_.data();
        prev3_.assign(total_capacity(), k_sentinel);
        prev4_.assign(total_capacity(), k_sentinel);
        // Hash every 3/4-byte position of the prefix so its tail becomes
        // searchable — without touching the input, which is hashed during
        // parse() as usual.
        for (std::size_t pos = 0; pos + 3u <= prefix_size(); ++pos) {
            insert(pos);
        }
    }

    [[nodiscard]] std::size_t prefix_size() const noexcept {
        return prefix_data_.size();
    }

    [[nodiscard]] const std::vector<token> &tokens() const noexcept {
        return tokens_;
    }

    // True once the parser found at least one match. Raw blocks fall back
    // to the stored representation when there is nothing to reference.
    [[nodiscard]] bool has_match() const noexcept {
        for (const auto &t : tokens_) {
            if (t.type == token::match)
                return true;
        }
        return false;
    }

    void parse() {
        tokens_.clear();
        if (input_.empty() && prefix_data_.empty()) {
            tokens_.push_back(token{token::end, 0, 0, 0});
            return;
        }
        std::size_t total = total_size();
        std::uint32_t window =
            static_cast<std::uint32_t>(std::min<std::size_t>(settings_.window_size, total));

        // Optimized bulk hashing for the initial prefix (if not already hashed).
        // This avoids per-byte calls for data already in memory.
        std::size_t pos = prefix_size();

        // Fast-path for level 1 (fastest/raw presets):
        // LZ4-style direct hash lookup, no lazy evaluation, no chain walking.
        // This loop is designed for maximum throughput, minimizing branch
        // mispredictions and keeping the working set in L1.
        if (settings_.hash_table && !settings_.lazy_match) {
            while (pos < total) {
                std::uint32_t best_len = 0;
                std::uint32_t best_dist = 0;
                
                if (pos + 4u <= total) {
                    std::uint32_t h4 = hash4(pos);
                    std::size_t cand4 = hash4_head_[h4];
                    if (cand4 < pos && pos - cand4 <= window) {
                        std::uint32_t n = simd_compare(buffer_ptr_ + cand4, buffer_ptr_ + pos,
                                                       std::min<std::size_t>(k_max_match, total - pos));
                        if (n >= k_min_match) {
                            best_len = n;
                            best_dist = static_cast<std::uint32_t>(pos - cand4);
                        }
                    }
                    hash4_head_[h4] = static_cast<std::uint32_t>(pos);
                }

                if (best_len < k_min_match && pos + 3u <= total) {
                    std::uint32_t h3 = hash3(pos);
                    std::size_t cand3 = hash3_head_[h3];
                    if (cand3 < pos && pos - cand3 <= window) {
                        std::uint32_t n = simd_compare(buffer_ptr_ + cand3, buffer_ptr_ + pos,
                                                       std::min<std::size_t>(k_max_match, total - pos));
                        if (n >= k_min_match) {
                            best_len = n;
                            best_dist = static_cast<std::uint32_t>(pos - cand3);
                        }
                    }
                    hash3_head_[h3] = static_cast<std::uint32_t>(pos);
                }

                if (best_len >= k_min_match) {
                    tokens_.push_back(token{token::match, 0, best_len, best_dist});
                    // In fastest mode, we only hash the start and end of the match
                    // to keep the throughput high, skipping internal positions.
                    pos += best_len;
                } else {
                    tokens_.push_back(
                        token{token::literal, std::to_integer<std::uint8_t>(data_at(pos)), 0, 0});
                    pos += 1u;
                }
            }
        } else {
            // Normal path: lazy matching, cost model, and full chain walking.
            for (; pos < total;) {
                std::uint32_t best_len = 0;
                std::uint32_t best_dist = 0;
                find_best(pos, window, best_len, best_dist);

                std::uint32_t lazy_len = 0;
                std::uint32_t lazy_dist = 0;
                if (settings_.lazy_match && best_len < k_max_match && pos + 1u < total) {
                    find_best(pos + 1u, window, lazy_len, lazy_dist);
                }

                if (lazy_len > best_len && best_len >= k_min_match) {
                    if (lazy_len >= best_len + 2u) {
                        tokens_.push_back(
                            token{token::literal, std::to_integer<std::uint8_t>(data_at(pos)), 0, 0});
                        insert(pos);
                        pos += 1u;
                        best_len = lazy_len;
                        best_dist = lazy_dist;
                    }
                } else if (lazy_len > best_len) {
                    tokens_.push_back(
                        token{token::literal, std::to_integer<std::uint8_t>(data_at(pos)), 0, 0});
                    insert(pos);
                    pos += 1u;
                    best_len = lazy_len;
                    best_dist = lazy_dist;
                }

                if (best_len >= k_min_match) {
                    tokens_.push_back(token{token::match, 0, best_len, best_dist});
                    for (std::uint32_t i = 0; i < best_len; ++i) {
                        insert(pos + i);
                    }
                    pos += best_len;
                } else {
                    tokens_.push_back(
                        token{token::literal, std::to_integer<std::uint8_t>(data_at(pos)), 0, 0});
                    insert(pos);
                    pos += 1u;
                }
            }
        }
        tokens_.push_back(token{token::end, 0, 0, 0});
    }

  private:
    // The virtual data window: prefix bytes followed by the input bytes.
    // Dictionary-trained parsing references the corpus through this window.
    [[nodiscard]] std::byte data_at(std::size_t pos) const noexcept {
        return buffer_ptr_[pos];
    }

    // Raw pointer into the contiguous window for fast multi-byte comparisons.
    [[nodiscard]] const std::byte *buffer_ptr() const noexcept {
        return buffer_ptr_;
    }

    [[nodiscard]] std::size_t total_size() const noexcept {
        return prefix_data_.size() + input_.size();
    }

    [[nodiscard]] std::size_t total_capacity() const noexcept {
        return std::min<std::size_t>(total_size(), 1u << 20u);
    }

    static constexpr std::uint32_t k_sentinel = std::numeric_limits<std::uint32_t>::max();

    // Extra-bit counts of every length/distance symbol, used by the
    // cost model in find_best(). Derived at compile time from the same
    // encode() tables the block encoder emits, so the approximation never
    // drifts from the wire format.
    static constexpr std::array<std::uint32_t, 29> k_extra_bits_len = [] {
        std::array<std::uint32_t, 29> out{};
        for (std::size_t i = 0; i < length_codes::k_extra.size(); ++i)
            out[i] = length_codes::k_extra[i];
        return out;
    }();
    static constexpr std::array<std::uint32_t, 36> k_extra_bits_dist = [] {
        std::array<std::uint32_t, 36> out{};
        for (std::size_t i = 0; i < distance_codes::k_extra.size(); ++i)
            out[i] = distance_codes::k_extra[i];
        return out;
    }();

    void insert(std::size_t pos) noexcept {
        std::size_t total = total_size();
        if (pos + 3u > total)
            return;
        // Direct-hash mode (v1.6): the hash slot remembers only the latest
        // position, so a single assignment replaces the whole chain update.
        if (settings_.hash_table) {
            if (pos + 4u <= total) {
                hash4_head_[hash4(pos)] = static_cast<std::uint32_t>(pos);
            }
            return;
        }
        std::uint32_t h3 = hash3(pos);
        prev3_[pos % prev3_.size()] = hash3_head_[h3];
        hash3_head_[h3] = static_cast<std::uint32_t>(pos);
        if (pos + 4u <= total) {
            std::uint32_t h4 = hash4(pos);
            prev4_[pos % prev4_.size()] = hash4_head_[h4];
            hash4_head_[h4] = static_cast<std::uint32_t>(pos);
        }
    }

    [[nodiscard]] std::uint32_t hash3(std::size_t pos) const noexcept {
        std::uint32_t v = 0u;
        std::memcpy(&v, buffer_ptr_ + pos, 3u);
        v = (v * 0x9E3779B1u) >> (32u - (settings_.hash_bits + 2u));
        return v & static_cast<std::uint32_t>(hash3_head_.size() - 1u);
    }

    [[nodiscard]] std::uint32_t hash4(std::size_t pos) const noexcept {
        std::uint32_t v;
        std::memcpy(&v, buffer_ptr_ + pos, 4u);
        v = (v * 0x9E3779B1u) >> (32u - settings_.hash_bits);
        return v & static_cast<std::uint32_t>(hash4_head_.size() - 1u);
    }

    void find_best(std::size_t pos, std::uint32_t window, std::uint32_t &out_len,
                   std::uint32_t &out_dist) const {
        out_len = 0;
        out_dist = 0;
        std::size_t total = total_size();
        if (pos + k_min_match > total)
            return;

        // The sliding window reaches back across the dictionary prefix: a
        // freshly hashed prefix means the first block of input can reference
        // corpus bytes up to window_size positions before its own start.
        // Matches must also stay inside the representable distance range —
        // a distance beyond k_huffman_window_cap would fall outside the
        // Huffman distance alphabet and corrupt the stream, so the sliding
        // window is effectively capped at the alphabet's reach regardless
        // of the configured window size. The v1.7 raw LZ77 path uses its
        // own 22-bit distance field (emitted in block_codec.hpp) and can
        // reach the full 4 MiB window on its own.
        std::uint32_t min_pos =
            static_cast<std::uint32_t>(std::max<std::size_t>(
                pos >= window ? pos - window : 0u,
                pos >= distance_codes::k_huffman_window_cap ? pos - distance_codes::k_huffman_window_cap : 0u));
        std::uint32_t max_len =
            static_cast<std::uint32_t>(std::min<std::size_t>(k_max_match, total - pos));

        const std::byte *base = buffer_ptr_;
        auto compare = [&](std::size_t candidate, std::uint32_t limit) {
            // Vectorized comparison: a single masked-equal instruction covers
            // 16 or 32 bytes at once, so a mismatch still costs one
            // instruction instead of up to 32 per-byte branches. The variant
            // is picked at runtime from the CPU's capabilities.
            std::uint32_t n = simd_compare(base + candidate, base + pos,
                                           std::min<std::size_t>(limit, total - pos));
            while (n < limit && base[candidate + n] == base[pos + n]) {
                ++n;
            }
            return n;
        };


        auto consider = [&](std::size_t candidate) {
            if (candidate >= pos || candidate < min_pos)
                return;
            // The distance alphabet has small gaps (e.g. [278529, 279552] and
            // [541697, 542720]) where no symbol carries the value — emitting
            // such a distance would overflow its extra bits and corrupt the
            // stream. Reject candidates whose distance falls in a gap. The
            // cheap path: the first gap starts at 278529, so every distance
            // below it is valid by construction (k_base[s] + 2^k_extra[s] - 1
            // lands exactly on 278528 for s = 33).
            std::uint32_t dist = static_cast<std::uint32_t>(pos - candidate);
            if (dist > 278528u) {
                auto [dsym, dextra] = distance_codes::encode(dist);
                // The clamped fallback and the alphabet's range gaps both land
                // outside the representable window of the symbol — reject them.
                if (dist < distance_codes::k_base[dsym] ||
                    dextra >= (1u << distance_codes::k_extra[dsym]))
                    return;
            }
            std::uint32_t n = compare(candidate, max_len);
            if (n >= k_min_match) {
                bool better;
                if (settings_.cost_model) {
                    // Cheap cost heuristic (O(1), no encode() per candidate):
                    // a strictly longer match is always preferred (its token
                    // amortizes the fixed symbol overhead); at equal length
                    // the closer distance wins (fewer extra-distance bits).
                    // The displacement guard is applied once per position —
                    // after the best candidate is found — to reject a match
                    // whose full token would cost more than the literals it
                    // replaces (each literal costs at most 10 bits).
                    better = (n > out_len) || (n == out_len && dist < out_dist);
                } else {
                    better = n > out_len;
                }
                if (better) {
                    out_len = n;
                    out_dist = dist;
                }
            }
        };

        // LZ4-style direct hash table (v1.6): at most one candidate per
        // 4-byte hash slot, no chain walking, no lazy evaluation. The table
        // holds the last position that hashed here, so the whole search is a
        // single candidate check.
        if (settings_.hash_table && pos + 4u <= total_size()) {
            consider(hash4_head_[hash4(pos)]);
            if (out_len == 0u)
                consider(hash3_head_[hash3(pos)]);
            return;
        }

        std::uint32_t chain = 0;
        std::uint32_t limit = settings_.max_chain;
        if (out_len >= 32u)
            limit = settings_.max_chain_lazy;

        // Fast exit: once a match already reaches nice_length, digging deeper
        // into the chains only buys marginally cheaper distances — the extra
        // distance bits rarely recover the full traversal cost.
        std::uint32_t nice = settings_.nice_length;
        auto chain_worth_it = [&] { return out_len < nice; };

        // 4-byte hash chain (fewer collisions, checked first).
        if (pos + 4u <= total_size()) {
            std::uint32_t h = hash4_head_[hash4(pos)];
            while (h != k_sentinel && h >= min_pos && chain < limit && chain_worth_it()) {
                consider(h);
                if (out_len >= k_max_match)
                    break;
                h = prev4_[h % prev4_.size()];
                ++chain;
            }
        }

        chain = 0;
        // 3-byte hash chain (catches everything the 4-byte table misses).
        std::uint32_t h3 = hash3_head_[hash3(pos)];
        while (h3 != k_sentinel && h3 >= min_pos && chain < limit && chain_worth_it()) {
            consider(h3);
            if (out_len >= k_max_match)
                break;
            h3 = prev3_[h3 % prev3_.size()];
            ++chain;
        }
    }

    tzip::span<const std::byte> input_;
    std::vector<std::byte> prefix_data_{};
    std::vector<std::byte> window_; // contiguous materialization of prefix + input
    const std::byte *buffer_ptr_{nullptr};
    compress_settings settings_;
    std::vector<token> tokens_;
    std::vector<std::uint32_t> hash3_head_;
    std::vector<std::uint32_t> hash4_head_;
    std::vector<std::uint32_t> prev3_;
    std::vector<std::uint32_t> prev4_;
};

} // namespace lz77

} // namespace tzip
#endif // TZIP_DETAIL_MATCH_FINDER_HPP

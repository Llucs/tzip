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

#ifndef TZIP_DETAIL_PROBE_HPP
#define TZIP_DETAIL_PROBE_HPP

#include <cstddef>
#include <cstdint>
#include "span_compat.hpp"

#include "strategy.hpp"

namespace tzip {

// ===========================================================================
// Fast incompressible-data probe
// ===========================================================================
// Before committing to a full LZ77 parse, block_encoder can reject blocks
// whose redundancy is provably too low to beat a stored block. The probe
// scans four sample regions spread across the block (so a compressed header
// at the front of a container does not masquerade as compressible data) and
// measures the hash-collision rate of 4-byte signatures in the same hash
// space the parser would use. Random bytes collide at roughly 1/2^hash_bits
// per sample pair while repetitive or text-like data collides orders of
// magnitude more often.
//
// A block is declared incompressible only when BOTH conditions hold:
//   1. the average byte-variety per sample region is high (near 256 unique
//      values per 256-byte window, i.e. the distribution is nearly flat),
//   2. the match-rate scan finds almost no collisions.
//
// Both conditions must fire because high variety alone is common in text
// (many distinct bytes) and a low collision rate alone could happen in
// small structured data. The combined threshold is deliberately
// conservative: a false positive stores a compressible block (ratio loss,
// no corruption, same wire format), so the bar is set high.
//
// Resulting blocks use the existing stored-block encoding (type byte + raw
// payload), so the wire format is unchanged and every reader decodes the
// block exactly as before.

namespace probe {

// Cheap variety estimate over a window: count of distinct byte values in
// 8 buckets of the 0..255 space, averaged. Fully compressible data
// (repetition) scores low; near-random data scores close to 256.
inline std::uint32_t byte_variety(tzip::span<const std::byte> data) noexcept {
    bool seen[256]{};
    for (const auto &b : data) {
        seen[std::to_integer<std::uint8_t>(b)] = true;
    }
    std::uint32_t count = 0;
    for (bool s : seen) {
        count += s ? 1u : 0u;
    }
    return count;
}

// Collision rate of 4-byte multiplicative hashes over the sample region.
// For truly random data this hovers around 1 / 2^bits; structured or
// repetitive data is far higher.
inline std::uint32_t hash_collisions(tzip::span<const std::byte> data,
                                     std::uint32_t hash_bits) noexcept {
    const std::uint32_t shift = 32u - hash_bits;
    std::uint32_t collisions = 0;
    std::uint32_t prev = 0;
    std::uint32_t samples = 0;
    for (std::size_t i = 0; i + 4u <= data.size(); i += 4u) {
        std::uint32_t v = std::to_integer<std::uint32_t>(data[i]) |
                          (std::to_integer<std::uint32_t>(data[i + 1u]) << 8u) |
                          (std::to_integer<std::uint32_t>(data[i + 2u]) << 16u) |
                          (std::to_integer<std::uint32_t>(data[i + 3u]) << 24u);
        std::uint32_t h = (v * 0x9E3779B1u) >> shift;
        if (samples > 0 && h == prev) {
            ++collisions;
        }
        prev = h;
        ++samples;
    }
    return samples > 0 ? (collisions * 1000u) / samples : 0u; // per-mille
}

inline constexpr std::uint32_t k_probe_region_bytes = 1u << 12; // 4 KiB samples
inline constexpr std::uint32_t k_probe_region_count = 4;
// Variety threshold: at least this many distinct values in a 4 KiB region
// counts as "flat". Near-random 4 KiB typically has all 256.
inline constexpr std::uint32_t k_variety_threshold = 240;
// Collision threshold (per-mille): below this the data looks random.
inline constexpr std::uint32_t k_collision_threshold = 10;

// Decide whether the input looks incompressible. Requires the block to be
// large enough to make the probe meaningful; small blocks always go
// through the normal path (the stored fallback already protects them).
[[nodiscard]] inline bool looks_incompressible(tzip::span<const std::byte> input,
                                               const compress_settings &settings) noexcept {
    const std::size_t min_bytes = k_probe_region_count * k_probe_region_bytes;
    if (input.size() < min_bytes) {
        return false;
    }
    std::uint64_t total_variety = 0;
    std::uint64_t total_collisions = 0;
    std::uint32_t regions = 0;
    for (std::uint32_t r = 0; r < k_probe_region_count; ++r) {
        const std::size_t off = (input.size() - k_probe_region_bytes) * r /
                                std::max<std::uint32_t>(1u, k_probe_region_count - 1u);
        tzip::span<const std::byte> region = input.subspan(off, k_probe_region_bytes);
        total_variety += byte_variety(region);
        total_collisions += hash_collisions(region, settings.hash_bits);
        ++regions;
    }
    const std::uint32_t avg_variety =
        static_cast<std::uint32_t>(total_variety / static_cast<std::uint64_t>(regions));
    const std::uint32_t avg_collisions =
        static_cast<std::uint32_t>(total_collisions / static_cast<std::uint64_t>(regions));
    return avg_variety >= k_variety_threshold && avg_collisions < k_collision_threshold;
}

} // namespace probe

} // namespace tzip

#endif // TZIP_DETAIL_PROBE_HPP

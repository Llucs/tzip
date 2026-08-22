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

#ifndef TZIP_DETAIL_CODES_HPP
#define TZIP_DETAIL_CODES_HPP
#include <array>
#include <cstdint>

// ===========================================================================
// These two families encode lengths and backward distances exactly like the
// deflate arithmetic, but they are part of the proprietary tzc wire format
// (different block framing and tree packing), so tzc streams are not
// interchangeable with raw deflate streams by design.

namespace tzip {

namespace length_codes {

inline constexpr std::array<std::uint16_t, 29> k_base{3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                                      15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                                      67, 83, 99, 115, 131, 163, 195, 227, 258};

inline constexpr std::array<std::uint8_t, 29> k_extra{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                      2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};

[[nodiscard]] constexpr std::pair<std::uint16_t, std::uint32_t>
encode(std::uint32_t length) noexcept {
    for (std::size_t i = 0; i < k_base.size(); ++i) {
        std::uint32_t span = 1u << k_extra[i];
        if (length >= k_base[i] && length < k_base[i] + span) {
            return {static_cast<std::uint16_t>(i), length - k_base[i]};
        }
    }
    return {28u, 0u};
}

[[nodiscard]] constexpr std::uint32_t decode(std::uint16_t symbol, std::uint32_t extra) noexcept {
    return k_base[symbol] + extra;
}

} // namespace length_codes

namespace distance_codes {

// Symbols 30..35 extend the representable range; the maximum distance the
// alphabet can carry is derived from the tables themselves so it can never
// drift out of sync if they are ever extended. This is the hard ceiling of
// the Huffman-backed match path: distances beyond it cannot be encoded and
// the match finder clamps candidates to stay inside it. The larger 4 MiB
// window only applies to the v1.7 raw LZ77 path, which carries distances
// in a dedicated 22-bit field instead of these symbols.
inline constexpr std::array<std::uint32_t, 36> k_base{
    1,    2,    3,    4,     5,     7,     9,     13,    17,    25,     33,     49,
    65,   97,   129,  193,   257,   385,   513,   769,   1025,  1537,   2049,   3073,
    4097, 6145, 8193, 12289, 16385, 24577, 32769, 49153, 81921, 147457, 279553, 542721};

inline constexpr std::array<std::uint8_t, 36> k_extra{
    0, 0, 0, 0, 1,  1,  2,  2,  3,  3,  4,  4,  5,  5,  6,  6,  7,  7,
    8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 15, 16, 17, 18, 19};

// Maximum distance the distance alphabet can carry without truncation:
// k_base[last] + (1 << k_extra[last]) - 1, derived from the tables above
// rather than typed by hand, so the limit stays consistent with the
// alphabet if either table ever changes. Window-backed matches —
// including dictionary-prefix reach — must stay inside this bound; the
// fallback branch in `encode` never actually runs because callers enforce
// the limit when selecting candidates.
inline constexpr std::uint32_t k_max_distance =
    k_base[k_base.size() - 1u] + (1u << k_extra[k_extra.size() - 1u]) - 1u;

// Effective search-window ceiling for the Huffman-backed paths (block
// encoder and match finder). A larger window cannot be exploited because
// distances beyond k_max_distance are not representable in the Huffman
// distance alphabet; the raw LZ77 blocks (block_type 2) use a separate
// 22-bit distance field and can use the full 4 MiB window instead.
inline constexpr std::size_t k_huffman_window_cap = k_max_distance;

[[nodiscard]] constexpr std::pair<std::uint16_t, std::uint32_t>
encode(std::uint32_t distance) noexcept {
    for (std::size_t i = 0; i < k_base.size(); ++i) {
        std::uint32_t span = 1u << k_extra[i];
        if (distance >= k_base[i] && distance < k_base[i] + span) {
            return {static_cast<std::uint16_t>(i), distance - k_base[i]};
        }
    }
    // Distance out of the representable range: clamp to the maximum symbol
    // rather than silently returning symbol 0 (which would corrupt data).
    return {static_cast<std::uint16_t>(k_base.size() - 1u),
            static_cast<std::uint32_t>((1u << k_extra[k_base.size() - 1u]) - 1u)};
}

[[nodiscard]] constexpr std::uint32_t decode(std::uint16_t symbol, std::uint32_t extra) noexcept {
    return k_base[symbol] + extra;
}

} // namespace distance_codes

} // namespace tzip
#endif // TZIP_DETAIL_CODES_HPP

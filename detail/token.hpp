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

#ifndef TZIP_DETAIL_TOKEN_HPP
#define TZIP_DETAIL_TOKEN_HPP
#include <cstdint>
#include "span_compat.hpp"
#include "codes.hpp"

namespace tzip {

// One element of the parsed LZ77 token stream. A literal carries a byte;
// a match carries (length, distance); end terminates the block.
struct token {
    enum kind : std::uint8_t { literal, match, end } type{literal};
    std::uint8_t byte{0};
    std::uint32_t length{0};
    std::uint32_t distance{0};
};

namespace cost {

// Estimate the bit cost of emitting a match (length, distance) against the
// frequencies captured in the literal/length and distance tables. This is
// the key heuristic behind tzc: instead of greedily taking the longest
// match, the parser compares the true coding cost of candidate matches.
[[nodiscard]] inline std::uint32_t match_cost(std::uint32_t length, std::uint32_t distance,
                                              tzip::span<const std::uint64_t> lit_freq,
                                              tzip::span<const std::uint64_t> dist_freq,
                                              const huffman_table &lit_tbl,
                                              const huffman_table &dist_tbl) noexcept {
    if (lit_tbl.max_length == 0 || dist_tbl.max_length == 0) {
        return 999u;
    }
    auto [l_sym, l_extra] = length_codes::encode(length);
    auto [d_sym, d_extra] = distance_codes::encode(distance);
    std::uint32_t l_code = lit_tbl.codes[257u + l_sym];
    std::uint8_t l_len = lit_tbl.lengths[257u + l_sym];
    std::uint32_t d_code = dist_tbl.codes[d_sym];
    std::uint8_t d_len = dist_tbl.lengths[d_sym];
    if (l_len == 0 || d_len == 0)
        return 999u;
    std::uint32_t bits = static_cast<std::uint32_t>(l_len) + static_cast<std::uint32_t>(l_extra) +
                         static_cast<std::uint32_t>(d_len) + static_cast<std::uint32_t>(d_extra);
    (void)l_code;
    (void)d_code;
    (void)lit_freq;
    (void)dist_freq;
    return bits;
}

// Cost of emitting `count` raw literals.
[[nodiscard]] inline std::uint32_t literal_cost(std::uint32_t count,
                                                const huffman_table &lit_tbl) noexcept {
    if (lit_tbl.max_length == 0 || count == 0)
        return 999u;
    std::uint32_t bits = 0;
    for (std::uint32_t b = 0; b < 256u && count > 0; ++b) {
        if (lit_tbl.lengths[b] == 0)
            continue;
        // Upper bound: assume the worst literal cost per byte in this block.
        bits += static_cast<std::uint32_t>(lit_tbl.max_length) * count;
        count = 0;
    }
    return bits;
}

} // namespace cost

} // namespace tzip

#endif // TZIP_DETAIL_TOKEN_HPP

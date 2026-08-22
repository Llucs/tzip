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

#ifndef TZIP_DETAIL_DICTIONARY_BUILDER_HPP
#define TZIP_DETAIL_DICTIONARY_BUILDER_HPP
#include "codes.hpp"
#include "dictionary.hpp"
#include "match_finder.hpp"
#include "token.hpp"
#include <vector>

// ===========================================================================
// Dictionary trainer (v1.4)
//
// The trainer parses each training chunk with the codec's own LZ77 parser
// and collects the literal, length and distance symbol frequencies the
// encoder would have emitted against them. The corpus statistics are
// expressed in the codec's own symbol alphabet (286 literal/length and
// 36 distance symbols), so the profile the encoder consumes is in the
// exact vocabulary it emits.
// ===========================================================================

namespace tzip {

namespace dictionary {

// Block size used while parsing the training corpus. Chunks are parsed in
// 64 KiB pieces to mirror the budget of a production block, so the
// collected frequencies reflect real per-block behavior instead of a
// single pass over the whole corpus at once.
inline constexpr std::size_t k_training_block_size = 64u * 1024u;

// Train a dictionary from one or more corpora.
//
// Each corpus is parsed block by block with the codec's own LZ77 parser;
// every literal, match and end-of-block symbol emitted contributes to
// the frequency tables. The last window_size bytes of the concatenated
// corpora are retained so a parser may reference them through its hash
// chains at compression time, and the CRC-32 of the raw training bytes
// is stored in the dictionary header for provenance.
[[nodiscard]] inline dictionary_data
build_from(const std::vector<tzip::span<const std::byte>> &corpus,
           std::size_t window_size = k_default_window,
           std::uint32_t hash_bits = 16) {
    dictionary_data d{};
    if (window_size == 0 || window_size > k_max_dictionary_window) {
        return d;
    }

    // Compress_settings for the training parse: representative of a
    // production run but capped in chain depth so training stays cheap.
    compress_settings train_settings{};
    train_settings.block_size = k_training_block_size;
    train_settings.window_size = window_size;
    train_settings.hash_bits = hash_bits;
    train_settings.max_chain = 64;
    train_settings.max_chain_lazy = 16;
    train_settings.nice_length = 128;
    train_settings.lazy_match = true;
    train_settings.cost_model = true;
    train_settings.max_iterations = 0;

    // Provenance: CRC-32 over the raw training bytes in order and the
    // corpus tail retained for match references.
    std::uint32_t crc = 0u;
    for (const auto &chunk : corpus) {
        crc = crc32::update(crc, chunk);
        if (!chunk.empty()) {
            std::size_t keep = std::min(chunk.size(), window_size);
            d.corpus_tail.insert(d.corpus_tail.end(),
                                 chunk.end() - static_cast<std::ptrdiff_t>(keep),
                                 chunk.end());
        }
    }
    if (d.corpus_tail.size() > window_size) {
        d.corpus_tail.erase(d.corpus_tail.begin(),
                            d.corpus_tail.begin() +
                                static_cast<std::ptrdiff_t>(d.corpus_tail.size() - window_size));
    }

    // Collect the symbol profile block by block, the same way the encoder
    // would see the data. End-of-block symbols are counted so the total
    // literal/length budget of a block (including its terminator) is
    // represented faithfully.
    for (const auto &chunk : corpus) {
        std::size_t off = 0;
        while (off < chunk.size()) {
            std::size_t len = std::min(k_training_block_size, chunk.size() - off);
            tzip::span<const std::byte> block(chunk.data() + off, len);
            lz77::parser parser(block, train_settings);
            parser.parse();
            for (const auto &t : parser.tokens()) {
                switch (t.type) {
                    case token::literal:
                        ++d.lit_freq[t.byte];
                        break;
                    case token::match: {
                        auto [l_sym, l_extra] = length_codes::encode(t.length);
                        auto [d_sym, d_extra] = distance_codes::encode(t.distance);
                        ++d.lit_freq[257u + l_sym];
                        ++d.dist_freq[d_sym];
                        (void)l_extra;
                        (void)d_extra;
                        break;
                    }
                    case token::end:
                        ++d.lit_freq[256u]; // end-of-block symbol
                        break;
                }
            }
            off += len;
        }
    }

    d.version = k_dictionary_version;
    d.window_size = static_cast<std::uint32_t>(window_size);
    d.corpus_crc = crc;
    return d;
}

} // namespace dictionary

} // namespace tzip
#endif // TZIP_DETAIL_DICTIONARY_BUILDER_HPP

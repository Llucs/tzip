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

#ifndef TZIP_DETAIL_DICTIONARY_HPP
#define TZIP_DETAIL_DICTIONARY_HPP
#include "crc32.hpp"
#include "error.hpp"
#include "le.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include "span_compat.hpp"
#include <vector>

// ===========================================================================
// Trained dictionaries (v1.4)
//
// A trained dictionary carries the symbol-frequency profile of a corpus the
// codec would have compressed earlier (source trees, log dumps, serialized
// records...). The encoder reuses that profile when shaping the Huffman
// tables of new blocks, and the LZ77 parser may reference the corpus tail
// through its hash chains, so short or repetitive inputs compress far
// better than a cold-start window allows.
//
// The decoder never needs the dictionary: every block embeds its own
// dynamic Huffman tables in the bitstream, so archives compressed with a
// dictionary remain byte-for-byte decodable by readers without it.
// ===========================================================================

namespace tzip {

namespace dictionary {

// A dictionary file begins with the 4-byte ASCII signature "TZCD" and a
// single format-id byte. The dictionary is a distinct artifact from a tzc
// stream (which carries "TZC\x01") and from the container (which carries
// "TZIP\0\0\x11\x22\x33"), so a misplaced file is never misread as data.
inline constexpr std::array<std::uint8_t, 5> k_magic{'T', 'Z', 'C', 'D', 0x01};

// File layout (all fields little-endian):
//   [4 B] magic         "TZCD"
//   [1 B] format_id     0x01
//   [4 B] version       k_dictionary_version (1)
//   [4 B] window_size   bytes of the corpus tail indexed for matches
//   [4 B] corpus_crc    CRC-32 of the training corpus
//   [4 B] tail_size     bytes of the corpus tail stored below
//   [286 x 8 B] lit_freq    literal/length symbol frequencies
//   [36 x 8 B]  dist_freq   distance symbol frequencies
//   [tail_size B] corpus_tail   training bytes for match references
//   [4 B] header_crc    CRC-32 over everything above this field
// Fixed part: 5 + 4 + 4 + 4 + 4 + 2288 + 288 = 2601 bytes, then the
// variable tail and the trailing CRC.
inline constexpr std::uint32_t k_dictionary_version = 1u;
inline constexpr std::size_t k_lit_table_bytes = static_cast<std::size_t>(k_lit_alphabet) * 8u;
inline constexpr std::size_t k_dist_table_bytes =
    static_cast<std::size_t>(k_dist_alphabet) * 8u;
inline constexpr std::size_t k_dictionary_fixed_size =
    k_magic.size() + 4u + 4u + 4u + 4u + k_lit_table_bytes + k_dist_table_bytes; // 2601

// Maximum dictionary window kept for match references. Larger windows grow
// the parser's hash-chain memory linearly, and 1 MiB covers the vast
// majority of repetitive local structures (source files, record layouts).
inline constexpr std::size_t k_max_dictionary_window = k_max_window;

struct dictionary_data {
    std::uint32_t version{0};
    std::uint32_t window_size{0};
    std::uint32_t corpus_crc{0};
    std::array<std::uint64_t, k_lit_alphabet> lit_freq{};
    std::array<std::uint64_t, k_dist_alphabet> dist_freq{};
    // Training corpus tail retained for match references (the last
    // window_size bytes of the corpus used to build the dictionary).
    std::vector<std::byte> corpus_tail{};
};

// ---------------------------------------------------------------------------
// Persistence — save and load
// ---------------------------------------------------------------------------

// Serialize a trained dictionary to its canonical file layout. A dictionary
// with an empty corpus tail is rejected: the tail is what lets the parser
// reach back into the training corpus, and a profile without reachability
// would silently degenerate into a mere frequency prior.
[[nodiscard]] inline result<std::vector<std::byte>> save(const dictionary_data &dict) {
    if (dict.window_size == 0 || dict.window_size > k_max_dictionary_window) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    if (dict.corpus_tail.empty() ||
        dict.corpus_tail.size() > std::min<std::size_t>(dict.window_size, k_max_dictionary_window)) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    std::vector<std::byte> out;
    out.reserve(k_dictionary_fixed_size + dict.corpus_tail.size() + 4u);
    for (std::uint8_t b : k_magic) {
        out.push_back(static_cast<std::byte>(b));
    }
    le::store_u32(out, dict.version);
    le::store_u32(out, dict.window_size);
    le::store_u32(out, dict.corpus_crc);
    le::store_u32(out, static_cast<std::uint32_t>(dict.corpus_tail.size()));
    for (std::uint64_t f : dict.lit_freq) {
        le::store_u64(out, f);
    }
    for (std::uint64_t f : dict.dist_freq) {
        le::store_u64(out, f);
    }
    for (std::byte b : dict.corpus_tail) {
        out.push_back(b);
    }
    std::uint32_t header_crc =
        crc32::compute_best(tzip::span<const std::byte>(out.data(), out.size()));
    le::store_u32(out, header_crc);
    return out;
}

// Load and validate a dictionary file. The file must match the canonical
// layout exactly: any size mismatch, bad signature, unsupported version,
// tail/window inconsistency or CRC failure rejects the file rather than
// guessing at it.
[[nodiscard]] inline result<dictionary_data> load(tzip::span<const std::byte> file) {
    if (file.size() < k_dictionary_fixed_size + 4u) {
        return tzip::unexpected{error{error_code::invalid_dictionary}};
    }
    for (std::size_t i = 0; i < k_magic.size(); ++i) {
        if (std::to_integer<std::uint8_t>(file[i]) != k_magic[i]) {
            return tzip::unexpected{error{error_code::invalid_dictionary}};
        }
    }
    std::uint32_t version = le::load_u32(file, 5u);
    std::uint32_t window = le::load_u32(file, 9u);
    std::uint32_t crc_corpus = le::load_u32(file, 13u);
    std::uint32_t tail_size = le::load_u32(file, 17u);
    if (version != k_dictionary_version) {
        return tzip::unexpected{error{error_code::unsupported_version}};
    }
    if (window == 0 || window > k_max_dictionary_window) {
        return tzip::unexpected{error{error_code::invalid_dictionary}};
    }
    if (tail_size == 0 || tail_size > window ||
        file.size() != k_dictionary_fixed_size + tail_size + 4u) {
        return tzip::unexpected{error{error_code::invalid_dictionary}};
    }
    dictionary_data d{};
    d.version = version;
    d.window_size = window;
    d.corpus_crc = crc_corpus;
    for (std::size_t i = 0; i < k_lit_alphabet; ++i) {
        d.lit_freq[i] = le::load_u64(file, 21u + i * 8u);
    }
    for (std::size_t i = 0; i < k_dist_alphabet; ++i) {
        d.dist_freq[i] =
            le::load_u64(file, 21u + k_lit_table_bytes + i * 8u);
    }
    const std::size_t tail_off = 21u + k_lit_table_bytes + k_dist_table_bytes;
    d.corpus_tail.assign(file.data() + static_cast<std::ptrdiff_t>(tail_off),
                         file.data() + static_cast<std::ptrdiff_t>(tail_off + tail_size));
    std::uint32_t stored_crc =
        le::load_u32(file, tail_off + tail_size);
    std::uint32_t computed_crc = crc32::compute_best(
        tzip::span<const std::byte>(file.data(), k_dictionary_fixed_size + tail_size));
    if (stored_crc != computed_crc) {
        return tzip::unexpected{error{error_code::checksum_mismatch}};
    }
    return d;
}

// Load a dictionary from the filesystem (convenience overload).
[[nodiscard]] inline result<dictionary_data> load_dictionary(const std::filesystem::path &path) {
    std::error_code ec;
    std::uint64_t size = std::filesystem::file_size(path, ec);
    if (ec) {
        return tzip::unexpected{error{error_code::file_not_found}};
    }
    if (size < k_dictionary_fixed_size + 4u) {
        return tzip::unexpected{error{error_code::invalid_dictionary}};
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return tzip::unexpected{error{error_code::io_error}};
    }
    std::vector<std::byte> file(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char *>(file.data()), static_cast<std::streamsize>(size));
    if (!in) {
        return tzip::unexpected{error{error_code::io_error}};
    }
    return load(tzip::span<const std::byte>(file.data(), file.size()));
}

// ---------------------------------------------------------------------------
// Application — merge the trained profile into a block's frequencies
// ---------------------------------------------------------------------------
//
// The corpus profile acts as a statistical prior: it is scaled down to the
// weight of one training block so the new block's own frequencies still
// dominate the final Huffman tables, while symbols the corpus proved
// common keep short codes instead of being pushed to the length limit by
// the block's cold start.

// Prior weight = the symbol budget of one full training block of the
// corpus (64 KiB). This keeps the prior comparable to a typical per-block
// frequency budget: it shapes the tables without drowning the block's own
// profile.
inline constexpr std::size_t k_prior_weight = 64u * 1024u;

[[nodiscard]] inline std::uint64_t
total_freq(tzip::span<const std::uint64_t> freqs) noexcept {
    std::uint64_t sum = 0;
    for (std::uint64_t f : freqs) {
        sum += f;
    }
    return sum;
}

inline void apply(std::array<std::uint64_t, k_lit_alphabet> &lit_freq,
                  std::array<std::uint64_t, k_dist_alphabet> &dist_freq,
                  const dictionary_data &dict) noexcept {
    if (dict.window_size == 0 || dict.corpus_tail.empty()) {
        return;
    }
    std::uint64_t lit_sum = total_freq(
        tzip::span<const std::uint64_t>(dict.lit_freq.data(), k_lit_alphabet));
    std::uint64_t dist_sum = total_freq(
        tzip::span<const std::uint64_t>(dict.dist_freq.data(), k_dist_alphabet));
    if (lit_sum == 0 || dist_sum == 0) {
        return;
    }
    for (std::size_t i = 0; i < k_lit_alphabet; ++i) {
        lit_freq[i] += static_cast<std::uint64_t>((dict.lit_freq[i] * k_prior_weight) / lit_sum);
    }
    for (std::size_t i = 0; i < k_dist_alphabet; ++i) {
        dist_freq[i] += static_cast<std::uint64_t>((dict.dist_freq[i] * k_prior_weight) / dist_sum);
    }
}

[[nodiscard]] inline bool empty(const dictionary_data &d) noexcept {
    if (d.window_size == 0 || d.corpus_tail.empty()) {
        return true;
    }
    for (std::uint64_t f : d.lit_freq) {
        if (f != 0) {
            return false;
        }
    }
    return true;
}

} // namespace dictionary

} // namespace tzip
#endif // TZIP_DETAIL_DICTIONARY_HPP

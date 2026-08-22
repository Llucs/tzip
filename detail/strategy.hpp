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

#ifndef TZIP_DETAIL_STRATEGY_HPP
#define TZIP_DETAIL_STRATEGY_HPP
#include <cstdint>
#include <limits>
#include "dictionary.hpp"
#include "version.hpp"

namespace tzip {

// ===========================================================================
// tzc block strategy and settings
// ===========================================================================

enum class strategy : std::uint8_t {
    store = 0,   // raw bytes only (incompressible data)
    fast = 1,    // cheap hash-chain parsing, no lazy evaluation
    normal = 2,  // cost-driven lazy match evaluation
    maximum = 3, // normal + iterative token-stream re-partitioning
    fastest = 4, // LZ4-style direct hash table: one candidate per hash,
                 // no chains, no lazy evaluation — maximum parse speed
    raw = 5,     // direct-match raw blocks: parsed LZ77 tokens are written
                 // to the wire without Huffman modeling (v1.7 raw preset)
};

// Pre-encoding filter modes (v1.8, improvement #6). `delta` replaces each
// byte with its difference from the previous byte, exposing long runs in
// slowly-varying data (audio samples, sensor streams, integer deltas).
// `x86` converts the 32-bit relative targets of x86 CALL (E8) and JMP (E9)
// instructions into absolute addresses, turning function-relative code
// into position-independent data that LZ77 matches far better — the same
// pre-filter zstd and LZMA apply to executable content. `none` is the
// default and leaves the wire identical to older versions.
enum class filter_mode : std::uint8_t { none = 0, delta = 1, x86 = 2 };

// Optional per-entry integrity algorithm (v1.8, improvement #7). `crc32`
// keeps the classic 4-byte CRC used by every prior version; `sha256`
// additionally stores the 32-byte SHA-256 digest of the entry's original
// bytes next to its blocks and verifies it on extraction, giving a
// collision-resistant guarantee beyond CRC-32's error-detection role.
// Archives written with `sha256` carry the v1.8 checksum bit in the
// archive flags so older readers reject them with unsupported_version
// instead of trusting CRC-32 alone.
enum class checksum_mode : std::uint8_t { crc32 = 0, sha256 = 1 };

struct compress_settings {
    std::size_t block_size{k_default_block_size};
    std::size_t window_size{k_default_window};
    std::uint32_t hash_bits{16};
    std::uint32_t max_chain{256};
    std::uint32_t max_chain_lazy{32};
    std::uint32_t nice_length{128};
    bool lazy_match{true};
    bool cost_model{true};           // pick matches by bit-cost instead of longest
    std::uint32_t max_iterations{6}; // re-partitioning rounds for maximum

    // LZ4-style direct hash table (v1.6). When true the parser keeps at most
    // one candidate per 4-byte hash slot instead of walking hash chains,
    // and skips lazy evaluation entirely. The wire format is unchanged —
    // the blocks still carry ordinary LZ77/Huffman tokens — but the parse
    // runs at a fraction of the chain cost, trading ratio for speed.
    bool hash_table{false};
    std::size_t max_entry_bytes{std::numeric_limits<std::size_t>::max()};

    // Block-level parallelism. 0 resolves to hardware_concurrency, 1
    // disables parallelism and any larger value pins the worker count.
    // Blocks are independent units, so parallelism never changes the
    // wire format: archives written with any parallelism open byte-for-
    // byte identical in readers from older versions.
    std::uint32_t parallelism{0};

    // Trained dictionary (v1.4). When non-empty the encoder seeds each
    // block's Huffman tables with the corpus frequency prior and the LZ77
    // parser may reference the corpus tail through its hash chains. An
    // empty dictionary is a pure no-op — archives compressed without one
    // are byte-for-byte identical to those from older versions.
    dictionary::dictionary_data dictionary{};

    // Direct-match raw blocks (v1.7). When true, blocks with matches are
    // written as raw LZ77 token streams (fixed-length codes, no Huffman
    // tables, no frequency counting) instead of the deflate-style
    // literal/distance Huffman bitstream. Parsing produces the same token
    // stream, so the parser settings still control ratio; what changes is
    // only the emission step, which becomes a zero-allocation pass. Raw
    // blocks use block_type 2 and remain roundtrip-safe: readers from
    // versions before 1.7 reject them with an explicit invalid_block_type
    // error rather than silently misdecoding. A trained dictionary is
    // incompatible with raw emission (the prefix needs the Huffman
    // window), so raw_mode is silently downgraded to the Huffman path
    // whenever a dictionary is present.
    bool raw_mode{false};

    // Pre-encoding filter (v1.8). Applied block-by-block before LZ77
    // parsing and inverted after Huffman decoding; each filtered block
    // carries a one-byte filter marker in its payload so decoding is
    // self-describing. `none` is the default and leaves the wire identical
    // to older versions. The `delta` transform replaces each byte with its
    // difference from the previous byte, which exposes long runs in
    // slowly-varying data (audio samples, sensor streams, deltas of
    // integers). The `x86` transform converts the 32-bit relative targets
    // of x86 CALL (E8) and JMP (E9) instructions to absolute addresses,
    // turning function-relative code into position-independent data that
    // LZ77 matches far better — the classic delta/x86 pre-filter used by
    // zstd and LZMA for executable content. Executable bodies gain the
    // most; plain text and already-uniform data should keep `none`.
    filter_mode filter{filter_mode::none};

    // Per-entry checksum strength (v1.8, improvement #7). `sha256` makes the
    // writer append the entry's SHA-256 digest right after its block index
    // and makes the reader verify it before returning the extracted bytes.
    // It is additive: `crc32` archives stay byte-identical to older
    // versions, and a `sha256` archive is only produced by a v1.8+ writer.
    checksum_mode checksum{checksum_mode::crc32};
};

// LZ4-style fast parsing: at most one candidate from each hash chain is
// tried, no lazy evaluation, no cost model — the first surviving match
// wins. Slightly lower ratio on text-heavy input in exchange for a much
// cheaper per-byte cost.
inline /* constexpr */ compress_settings k_settings_fast{k_default_block_size,
                                                         k_default_window,
                                                         14,
                                                         1,
                                                         0,
                                                         64,
                                                         false,
                                                         false,
                                                         0,
                                                         false,
                                                         std::numeric_limits<std::size_t>::max(),
                                                         0,
                                                         {},
                                                         false,
                                                         filter_mode::none,
                                                         checksum_mode::crc32};

// Fastest possible parsing: a direct hash table holds the last position
// seen for each 4-byte signature, so every input position tries at most
// one candidate. No chains, no lazy step, no cost model.
inline /* constexpr */ compress_settings k_settings_fastest{k_default_block_size,
                                                            k_default_window,
                                                            14,
                                                            0,
                                                            0,
                                                            16,
                                                            false,
                                                            false,
                                                            0,
                                                            true,
                                                            std::numeric_limits<std::size_t>::max(),
                                                            0,
                                                            {},
                                                            false,
                                                            filter_mode::none,
                                                            checksum_mode::crc32};

// Raw emission preset (v1.7): direct hash table plus raw LZ77 blocks with
// no Huffman modeling. The cheapest per-byte path in the codec — parsing
// cost is a single hash lookup per position and emission is a direct bit
// write — at the cost of a slightly larger wire payload than fast/normal.
inline /* constexpr */ compress_settings k_settings_raw{k_default_block_size,
                                                        k_default_window,
                                                        14,
                                                        0,
                                                        0,
                                                        16,
                                                        false,
                                                        false,
                                                        0,
                                                        true,
                                                        std::numeric_limits<std::size_t>::max(),
                                                        0,
                                                        {},
                                                        true,
                                                        filter_mode::none,
                                                        checksum_mode::crc32};

inline /* constexpr */ compress_settings k_settings_normal{k_default_block_size,
                                                           k_default_window,
                                                           16,
                                                           128,
                                                           32,
                                                           128,
                                                           true,
                                                           true,
                                                           0,
                                                           false,
                                                           std::numeric_limits<std::size_t>::max(),
                                                           0,
                                                           {},
                                                           false,
                                                           filter_mode::none,
                                                           checksum_mode::crc32};

inline /* constexpr */ compress_settings k_settings_maximum{k_default_block_size,
                                                            k_default_window,
                                                            16,
                                                            512,
                                                            64,
                                                            258,
                                                            true,
                                                            true,
                                                            6,
                                                            false,
                                                            std::numeric_limits<std::size_t>::max(),
                                                            0,
                                                            {},
                                                            false,
                                                            filter_mode::none,
                                                            checksum_mode::crc32};

} // namespace tzip
#endif // TZIP_DETAIL_STRATEGY_HPP

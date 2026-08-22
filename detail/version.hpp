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

#ifndef TZIP_DETAIL_VERSION_HPP
#define TZIP_DETAIL_VERSION_HPP
#include <cstdint>
#include <string>
#include <string_view>

namespace tzip {

// ---------------------------------------------------------------------------
// Public ABI constants
// ---------------------------------------------------------------------------

inline constexpr std::string_view k_version_string = "1.11.2";
inline constexpr std::uint32_t k_version_major = 1;
inline constexpr std::uint32_t k_version_minor = 11;
inline constexpr std::uint32_t k_version_patch = 2;
inline constexpr std::uint32_t k_version_code =
    (k_version_major << 16u) | (k_version_minor << 8u) | k_version_patch;

inline constexpr std::string_view k_format_name = "TZIP";
inline constexpr std::string_view k_format_extension = ".tzip";
inline constexpr std::string_view k_format_mime = "application/x-tzip";
inline constexpr std::string_view k_format_author = "Llucs";
inline constexpr std::string_view k_format_description =
    "TZIP (Turbo ZIP) — modern block-based archive format with the "
    "proprietary tzc deflate-style lossless codec, trained "
    "dictionaries (v1.4), parallel block compression (v1.5), the "
    "optimized tzc parser (v1.5.1), an inline stored-block decode "
    "path that keeps stored blocks off the Huffman engine (v1.5.2), "
    "a braid CRC-32 with a SIMD match finder plus an LZ4-style "
    "fastest parse preset (v1.6), direct-match raw LZ77 blocks "
    "that skip Huffman modeling entirely for maximum parse speed "
    "(v1.7), a plain-C binding layer (extern \"C\") that "
    "exposes the core over a stable ABI for every language "
    "(v1.7.1), header-only sparse zero blocks plus symlink "
    "entries that preserve sparse files and symbolic links "
    "(v1.8) and a PCLMULQDQ (x86-64) / ARM CRC32B SIMD CRC-32 "
    "path with bit-cost match tie-breaking in the LZ77 parser "
    "(v1.10), real C++17 compatibility via polyfills, a standalone CLI in the single-header "
    "distribution, and the optimized LZ77 encoder (v1.11), with critical audit fixes for security, "
    "portability, and Python bindings (v1.11.2)";

// Limits
inline constexpr std::size_t k_max_block_uncompressed = 1u << 24; // 16 MiB per block
inline constexpr std::size_t k_min_block_uncompressed = 256;
// Default block-level reader parallelism. Reading decodes independent
// blocks into fixed output segments, so multi-threaded extraction is a
// pure speedup with no wire-format cost. 0 = hardware_concurrency, 1 = off.
inline constexpr std::uint32_t k_default_reader_parallelism = 0;

inline constexpr std::size_t k_default_block_size = 256u * 1024u; // 256 KiB
inline constexpr std::size_t k_max_window = 1u << 22;             // 4 MiB
inline constexpr std::size_t k_min_window = 1u << 15;             // 32 KiB
inline constexpr std::size_t k_default_window = 1u << 20;         // 1 MiB
inline constexpr std::size_t k_max_match = 258;
inline constexpr std::size_t k_min_match = 3;
inline constexpr std::size_t k_max_filename = 65535;

// Huffman alphabet
inline constexpr std::uint16_t k_lit_alphabet = 286;
// 36 distance symbols cover distances 1..1,067,008 (full 1 MiB window).
inline constexpr std::uint16_t k_dist_alphabet = 36;
inline constexpr std::uint16_t k_end_of_block = 256;
inline constexpr std::uint16_t k_max_code_length = 15;
inline constexpr std::uint16_t k_code_bits = 32; // decoder read-ahead
inline constexpr std::uint16_t k_max_extra_length = 5;
inline constexpr std::uint16_t k_max_extra_distance = 19;

// Raw LZ77 block (v1.7) distance field width: 22 bits storing distance - 1,
// which covers distances 1 .. 4,194,303 — the full 4 MiB window exactly.
inline constexpr std::uint16_t k_raw_distance_bits = 22;

} // namespace tzip

#endif // TZIP_DETAIL_VERSION_HPP

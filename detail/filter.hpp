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
   "AS IS" AND ANY EXPRESS OR WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
   THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
   PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR
   CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
   EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
   PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
   PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
   LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - TZIP source repository : https://github.com/Llucs/tzip
*/

#ifndef TZIP_DETAIL_FILTER_HPP
#define TZIP_DETAIL_FILTER_HPP
#include "strategy.hpp"
#include "span_compat.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tzip {

// ---------------------------------------------------------------------------
// v1.8 optional pre-encoding filters (improvement #6)
// ---------------------------------------------------------------------------
//
// Wire format: the filter marker is NOT a wire-layer byte — it lives in a
// side channel decided by the compressor. When a block is emitted with a
// filter other than `none`, the filter's own encode step consumes the
// block's input and the compressor runs LZ77/Huffman over the filtered
// buffer. Decoding runs in the opposite direction: after the block's
// Huffman stream is decoded, the same filter with `invert = true` maps the
// decoded buffer back to the original bytes. A filtered block is
// byte-for-byte distinguishable from an unfiltered one ONLY through the
// compressor's bookkeeping (the block's payload CRC still covers the
// ORIGINAL bytes, so verification remains meaningful without the filter).
//
// Block-level CRCs keep covering the original (pre-filter) bytes: the
// encoder computes the CRC before filtering and passes it through, and the
// decoder verifies against the restored buffer. This keeps the per-block
// integrity check honest even when the wire carries transformed data.

// Marker values written as the first byte of the compressed payload when a
// filter is applied (the compressor reserves payload byte 0 for this).
inline constexpr std::uint8_t k_filter_marker_none = 0u;
inline constexpr std::uint8_t k_filter_marker_delta = 1u;
inline constexpr std::uint8_t k_filter_marker_x86 = 2u;

// Byte 0 of the literal stream is reserved as the filter marker, so the
// first byte of a filtered block's decoded payload is a marker rather than
// user data; the encoder therefore shifts user data by one byte inside the
// block. This is the single wire-visible consequence of enabling a filter:
// archives produced with `filter = none` remain byte-identical to previous
// versions.
inline constexpr std::size_t k_filter_marker_size = 1u;

// Transform each buffer byte into its signed difference from the previous
// byte (forward pass); with `invert = true` the cumulative sum rebuilds
// the original stream. State is carried through `prev`, which the caller
// initializes to 0 at the start of each block and threads through in
// byte order.
inline std::vector<std::byte> transform_delta(tzip::span<const std::byte> input,
                                              bool invert, std::uint8_t prev = 0u) {
    std::vector<std::byte> out(input.size());
    std::uint8_t acc = prev;
    for (std::size_t i = 0; i < input.size(); ++i) {
        std::uint8_t v = std::to_integer<std::uint8_t>(input[i]);
        if (invert) {
            acc += v;
            out[i] = static_cast<std::byte>(acc);
        } else {
            out[i] = static_cast<std::byte>(v - acc);
            acc = v;
        }
    }
    return out;
}

// Convert x86 CALL (0xE8) and JMP (0xE9) relative 32-bit targets to
// absolute addresses (forward pass) and back again (invert pass). An
// instruction at position `pos` inside the block carries the absolute
// address (pos + rel + 5) on encode and the original relative offset
// (abs - pos - 5) on decode; positions that would read past the end of the
// buffer are left untouched. The marker byte is transparent to this pass:
// the caller applies it to the user payload only, since the marker itself
// is not an instruction stream.
inline std::vector<std::byte> transform_x86(tzip::span<const std::byte> input, bool invert,
                                              std::uint64_t offset_in_file = 0u) {
    std::vector<std::byte> out(input.begin(), input.end());
    const std::size_t tail = input.size() >= 5u ? input.size() - 5u : 0u;
    // Positions already consumed by a previous instruction's 4-byte operand
    // are skipped: the rewritten address bytes can themselves spell
    // 0xE8/0xE9, and treating them as new opcodes would clobber unrelated
    // bytes and break invertibility.
    std::size_t operand_end = 0u;
    for (std::size_t pos = 0; pos < tail; ++pos) {
        if (pos < operand_end) {
            continue;
        }
        std::uint8_t op = std::to_integer<std::uint8_t>(input[pos]);
        if (op != 0xE8u && op != 0xE9u) {
            continue;
        }
        operand_end = pos + 5u;
        std::uint32_t rel = static_cast<std::uint32_t>(
            std::to_integer<std::uint8_t>(input[pos + 1u])) |
                            (static_cast<std::uint32_t>(
                                 std::to_integer<std::uint8_t>(input[pos + 2u]))
                             << 8u) |
                            (static_cast<std::uint32_t>(
                                 std::to_integer<std::uint8_t>(input[pos + 3u]))
                             << 16u) |
                            (static_cast<std::uint32_t>(
                                 std::to_integer<std::uint8_t>(input[pos + 4u]))
                             << 24u);
        // The instruction's absolute address is computed against its
        // position in the full file (relative target + file position + 5),
        // so the caller supplies the block's absolute offset in the
        // output; both passes use the same value and remain exact
        // inverses of each other.
        std::uint32_t abs_addr = invert
                                     ? static_cast<std::uint32_t>(
                                           rel - static_cast<std::uint32_t>(offset_in_file + pos) - 5u)
                                     : static_cast<std::uint32_t>(
                                           rel + static_cast<std::uint32_t>(offset_in_file + pos) + 5u);
        out[pos + 1u] = static_cast<std::byte>(abs_addr & 0xFFu);
        out[pos + 2u] = static_cast<std::byte>((abs_addr >> 8u) & 0xFFu);
        out[pos + 3u] = static_cast<std::byte>((abs_addr >> 16u) & 0xFFu);
        out[pos + 4u] = static_cast<std::byte>((abs_addr >> 24u) & 0xFFu);
    }
    return out;
}

// Apply (or invert) the configured filter to a buffer; `none` returns a
// copy so the caller never distinguishes the inactive case.
inline std::vector<std::byte> apply_filter(tzip::span<const std::byte> input,
                                           filter_mode mode, bool invert,
                                           std::uint64_t offset_in_file = 0u) {
    if (mode == filter_mode::delta) {
        return transform_delta(input, invert);
    }
    if (mode == filter_mode::x86) {
        return transform_x86(input, invert, offset_in_file);
    }
    return std::vector<std::byte>(input.begin(), input.end());
}

} // namespace tzip
#endif // TZIP_DETAIL_FILTER_HPP

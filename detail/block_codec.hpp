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

#ifndef TZIP_DETAIL_BLOCK_CODEC_HPP
#define TZIP_DETAIL_BLOCK_CODEC_HPP
#include "bits.hpp"
#include "dictionary.hpp"
#include "filter.hpp"
#include "huffman.hpp"
#include "probe.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include "span_compat.hpp"
#include <vector>
namespace tzip {

// Wire layout of a tzc block (all fields little-endian):
//   [1 B]  block_type    0 = stored, 1 = compressed, 2 = raw LZ77 (v1.7),
//                          3 = sparse zeros (v1.8)
//   [4 B]  compressed_size   (stored blocks only)
//   [4 B]  uncompressed_size (stored blocks only)
//   [4 B]  crc32 of uncompressed data
// For compressed blocks the bitstream that follows is:
//   [1 bit] last_block flag
//   [2 bits] compressed flag (always 01 for dynamic huffman)
//   dynamic huffman table (see below)
//   symbol stream terminated by end-of-block symbol
//
// Raw LZ77 blocks (v1.7, block_type 2) skip Huffman modeling entirely:
//   [1 bit] last_block flag
//   [1 bit] raw flag (always 1)
//   token stream until the byte boundary reached by compressed_size:
//     literal: [1 bit tag=0][8 bits byte]
//     match:   [1 bit tag=1][2 bits length class][class extra bits]
//                    [22 bits raw distance - 1]
//   Length classes: 00 = 3..10   ([3 extra] + 3), 01 = 11..26 ([4] + 11),
//     10 = 27..58  ([5] + 27),   11 = 59..285 ([8] + 59)
//   No end-of-block symbol: the token stream simply fills compressed_size.
//   The 22-bit distance covers the full 4 MiB window (k_max_window).
//
// Sparse zero blocks (v1.8, block_type 3) encode runs of bytes whose value
// is zero with a header-only block: no payload bytes are stored, so a
// sequence of all-zero blocks is what the writer emits for the holes of a
// sparse file. The block decodes to uncomp_size zero bytes and its CRC
// covers exactly that zero run, keeping block-level verification intact.
//   compressed_size = 0   (required)
//   uncomp_size       = zero run length (1 .. block_size)
//   crc32             = crc32 of uncomp_size zero bytes
//
// Dynamic table packing (tzc-specific, not deflate-compatible):
//   [5 bits] hlit    (286 - actual literal/length alphabet used)
//   [6 bits] hdist   (36 - actual distance alphabet used)
//   [4 bits] hclen   (19 - code-length alphabet used)
//   CL table: hclen x [4 bits] lengths in the canonical order, then
//     code-length symbols 16/17/18 with their tzc repeat syntax:
//       16 = repeat previous length 3..6 times  ([2 extra bits] + 3)
//       17 = run of 3..10 zero lengths          ([3 extra bits] + 3)
//       18 = run of 11..138 zero lengths        ([7 extra bits] + 11)
//   Then hlit literal/length lengths and hdist distance lengths encoded
//   with the CL table.
//   Symbol codes are MSB-first on the wire; extras LSB-first.

enum class block_type : std::uint8_t { stored = 0, compressed = 1, raw_lz77 = 2, sparse = 3 };

namespace cl_codes {

// Code-length alphabet packing, same ordering as RFC 1951.
inline constexpr std::array<std::uint8_t, 19> k_order{16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                      11, 4,  12, 3, 13, 2, 14, 1, 15};

} // namespace cl_codes

// ---------------------------------------------------------------------------
// Block encoder
// ---------------------------------------------------------------------------

class block_encoder {
  public:
    explicit block_encoder(const compress_settings &settings, bool is_last = false) noexcept
        : settings_{settings}, is_last_{is_last} {
        reset();
    }

    void reset() noexcept {
        lit_freq_.fill(0);
        dist_freq_.fill(0);
        symbols_.clear();
        stream_.clear();
        lit_tbl_ = {};
        dist_tbl_ = {};
    }

    // Seed the block's frequencies with a trained-dictionary prior (v1.4).
    // The corpus profile is merged as a statistical prior scaled to one
    // training block, so the final tables keep short codes for symbols the
    // corpus proved common. Applied before emit_literal/emit_match so the
    // block's own symbols add on top of the prior.
    void seed_frequencies(const dictionary::dictionary_data &dict) noexcept {
        dictionary::apply(lit_freq_, dist_freq_, dict);
    }

    void emit_literal(std::uint8_t byte) noexcept {
        ++lit_freq_[byte];
        symbols_.push_back(symbol{symbol::literal, byte, 0, 0});
    }

    void emit_match(std::uint32_t length, std::uint32_t distance) noexcept {
        auto [l_sym, l_extra] = length_codes::encode(length);
        auto [d_sym, d_extra] = distance_codes::encode(distance);
        ++lit_freq_[257u + l_sym];
        ++dist_freq_[d_sym];
        symbols_.push_back(
            symbol{symbol::match, 0, length, distance, l_sym, d_sym, l_extra, d_extra});
    }

    void emit_end() noexcept {
        ++lit_freq_[k_end_of_block];
        symbols_.push_back(symbol{symbol::end, 0, 0, 0});
    }

    // Compress the collected token stream into a tzc block byte sequence.
    [[nodiscard]] result<std::vector<std::byte>> finalize() {
        if (symbols_.empty()) {
            emit_end();
        }

        auto lit_res = huffman::build_from_frequencies(
            tzip::span<const std::uint64_t>(lit_freq_.data(), k_lit_alphabet));
        auto dist_res = huffman::build_from_frequencies(
            tzip::span<const std::uint64_t>(dist_freq_.data(), k_dist_alphabet));
        if (!lit_res || !dist_res) {
            return tzip::unexpected{lit_res ? dist_res.error() : lit_res.error()};
        }
        lit_tbl_ = std::move(*lit_res);
        dist_tbl_ = std::move(*dist_res);
        bits::bit_writer bw(stream_);
        bw.write_bits(is_last_ ? 1u : 0u, 1u); // last block
        bw.write_bits(1u, 2u);                 // dynamic huffman

        pack_trees(bw);
        emit_symbols(bw);

        return std::move(stream_);
    }

    // Two-pass re-partitioning (maximum strategy): given an already-built
    // table from a previous pass, re-cut the token stream and return the
    // token list that minimizes total bit cost under those tables.
    void repartition(const huffman_table &lit, const huffman_table &dist,
                     std::vector<token> &tokens) {
        std::vector<symbol> repacked;
        for (const auto &t : tokens) {
            if (t.type == token::end) {
                repacked.push_back(symbol{symbol::end, 0, 0, 0});
                continue;
            }
            if (t.type == token::literal) {
                repacked.push_back(symbol{symbol::literal, t.byte, 0, 0});
                continue;
            }
            // Split the match greedily: longest first, then cover the rest
            // with literals when a literal is cheaper under the new tables.
            std::uint32_t remaining = t.length;
            while (remaining > 0) {
                std::uint32_t take = std::min<std::uint32_t>(remaining, k_max_match);
                if (lit.lengths[257u + length_codes::encode(take).first] == 0) {
                    // Symbol unusable — fallback to literals.
                    for (std::uint32_t i = 0; i < take; ++i) {
                        repacked.push_back(symbol{symbol::literal, t.byte, 0, 0});
                    }
                    remaining = 0;
                } else {
                    repacked.push_back(symbol{symbol::match, 0, take, t.distance});
                    remaining -= take;
                }
            }
        }
        symbols_ = std::move(repacked);
        lit_freq_.fill(0);
        dist_freq_.fill(0);
        lit_tbl_ = lit;
        dist_tbl_ = dist;
        for (auto &s : symbols_) {
            if (s.kind == symbol::literal)
                ++lit_freq_[s.byte];
            else if (s.kind == symbol::match) {
                auto [l_sym, l_extra] = length_codes::encode(s.length);
                auto [d_sym, d_extra] = distance_codes::encode(s.distance);
                ++lit_freq_[257u + l_sym];
                ++dist_freq_[d_sym];
                s.l_sym = l_sym;
                s.d_sym = d_sym;
                s.l_extra = l_extra;
                s.d_extra = d_extra;
            } else if (s.kind == symbol::end)
                ++lit_freq_[k_end_of_block];
        }
    }

    [[nodiscard]] std::pair<huffman_table, huffman_table> table_snapshot() const noexcept {
        return {lit_tbl_, dist_tbl_};
    }

    // -----------------------------------------------------------------------
    // Raw LZ77 emission (v1.7): parsed tokens are written directly with
    // fixed-length codes, skipping Huffman table construction and symbol
    // collection. There are no per-block allocations past the bitstream
    // vector itself, and no frequency counting — this is the speed path.
    // -----------------------------------------------------------------------

    // Emit a raw LZ77 token stream into `stream_`. The token list must end
    // with a token::end marker; it is consumed but not encoded (the raw
    // stream is delimited by the block's compressed_size, not by a symbol).
    void emit_raw(const std::vector<token> &tokens) noexcept {
        bits::bit_writer bw(stream_);
        bw.write_bits(is_last_ ? 1u : 0u, 1u); // last block
        bw.write_bits(1u, 1u);                 // raw flag
        for (const auto &t : tokens) {
            if (t.type == token::literal) {
                bw.write_bits(0u, 1u);
                bw.write_bits(static_cast<std::uint32_t>(t.byte), 8u);
            } else if (t.type == token::match) {
                bw.write_bits(1u, 1u);
                emit_raw_length(bw, t.length);
                // Raw distance is stored as (distance - 1) in 22 bits, so
                // the wire value 0 means distance 1 and the maximum value
                // 4,194,303 covers the full 4 MiB window exactly.
                bw.write_bits(t.distance - 1u, k_raw_distance_bits);
            } else {
                break; // token::end terminates the raw stream
            }
        }
        bw.align_to_byte();
    }

    // Hand the bitstream out after raw emission. Safe to call only after
    // emit_raw; any earlier call returns an empty vector that gets moved
    // from, which is harmless because the stream is then discarded.
    [[nodiscard]] std::vector<std::byte> take_raw() noexcept {
        auto raw = std::move(stream_);
        stream_.clear();
        stream_.shrink_to_fit();
        return raw;
    }

  private:
    // Length classes mirror the raw block specification above: each class
    // carries a fixed base plus a small LSB-first extra field.
    static void emit_raw_length(bits::bit_writer &bw, std::uint32_t length) noexcept {
        if (length < 11u) {
            bw.write_bits(0u, 2u);
            bw.write_bits(length - 3u, 3u);
        } else if (length < 27u) {
            bw.write_bits(1u, 2u);
            bw.write_bits(length - 11u, 4u);
        } else if (length < 59u) {
            bw.write_bits(2u, 2u);
            bw.write_bits(length - 27u, 5u);
        } else {
            bw.write_bits(3u, 2u);
            bw.write_bits(length - 59u, 8u);
        }
    }

  public:

    [[nodiscard]] std::uint64_t uncompressed_bytes() const noexcept {
        std::uint64_t total = 0;
        for (const auto &s : symbols_) {
            if (s.kind == symbol::literal)
                ++total;
            else if (s.kind == symbol::match)
                total += s.length;
        }
        return total;
    }

  private:
    struct symbol {
        enum kind_t : std::uint8_t { literal, match, end } kind{literal};
        std::uint8_t byte{0};
        std::uint32_t length{0};
        std::uint32_t distance{0};
        std::uint16_t l_sym{0};
        std::uint16_t d_sym{0};
        std::uint32_t l_extra{0};
        std::uint32_t d_extra{0};
    };

    void pack_trees(bits::bit_writer &bw) {
        std::uint16_t hlit = k_lit_alphabet;
        for (std::size_t i = k_lit_alphabet; i > 0; --i) {
            if (lit_tbl_.lengths[i - 1u] != 0) {
                hlit = static_cast<std::uint16_t>(i);
                break;
            }
        }
        std::uint16_t hdist = k_dist_alphabet;
        for (std::size_t i = k_dist_alphabet; i > 0; --i) {
            if (dist_tbl_.lengths[i - 1u] != 0) {
                hdist = static_cast<std::uint16_t>(i);
                break;
            }
        }

        // The CL alphabet covers every literal/length code (hlit, up to 286)
        // and every distance code (hdist, up to 30) — 516 entries at most.
        std::vector<std::uint8_t> cl_lens(
            static_cast<std::size_t>(hlit) + static_cast<std::size_t>(hdist), 0u);
        for (std::size_t i = 0; i < static_cast<std::size_t>(hlit); ++i) {
            cl_lens[i] = lit_tbl_.lengths[i];
        }
        for (std::size_t i = 0; i < static_cast<std::size_t>(hdist); ++i) {
            cl_lens[static_cast<std::size_t>(hlit) + i] = dist_tbl_.lengths[i];
        }

        bw.write_bits(static_cast<std::uint32_t>(hlit - 257u), 5u);
        bw.write_bits(static_cast<std::uint32_t>(hdist - 1u), 6u);

        // Build the code-length table from the frequency of length values
        // across the whole literal/length and distance alphabets.
        std::array<std::uint64_t, 19> cl_freq{};
        for (std::size_t i = 0; i < static_cast<std::size_t>(hlit); ++i) {
            ++cl_freq[cl_lens[i]];
        }
        for (std::size_t i = static_cast<std::size_t>(hlit);
             i < static_cast<std::size_t>(hlit) + static_cast<std::size_t>(hdist); ++i) {
            ++cl_freq[cl_lens[i]];
        }
        // Guarantee that the run codes (16, 17, 18) always exist in the
        // code-length table — a length-zero code would emit zero bits and
        // silently drop the run from the stream.
        cl_freq[0] = std::max<std::uint64_t>(cl_freq[0], 1u);
        cl_freq[16u] += 1u;
        cl_freq[17u] += 1u;
        cl_freq[18u] += 1u;
        auto cl_tbl_res = huffman::build_from_frequencies(
            tzip::span<const std::uint64_t>(cl_freq.data(), 19u), 7u);
        if (!cl_tbl_res) {
            // Fallback: a fixed 3-bit code-length table covering only length 0.
            huffman_table fixed;
            fixed.lengths.assign(19u, 3u);
            fixed.codes.assign(19u, 0u);
            std::uint32_t code = 0;
            for (std::uint32_t i = 0; i < 19u; ++i)
                fixed.codes[i] = code++;
            fixed.max_length = 3u;
            fixed.rebuild_cache();
            cl_tbl_ = fixed;
        } else {
            cl_tbl_ = std::move(*cl_tbl_res);
        }

        // hclen: last nonzero code-length symbol in the canonical order.
        std::uint16_t hclen = 19;
        for (std::size_t i = 19u; i > 0; --i) {
            if (cl_tbl_.lengths[cl_codes::k_order[i - 1u]] != 0) {
                hclen = static_cast<std::uint16_t>(i);
                break;
            }
        }
        bw.write_bits(static_cast<std::uint32_t>(hclen - 4u), 4u);

        // Emit the CL table lengths (the code lengths of the 19 code-length
        // symbols) in the canonical order, 4 bits each.
        for (std::size_t i = 0; i < static_cast<std::size_t>(hclen); ++i) {
            bw.write_bits(static_cast<std::uint32_t>(cl_tbl_.lengths[cl_codes::k_order[i]]), 4u);
        }

        // Emit literal/length and distance lengths using the CL table.
        //
        // Flush order invariant: a pending repeat run (sym16 leftovers)
        // always refers to positions strictly BEFORE any later zero run or
        // new length, so stale repeats are flushed first, zeroes next, and
        // only then the current value. A length equal to the previous one
        // extends the pending repeat only while it is truly consecutive
        // (nothing else was emitted in between — tracked by the
        // repeat_ok_ flag that the flush routines and emit_cl_symbol
        // maintain).
        auto emit_length = [&](std::uint8_t l) {
            flush_repeat(bw);
            if (l == 0) {
                // Count a run of zeroes greedily.
                ++zero_run_;
                return;
            }
            flush_zero_run(bw);
            if (l == prev_len_ && repeat_ok_) {
                // A run of identical, CONSECUTIVE lengths: extend the
                // pending repeat (sym16 on the wire).
                ++repeat_run_;
                return;
            }
            emit_cl_symbol(bw, l);
            prev_len_ = l;
        };

        zero_run_ = 0;
        repeat_run_ = 0;
        prev_len_ = 0;
        repeat_ok_ = false;
        for (std::size_t i = 0; i < hlit; ++i) {
            emit_length(lit_tbl_.lengths[i]);
        }
        for (std::size_t i = 0; i < hdist; ++i)
            emit_length(dist_tbl_.lengths[i]);
        flush_zero_run(bw);
        flush_repeat(bw);
    }

    void flush_zero_run(bits::bit_writer &bw) {
        while (zero_run_ > 0) {
            if (zero_run_ >= 11u) {
                std::uint32_t n = std::min<std::uint32_t>(zero_run_, 138u);
                emit_cl_symbol(bw, 18u);
                bw.write_bits(n - 11u, 7u);
                zero_run_ -= n;
            } else if (zero_run_ >= 3u) {
                std::uint32_t n = std::min<std::uint32_t>(zero_run_, 10u);
                emit_cl_symbol(bw, 17u);
                bw.write_bits(n - 3u, 3u);
                zero_run_ -= n;
            } else {
                emit_cl_symbol(bw, 0u);
                --zero_run_;
            }
        }
    }

    void flush_repeat(bits::bit_writer &bw) {
        while (repeat_run_ >= 3u) {
            std::uint32_t n = std::min<std::uint32_t>(repeat_run_, 6u);
            emit_cl_symbol(bw, 16u);
            bw.write_bits(n - 3u, 2u);
            repeat_run_ -= n;
        }
        for (std::uint32_t i = 0; i < repeat_run_; ++i) {
            emit_cl_symbol(bw, prev_len_);
        }
        repeat_run_ = 0;
    }

    void emit_cl_symbol(bits::bit_writer &bw, std::uint8_t value) {
        bw.write_code(cl_tbl_.codes[value], cl_tbl_.lengths[value]);
        // Only a freshly emitted occurrence of the previous length opens the
        // door to extending the pending sym16 repeat run. Run codes
        // (sym16 = 16, sym17 = 17, sym18 = 18) are not length values, so
        // they never break the consecutiveness of the previous length.
        if (value < 16u) {
            repeat_ok_ = (value == prev_len_);
        }
    }

    void emit_symbols(bits::bit_writer &bw) {
        for (const auto &s : symbols_) {
            if (s.kind == symbol::literal) {
                bw.write_code(lit_tbl_.codes[s.byte], lit_tbl_.lengths[s.byte]);
            } else if (s.kind == symbol::match) {
                bw.write_code(lit_tbl_.codes[257u + s.l_sym], lit_tbl_.lengths[257u + s.l_sym]);
                if (length_codes::k_extra[s.l_sym] > 0) {
                    bw.write_bits(s.l_extra, length_codes::k_extra[s.l_sym]);
                }
                bw.write_code(dist_tbl_.codes[s.d_sym], dist_tbl_.lengths[s.d_sym]);
                if (distance_codes::k_extra[s.d_sym] > 0) {
                    bw.write_bits(s.d_extra, distance_codes::k_extra[s.d_sym]);
                }
            } else if (s.kind == symbol::end) {
                bw.write_code(lit_tbl_.codes[k_end_of_block], lit_tbl_.lengths[k_end_of_block]);
            }
        }
    }

    compress_settings settings_;
    bool is_last_{false};
    std::array<std::uint64_t, k_lit_alphabet> lit_freq_{};
    std::array<std::uint64_t, k_dist_alphabet> dist_freq_{};
    std::vector<symbol> symbols_;
    std::vector<std::byte> stream_;
    huffman_table lit_tbl_{};
    huffman_table dist_tbl_{};
    huffman_table cl_tbl_{};
    std::uint32_t zero_run_{0};
    std::uint32_t repeat_run_{0};
    std::uint8_t prev_len_{0};
    bool repeat_ok_{false};
};

// ---------------------------------------------------------------------------
// Block decoder
// ---------------------------------------------------------------------------

class block_decoder {
  public:
    block_decoder() noexcept = default;

    // Prime the decoder with a trained-dictionary corpus tail (v1.4).
    // Dictionary-backed blocks encode matches against a virtual window that
    // starts at the corpus tail, so the same tail must sit at the front of
    // the decoder's output buffer before the first block of an entry is
    // decoded. Subsequent blocks of the same entry see the tail plus the
    // previously decoded blocks already accumulated in `out`, which is
    // exactly the window the encoder used. The tail is copied into `out`
    // once, on the first call to decode(), so a fresh decoder decodes a
    // whole entry with a single prefix load.
    void load_prefix(tzip::span<const std::byte> tail) {
        prefix_ = std::vector<std::byte>(tail.begin(), tail.end());
        prefix_applied_ = false;
    }

    [[nodiscard]] bool has_prefix() const noexcept {
        return !prefix_.empty();
    }

    // Size of the prefix already materialized in the caller's output
    // buffer (needed to lay out accumulated entry data around it).
    [[nodiscard]] std::size_t prefix_size() const noexcept {
        return prefix_.size();
    }

    // Decode a full tzc block from `data` at `offset`, writing the result
    // into `out`. Returns bytes consumed (including the block header) or
    // an error. When `skip_crc` is true the stored/compressed payload CRC
    // is not verified (used by decompress_block() where the caller does not
    // know the original CRC).
    //
    // The 1.0 wire format laid out the block header as 16 bytes
    // (type + pad + compressed@2 + uncompressed@6 + crc@10 + 2-byte tail
    // padding): pass `header_pad = 1` for a 1.0 block, 0 for the current
    // 13-byte layout. Field offsets then become 2/6/10 (one byte later
    // than the 13-byte layout's 1/5/9) and the payload starts at
    // offset + 16 instead of offset + 13.
    //
    // A further 1.0 quirk: the 1.0 writer stored compressed blocks as a
    // raw bitstream immediately after the 16-byte outer header (no
    // embedded 13-byte tzc header), with `comp_size` being the bitstream
    // length and the outer CRC computed over the original data. This
    // decoder treats a 1.0 compressed block (outer type 1 or 2) as
    // exactly that: the bitstream begins at offset + 16 and is decoded
    // until the end-of-block symbol.
    [[nodiscard]] result<std::size_t> decode(tzip::span<const std::byte> data, std::size_t offset,
                                             std::vector<std::byte> &out, bool skip_crc = false,
                                             bool check_uncomp_size = true,
                                             std::size_t header_pad = 0u,
                                             filter_mode out_filter = filter_mode::none,
                                             std::uint64_t out_offset = 0u) {
        const std::size_t header_size = header_pad ? 16u : 13u;
        const std::size_t field_shift = header_pad ? 1u : 0u;
        if (data.size() < offset + header_size) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }

        // Materialize the dictionary tail at the head of the output buffer
        // on the first block of the entry, before any symbol is decoded.
        if (!prefix_.empty() && !prefix_applied_) {
            out.insert(out.end(), prefix_.begin(), prefix_.end());
            prefix_applied_ = true;
        }
        std::uint8_t type = std::to_integer<std::uint8_t>(data[offset]);
        std::uint32_t comp_size = le::load_u32(data, offset + 1u + field_shift);
        std::uint32_t uncomp_size = le::load_u32(data, offset + 5u + field_shift);
        std::uint32_t expected_crc = le::load_u32(data, offset + 9u + field_shift);

        // The 1.0 writer tagged compressed blocks with type 2 instead of
        // the canonical block_type::compressed (1); map both when reading
        // a 1.0 block.
        const bool v1_compressed = header_pad && type == 2u;
        if (type == static_cast<std::uint8_t>(block_type::stored)) {
            if (data.size() < offset + header_size + comp_size) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
            // The raw payload follows the block header (13 bytes for the
            // current layout, 16 for the 1.0 layout). A v1.8 filtered
            // stored block leads with the filter marker, so the marker is
            // stripped and the inverse transform restores the original
            // bytes before the CRC check (which covers the originals).
            auto raw = tzip::span<const std::byte>(data.data() + offset + header_size, comp_size);
            if (out_filter != filter_mode::none) {
                if (raw.empty()) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                std::uint8_t marker = std::to_integer<std::uint8_t>(raw.front());
                if ((marker == k_filter_marker_delta && out_filter == filter_mode::delta) ||
                    (marker == k_filter_marker_x86 && out_filter == filter_mode::x86)) {
                    auto payload = raw.subspan(1u);
                    auto restored = apply_filter(payload, out_filter, true, out_offset);
                    if (!skip_crc) {
                        std::uint32_t got_crc = crc32::compute_best(tzip::span<const std::byte>(
                            restored.data(), restored.size()));
                        if (got_crc != expected_crc) {
                            return tzip::unexpected{error{error_code::checksum_mismatch}};
                        }
                    }
                    out.insert(out.end(), restored.begin(), restored.end());
                    return header_size + comp_size;
                }
            }
            if (!skip_crc) {
                std::uint32_t got_crc = crc32::compute_best(raw);
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
            }
            out.insert(out.end(), raw.begin(), raw.end());
            return header_size + comp_size;
        }

        if (type == static_cast<std::uint8_t>(block_type::sparse)) {
            // Sparse zero blocks (v1.8): header-only, no payload — the
            // block decodes to uncomp_size zero bytes whose CRC is
            // verified against the stored value.
            if (comp_size != 0u) {
                return tzip::unexpected{error{error_code::invalid_block_type}};
            }
            if (check_uncomp_size && uncomp_size > k_max_block_uncompressed) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (!skip_crc) {
                const std::uint32_t got_crc = crc32::compute_zeros(uncomp_size);
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
            }
            out.resize(out.size() + uncomp_size, std::byte{0});
            return header_size;
        }

        if (type == static_cast<std::uint8_t>(block_type::raw_lz77)) {
            // Raw LZ77 blocks (v1.7): fixed-length token codes with no
            // Huffman modeling — the decoder is deliberately smaller than
            // the Huffman path and produces no per-block tables.
            if (data.size() < offset + header_size + comp_size) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
            bits::bit_reader reader(
                tzip::span<const std::byte>(data.data() + offset + header_size, comp_size));
            std::uint32_t last = reader.read_bits(1u);
            std::uint32_t raw_flag = reader.read_bits(1u);
            (void)last;
            if (reader.eof() || raw_flag != 1u) {
                return tzip::unexpected{error{error_code::invalid_block_type}};
            }
            const std::size_t base_size = out.size();
            out.reserve(base_size + uncomp_size);
            // Raw tokens are byte-aligned only in the aggregate: a literal
            // needs 9 bits and the shortest match 16. When the encoder
            // byte-aligns its payload, any remaining fraction of a byte is
            // zero padding; the decoder accepts at most 7 trailing padding
            // bits after the last complete token by reading tokens only
            // while a full token still fits.
            while (reader.bits_remaining() >= 9u) {
                std::uint32_t tag = reader.read_bits(1u);
                if (tag == 0u) {
                    out.push_back(static_cast<std::byte>(reader.read_bits(8u)));
                } else {
                    if (reader.bits_remaining() < 2u + k_raw_distance_bits) {
                        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
                    }
                    std::uint32_t cls = reader.read_bits(2u);
                    std::uint32_t length;
                    switch (cls) {
                        case 0u:
                            length = reader.read_bits(3u) + 3u;
                            break;
                        case 1u:
                            length = reader.read_bits(4u) + 11u;
                            break;
                        case 2u:
                            length = reader.read_bits(5u) + 27u;
                            break;
                        default:
                            length = reader.read_bits(8u) + 59u;
                            break;
                    }
                    if (length == 0u || length > k_max_match) {
                        return tzip::unexpected{error{error_code::corrupt_data}};
                    }
                    std::uint32_t distance = reader.read_bits(k_raw_distance_bits) + 1u;
                    if (distance > out.size()) {
                        return tzip::unexpected{error{error_code::corrupt_data}};
                    }
                    std::size_t src = out.size() - distance;
                    for (std::uint32_t i = 0; i < length; ++i) {
                        out.push_back(out[src + i]);
                    }
                }
            }
            if (reader.bits_remaining() > 7u) {
                // Leftover bits beyond a single padding byte mean the stream
                // is longer than the token sequence accounts for.
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            // Any trailing padding bits (introduced by the encoder's
            // byte alignment) must be zero; non-zero padding would change
            // the decoded output on a re-encode.
            std::size_t pad_bits = reader.bits_remaining();
            for (std::size_t i = 0; i < pad_bits; ++i) {
                if (reader.read_bits(1u) != 0u) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
            }
            reader.align_to_byte();
            if (check_uncomp_size && out.size() - base_size != uncomp_size) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            } else if (!check_uncomp_size && out.size() == base_size) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (!skip_crc) {
                std::uint32_t got_crc =
                    crc32::compute_best(tzip::span<const std::byte>(out.data() + base_size, uncomp_size));
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
            }
            return header_size + comp_size;
        }

        if (type != static_cast<std::uint8_t>(block_type::compressed) && !v1_compressed) {
            return tzip::unexpected{error{error_code::invalid_block_type}};
        }

        // Accept either the full block (header + payload) or the payload
        // portion alone (block body): the bitstream spans whatever payload
        // bytes remain after the header, capped by comp_size.
        std::size_t payload_offset = offset + header_size;
        std::size_t comp_bytes = comp_size;
        std::size_t payload_available =
            (data.size() > payload_offset) ? data.size() - payload_offset : 0u;
        std::size_t payload_size = std::min<std::size_t>(comp_bytes, payload_available);
        bits::bit_reader reader(
            tzip::span<const std::byte>(data.data() + payload_offset, payload_size));

        std::uint32_t last = reader.read_bits(1u);
        std::uint32_t btype = reader.read_bits(2u);
        if (reader.eof() || btype != 1u) {
            return tzip::unexpected{error{error_code::invalid_block_type}};
        }
        (void)last;

        auto tree_res = parse_trees(reader);
        if (!tree_res) {
            return tzip::unexpected{tree_res.error()};
        }

        // v1.8 filter marker: when the caller asked for a filtered decode,
        // the bitstream's first literal is the filter marker — it is
        // consumed here and never enters the output buffer; the inverse
        // transform runs over the decoded bytes just before the CRC check.
        // An invalid marker (non-literal or out-of-range value) means the
        // block was not written with the requested filter.
        std::uint8_t decoded_marker = k_filter_marker_none;
        if (out_filter != filter_mode::none) {
            auto first_res = read_symbol(reader, lit_tbl_);
            if (!first_res) {
                return tzip::unexpected{first_res.error()};
            }
            std::uint16_t first_sym = static_cast<std::uint16_t>(*first_res);
            if (first_sym >= 256u) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            decoded_marker = static_cast<std::uint8_t>(first_sym);
            if (decoded_marker == k_filter_marker_delta && out_filter != filter_mode::delta) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (decoded_marker == k_filter_marker_x86 && out_filter != filter_mode::x86) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }

        const std::size_t base_size = out.size();
        out.reserve(base_size + uncomp_size);
        while (true) {
            auto sym_res = read_symbol(reader, lit_tbl_);
            if (!sym_res) {
                return tzip::unexpected{sym_res.error()};
            }
            std::uint16_t sym = static_cast<std::uint16_t>(*sym_res);
            if (sym < 256u) {
                out.push_back(static_cast<std::byte>(sym));
            } else if (sym == k_end_of_block) {
                break;
            } else if (sym <= 285u) {
                auto len_res = read_match(reader, sym, out);
                if (!len_res) {
                    return tzip::unexpected{len_res.error()};
                }
            } else {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }
        if (!check_uncomp_size) {
            // The encoder pads the block to a byte boundary, so align here
            // before asserting that nothing remains.
            reader.align_to_byte();
            if (reader.bits_remaining() > 0) {
                // A body-only decode must end exactly at the block boundary.
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }
        if (check_uncomp_size) {
            if (out.size() - base_size < uncomp_size) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (out.size() - base_size > uncomp_size) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        } else if (out.size() == base_size) {
            // A body-only decode produced no output at all: the stream
            // ended without emitting anything.
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        // The filter inversion (v1.8) restores the original bytes inside
        // the same span, then the CRC check — which covers the originals —
        // validates the restored window.
        if (decoded_marker != k_filter_marker_none) {
            filter_mode marker_mode = decoded_marker == k_filter_marker_delta
                                          ? filter_mode::delta
                                          : filter_mode::x86;
            auto restored = apply_filter(
                tzip::span<const std::byte>(out.data() + static_cast<std::ptrdiff_t>(base_size),
                                            uncomp_size),
                marker_mode, true, out_offset);
            std::copy(restored.begin(), restored.end(),
                      out.data() + static_cast<std::ptrdiff_t>(base_size));
        }
        if (!skip_crc) {
            std::uint32_t got_crc =
                crc32::compute_best(tzip::span<const std::byte>(out.data() + base_size, uncomp_size));
            if (got_crc != expected_crc) {
                return tzip::unexpected{error{error_code::checksum_mismatch}};
            }
        }
        return 13u + comp_size;
    }

    // Best-effort recovery decode for damaged Huffman-compressed blocks
    // (improvement #5, `repair --rebuild`). The block header and the
    // embedded Huffman trees are required to survive corruption; when the
    // tables can be parsed, the payload is decoded symbol-by-symbol and
    // every byte produced before the first irrecoverable bitstream error
    // is returned. The decoder keeps going through transient failures on
    // individual symbols (a bad length/distance symbol simply stops the
    // decode), so a block whose damage sits after its trees still yields
    // its maximum valid literal prefix — the caller is responsible for
    // treating that prefix as uncertified (its CRC cannot be verified
    // without the missing tail).
    //
    // Returns the number of payload bytes consumed from `data` when the
    // recovery succeeded and `out` received decoded bytes; an empty result
    // means nothing could be recovered (e.g. the header or the trees
    // themselves are unreadable). `header_pad` selects the 1.0 block
    // layout exactly like `decode()`.
    [[nodiscard]] std::size_t
    decode_recover(tzip::span<const std::byte> data, std::size_t offset,
                   std::vector<std::byte> &out, std::size_t header_pad = 0u,
                   std::size_t max_output = 0u,
                   filter_mode out_filter = filter_mode::none,
                   std::uint64_t out_offset = 0u) {
        const std::size_t header_size = header_pad ? 16u : 13u;
        const std::size_t field_shift = header_pad ? 1u : 0u;
        if (data.size() < offset + header_size) {
            return 0u;
        }
        const std::uint8_t type = std::to_integer<std::uint8_t>(data[offset]);
        if (type == static_cast<std::uint8_t>(block_type::stored)) {
            // Stored blocks carry their payload raw; a damaged CRC cannot
            // be fixed, but the untouched payload bytes are still useful
            // when the header fields themselves survived (the block
            // header's own CRC is checked upstream by the repair audit).
            const std::uint32_t comp_size = le::load_u32(data, offset + 1u + field_shift);
            const std::size_t payload_offset = offset + header_size;
            if (data.size() < payload_offset + comp_size) {
                return 0u;
            }
            // A v1.8 filtered stored block leads with its filter marker;
            // recovery strips the marker and runs the inverse transform on
            // whatever payload survived, so the rebuilt prefix stays
            // consistent with the entry's original bytes.
            auto raw = tzip::span<const std::byte>(data.data() + payload_offset, comp_size);
            if (out_filter != filter_mode::none && comp_size > 0u) {
                std::uint8_t marker = std::to_integer<std::uint8_t>(raw.front());
                if ((marker == k_filter_marker_delta && out_filter == filter_mode::delta) ||
                    (marker == k_filter_marker_x86 && out_filter == filter_mode::x86)) {
                    raw = raw.subspan(1u);
                    auto restored = apply_filter(raw, out_filter, true, out_offset);
                    if (max_output > 0u) {
                        restored.resize(std::min<std::size_t>(
                            restored.size(),
                            static_cast<std::size_t>(max_output)));
                    }
                    out.insert(out.end(), restored.begin(), restored.end());
                    return header_size + comp_size;
                }
            }
            if (max_output > 0u) {
                raw = raw.subspan(0u, std::min<std::size_t>(
                                          raw.size(), static_cast<std::size_t>(max_output)));
            }
            out.insert(out.end(), raw.begin(), raw.end());
            return header_size + comp_size;
        }
        if (type == static_cast<std::uint8_t>(block_type::sparse)) {
            const std::uint32_t uncomp_size = le::load_u32(data, offset + 5u + field_shift);
            out.resize(out.size() + uncomp_size, std::byte{0});
            return header_size;
        }
        if (type != static_cast<std::uint8_t>(block_type::compressed) &&
            !(header_pad && type == 2u)) {
            return 0u;
        }
        std::size_t payload_offset = offset + header_size;
        const std::uint32_t comp_size = le::load_u32(data, offset + 1u + field_shift);
        std::size_t payload_available =
            (data.size() > payload_offset) ? data.size() - payload_offset : 0u;
        std::size_t payload_size = std::min<std::size_t>(comp_size, payload_available);
        bits::bit_reader reader(
            tzip::span<const std::byte>(data.data() + payload_offset, payload_size));
        (void)reader.read_bits(1u); // last
        std::uint32_t btype = reader.read_bits(2u);
        if (reader.eof() || btype != 1u) {
            return 0u;
        }
        auto tree_res = parse_trees(reader);
        if (!tree_res) {
            return 0u;
        }
        // v1.8 filtered blocks start their bitstream with the filter
        // marker literal; consume it here so it never enters the recovered
        // prefix, and refuse recovery when the marker does not match the
        // requested inverse transform.
        std::uint8_t recovered_marker = k_filter_marker_none;
        if (out_filter != filter_mode::none) {
            auto first_res = read_symbol(reader, lit_tbl_);
            if (!first_res) {
                return 0u;
            }
            std::uint16_t first_sym = static_cast<std::uint16_t>(*first_res);
            if (first_sym >= 256u) {
                return 0u;
            }
            recovered_marker = static_cast<std::uint8_t>(first_sym);
            if (recovered_marker == k_filter_marker_delta && out_filter != filter_mode::delta) {
                return 0u;
            }
            if (recovered_marker == k_filter_marker_x86 && out_filter != filter_mode::x86) {
                return 0u;
            }
        }
        const std::size_t base_size = out.size();
        out.reserve(base_size + comp_size);
        while (true) {
            auto sym_res = read_symbol(reader, lit_tbl_);
            if (!sym_res) {
                break;
            }
            std::uint16_t sym = static_cast<std::uint16_t>(*sym_res);
            if (sym < 256u) {
                out.push_back(static_cast<std::byte>(sym));
            } else if (sym == k_end_of_block) {
                break;
            } else if (sym <= 285u) {
                auto len_res = read_match(reader, sym, out);
                if (!len_res) {
                    break;
                }
            } else {
                break;
            }
            if (max_output > 0u &&
                out.size() >= base_size + static_cast<std::size_t>(max_output)) {
                // Recovery must stay inside the block's own uncompressed
                // window: producing more bytes than the block declared
                // means the damaged bitstream kept decoding past the block
                // boundary and those extras belong to the next block's
                // region (or to nothing at all) — stop there.
                break;
            }
            if (out.size() > base_size + static_cast<std::size_t>(comp_size) * 16u) {
                // An unbounded runaway block (e.g. a loop of valid-looking
                // symbols with no end-of-block) must be capped regardless.
                break;
            }
        }
        // The recovered prefix comes out of the filter's own domain:
        // inverting it maps the salvaged bits back to the entry's original
        // byte space, exactly as a healthy decoder would.
        if (recovered_marker != k_filter_marker_none) {
            filter_mode marker_mode = recovered_marker == k_filter_marker_delta
                                          ? filter_mode::delta
                                          : filter_mode::x86;
            auto restored = apply_filter(
                tzip::span<const std::byte>(out.data() + static_cast<std::ptrdiff_t>(base_size),
                                            out.size() - base_size),
                marker_mode, true, out_offset);
            std::copy(restored.begin(), restored.end(),
                      out.data() + static_cast<std::ptrdiff_t>(base_size));
        }
        return header_size + payload_size;
    }

    // Decode one block straight into `shared` starting at `shared_offset`.
    // Unlike decode(), the decoded payload never passes through a
    // per-block temporary vector: it lands directly in the shared output
    // buffer, which is what keeps the parallel reader's peak RSS bounded
    // (one shared output vector plus a handful of reusable workspaces,
    // instead of one temporary vector per in-flight block). Stored and raw
    // blocks are materialized with plain copies; Huffman blocks still need
    // a temporary workspace for the bitstream parsing, which the caller
    // supplies via `scratch` so the same vector is recycled across blocks.
    [[nodiscard]] result<std::size_t>
    decode_into(tzip::span<const std::byte> data, std::size_t offset, bool header_pad,
                std::vector<std::byte> &shared, std::size_t shared_offset,
                std::vector<std::byte> &scratch,
                filter_mode out_filter = filter_mode::none,
                std::uint64_t out_offset = 0u) {
        const std::size_t header_size = header_pad ? 16u : 13u;
        const std::size_t field_shift = header_pad ? 1u : 0u;
        if (data.size() < offset + header_size) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }
        const std::uint8_t type = std::to_integer<std::uint8_t>(data[offset]);
        const std::uint32_t comp_size = le::load_u32(data, offset + 1u + field_shift);
        const std::uint32_t uncomp_size = le::load_u32(data, offset + 5u + field_shift);
        const std::uint32_t expected_crc = le::load_u32(data, offset + 9u + field_shift);
        const bool v1_compressed = header_pad && type == 2u;
        // A forged uncomp_size must never push the write past the shared
        // buffer's bounds: the block must fit inside its allocated slot.
        if (shared_offset + static_cast<std::size_t>(uncomp_size) > shared.size()) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }

        if (type == static_cast<std::uint8_t>(block_type::stored) ||
            type == static_cast<std::uint8_t>(block_type::raw_lz77) || v1_compressed) {
            if (data.size() < offset + header_size + comp_size) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
            if (type == static_cast<std::uint8_t>(block_type::stored)) {
                auto raw = tzip::span<const std::byte>(data.data() + offset + header_size, comp_size);
                if (out_filter != filter_mode::none && comp_size > 0u) {
                    std::uint8_t marker = std::to_integer<std::uint8_t>(raw.front());
                    if ((marker == k_filter_marker_delta && out_filter == filter_mode::delta) ||
                        (marker == k_filter_marker_x86 && out_filter == filter_mode::x86)) {
                        auto restored = apply_filter(raw.subspan(1u), out_filter, true, out_offset);
                        std::uint32_t got_crc = crc32::compute_best(
                            tzip::span<const std::byte>(restored.data(),
                                                        std::min<std::size_t>(
                                                            restored.size(),
                                                            static_cast<std::size_t>(uncomp_size))));
                        if (got_crc != expected_crc) {
                            return tzip::unexpected{error{error_code::checksum_mismatch}};
                        }
                        std::copy(restored.begin(),
                                  restored.begin() + static_cast<std::ptrdiff_t>(uncomp_size),
                                  shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
                        return header_size + comp_size;
                    }
                }
                std::uint32_t got_crc = crc32::compute_best(raw);
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
                if (comp_size != uncomp_size) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                std::copy(raw.begin(), raw.end(), shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
                return header_size + comp_size;
            }
            if (type == static_cast<std::uint8_t>(block_type::raw_lz77)) {
                // Reuse the block decoder's own routine: it decodes into a
                // temporary scratch and we move the result in one copy.
                scratch.clear();
                auto r = decode(data, offset, scratch, false /*skip_crc*/, true, header_pad);
                if (!r) {
                    return tzip::unexpected{r.error()};
                }
                if (scratch.size() != uncomp_size) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                std::uint32_t got_crc = crc32::compute_best(scratch);
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
                std::copy(scratch.begin(), scratch.end(),
                          shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
                return header_size + comp_size;
            }
            // v1.0 compressed blocks keep their legacy bitstream framing:
            // decode them through the same Huffman path with header_pad=1.
            scratch.clear();
            auto r = decode(data, offset, scratch, false /*skip_crc*/, true, header_pad);
            if (!r) {
                return tzip::unexpected{r.error()};
            }
            std::copy(scratch.begin(), scratch.end(),
                      shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
            return header_size + comp_size;
        }

        if (type != static_cast<std::uint8_t>(block_type::compressed)) {
            return tzip::unexpected{error{error_code::invalid_block_type}};
        }

        std::size_t payload_offset = offset + header_size;
        std::size_t payload_available =
            (data.size() > payload_offset) ? data.size() - payload_offset : 0u;
        std::size_t payload_size = std::min<std::size_t>(comp_size, payload_available);
        bits::bit_reader reader(
            tzip::span<const std::byte>(data.data() + payload_offset, payload_size));

        std::uint32_t last = reader.read_bits(1u);
        std::uint32_t btype = reader.read_bits(2u);
        if (reader.eof() || btype != 1u) {
            return tzip::unexpected{error{error_code::invalid_block_type}};
        }
        (void)last;

        auto tree_res = parse_trees(reader);
        if (!tree_res) {
            return tzip::unexpected{tree_res.error()};
        }

        // v1.8 filter marker (first literal of filtered blocks) is consumed
        // here and never written to the shared buffer; decoding proceeds
        // over the remaining symbols, then the inverse transform restores
        // the original bytes before the CRC check.
        std::uint8_t decoded_marker = k_filter_marker_none;
        if (out_filter != filter_mode::none) {
            auto first_res = read_symbol(reader, lit_tbl_);
            if (!first_res) {
                return tzip::unexpected{first_res.error()};
            }
            std::uint16_t first_sym = static_cast<std::uint16_t>(*first_res);
            if (first_sym >= 256u) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            decoded_marker = static_cast<std::uint8_t>(first_sym);
            if (decoded_marker == k_filter_marker_delta && out_filter != filter_mode::delta) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (decoded_marker == k_filter_marker_x86 && out_filter != filter_mode::x86) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }

        // Write the Huffman symbols straight into the shared buffer, one
        // byte at a time, at the block's slot. Matches read back from the
        // shared buffer itself, exactly like the in-place semantics of the
        // temporary-vector path.
        std::size_t write_pos = shared_offset;
        while (true) {
            auto sym_res = read_symbol(reader, lit_tbl_);
            if (!sym_res) {
                return tzip::unexpected{sym_res.error()};
            }
            std::uint16_t sym = static_cast<std::uint16_t>(*sym_res);
            if (sym < 256u) {
                if (write_pos - shared_offset >= static_cast<std::size_t>(uncomp_size)) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                shared[write_pos] = static_cast<std::byte>(sym);
                ++write_pos;
            } else if (sym == k_end_of_block) {
                break;
            } else if (sym <= 285u) {
                auto m = read_match_length(reader, sym);
                if (!m) {
                    return tzip::unexpected{m.error()};
                }
                auto d = read_match_distance(reader);
                if (!d) {
                    return tzip::unexpected{d.error()};
                }
                if (*d == 0u || *d > write_pos - shared_offset) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                if (static_cast<std::size_t>(*m) > static_cast<std::size_t>(uncomp_size) -
                    (write_pos - shared_offset)) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                std::size_t src = write_pos - static_cast<std::size_t>(*d);
                for (std::uint32_t i = 0; i < *m; ++i) {
                    shared[write_pos] = shared[src + static_cast<std::size_t>(i)];
                    ++write_pos;
                }
            } else {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }
        if (write_pos - shared_offset != uncomp_size) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        if (decoded_marker != k_filter_marker_none) {
            filter_mode marker_mode = decoded_marker == k_filter_marker_delta
                                          ? filter_mode::delta
                                          : filter_mode::x86;
            auto restored = apply_filter(
                tzip::span<const std::byte>(shared.data() + static_cast<std::ptrdiff_t>(shared_offset),
                                            uncomp_size),
                marker_mode, true, out_offset);
            std::copy(restored.begin(), restored.end(),
                      shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
        }
        {
            std::uint32_t got_crc = crc32::compute_best(tzip::span<const std::byte>(
                shared.data() + static_cast<std::ptrdiff_t>(shared_offset), uncomp_size));
            if (got_crc != expected_crc) {
                return tzip::unexpected{error{error_code::checksum_mismatch}};
            }
        }
        return header_size + comp_size;
    }

  private:

  private:
    result<std::uint32_t> read_symbol(bits::bit_reader &reader, const huffman_table &tbl) noexcept {
        if (!tbl.cache_valid) {
            return tzip::unexpected{error{error_code::invalid_huffman_table}};
        }
        // Read-ahead up to max_length bits and match against cached ranges.
        std::uint32_t value = 0;
        std::uint32_t available = 0;
        while (available < tbl.max_length && !reader.eof()) {
            value = (value << 1u) | reader.read_bits(1u);
            ++available;
            for (std::uint32_t l = 1u; l <= available; ++l) {
                std::uint32_t prefix = value >> (available - l);
                if (tbl.count[l] > 0u && prefix >= tbl.code_first[l] &&
                    prefix < tbl.code_first[l] + tbl.count[l]) {
                    // Consume only `l` bits: the surplus (available - l) bits
                    // were shifted into `value`, so drop them via a right shift.
                    value >>= (available - l);
                    available = l;
                    // Canonical codes are sequential within a length level, so
                    // the rank inside the level maps directly to the symbol.
                    return tbl.group_members[tbl.group_start[l] + (prefix - tbl.code_first[l])];
                }
            }
        }
        if (reader.eof() && available == 0) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }
        return tzip::unexpected{error{error_code::corrupt_data}};
    }

    result<std::uint32_t> read_match_length(bits::bit_reader &reader, std::uint16_t sym) noexcept {
        std::uint16_t l_sym = sym - 257u;
        std::uint32_t length =
            length_codes::decode(l_sym, reader.read_bits(length_codes::k_extra[l_sym]));
        return length;
    }

    result<std::uint32_t> read_match_distance(bits::bit_reader &reader) {
        auto sym_res = read_symbol(reader, dist_tbl_);
        if (!sym_res) {
            return tzip::unexpected{sym_res.error()};
        }
        std::uint16_t d_sym = static_cast<std::uint16_t>(*sym_res);
        if (d_sym >= k_dist_alphabet) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        std::uint32_t distance =
            distance_codes::decode(d_sym, reader.read_bits(distance_codes::k_extra[d_sym]));
        return distance;
    }

    result<void> read_match(bits::bit_reader &reader, std::uint16_t sym,
                            std::vector<std::byte> &out) {
        auto length_res = read_match_length(reader, sym);
        if (!length_res) {
            return tzip::unexpected{length_res.error()};
        }
        auto distance_res = read_match_distance(reader);
        if (!distance_res) {
            return tzip::unexpected{distance_res.error()};
        }
        std::uint32_t length = *length_res;
        std::uint32_t distance = *distance_res;
        if (distance == 0 || distance > out.size()) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        std::size_t src = out.size() - distance;
        for (std::uint32_t i = 0; i < length; ++i) {
            out.push_back(out[src + i]);
        }
        return {};
    }

    result<void> parse_trees(bits::bit_reader &reader) {
        if (reader.bits_remaining() < 15u) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }
        std::uint32_t hlit = reader.read_bits(5u) + 257u;
        std::uint32_t hdist = reader.read_bits(6u) + 1u;
        std::uint32_t hclen = reader.read_bits(4u) + 4u;
        if (hlit > k_lit_alphabet || hdist > k_dist_alphabet || hclen > 19u) {
            return tzip::unexpected{error{error_code::invalid_huffman_table}};
        }

        // Read the code-length table lengths in canonical order (RFC 1951).
        std::array<std::uint8_t, 19> cl_lens{};
        for (std::size_t i = 0; i < 19u; ++i) {
            cl_lens[cl_codes::k_order[i]] =
                i < hclen ? static_cast<std::uint8_t>(reader.read_bits(4u)) : 0u;
        }
        if (reader.eof()) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }

        // Build the code-length Huffman table directly from its lengths.
        auto cl_tbl_res = huffman::build_from_lengths(cl_lens, 7u);
        if (!cl_tbl_res) {
            return tzip::unexpected{cl_tbl_res.error()};
        }
        huffman_table cl_tbl = std::move(*cl_tbl_res);

        // Decode hlit + hdist code lengths through the CL table.
        std::vector<std::uint8_t> lengths;
        lengths.reserve(hlit + hdist);
        std::uint8_t prev = 0;
        std::size_t needed = hlit + hdist;
        while (lengths.size() < needed) {
            auto sym = read_symbol(reader, cl_tbl);
            if (!sym)
                return tzip::unexpected{sym.error()};
            std::uint16_t v = static_cast<std::uint16_t>(*sym);
            if (v < 16u) {
                lengths.push_back(static_cast<std::uint8_t>(v));
                prev = static_cast<std::uint8_t>(v);
            } else if (v == 16u) {
                std::uint32_t n = reader.read_bits(2u) + 3u;
                for (std::uint32_t i = 0; i < n && lengths.size() < needed; ++i) {
                    lengths.push_back(prev);
                }
            } else if (v == 17u) {
                std::uint32_t n = reader.read_bits(3u) + 3u;
                for (std::uint32_t i = 0; i < n && lengths.size() < needed; ++i) {
                    lengths.push_back(0u);
                }
            } else {
                std::uint32_t n = reader.read_bits(7u) + 11u;
                for (std::uint32_t i = 0; i < n && lengths.size() < needed; ++i) {
                    lengths.push_back(0u);
                }
            }
            if (reader.eof() && lengths.size() < needed) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
        }
        if (lengths.size() > needed) {
            return tzip::unexpected{error{error_code::invalid_huffman_table}};
        }

        // Build the literal/length and distance tables directly from the
        // decoded lengths (they ARE the tables; not frequencies).
        auto lit_res = huffman::build_from_lengths(
            tzip::span<const std::uint8_t>(lengths.data(), static_cast<std::size_t>(hlit)));
        auto dist_res = huffman::build_from_lengths(tzip::span<const std::uint8_t>(
            lengths.data() + static_cast<std::ptrdiff_t>(hlit), static_cast<std::size_t>(hdist)));
        if (!lit_res || !dist_res) {
            return tzip::unexpected{lit_res ? dist_res.error() : lit_res.error()};
        }
        lit_tbl_ = std::move(*lit_res);
        dist_tbl_ = std::move(*dist_res);
        return {};
    }

    huffman_table lit_tbl_{};
    huffman_table dist_tbl_{};
    std::vector<std::byte> prefix_{};
    bool prefix_applied_{false};
};

// ---------------------------------------------------------------------------
// Block-level API (one block in memory)
// ---------------------------------------------------------------------------

[[nodiscard]] inline result<std::vector<std::byte>>
compress_block(tzip::span<const std::byte> input, const compress_settings &settings,
               bool is_last = true,
               std::uint64_t offset_in_file = 0u) {
    // v1.8 pre-encoding filter (improvement #6): the input is transformed
    // (delta or x86) before parsing, so LZ77 matches the filtered stream
    // better. The block's CRC always covers the ORIGINAL bytes, because
    // the decoder restores them before verification, and the filter marker
    // rides as the bitstream's first literal so decoding stays
    // self-describing. A `none` filter changes nothing — filtered archives
    // are byte-identical to older versions in that case.
    filter_mode mode = settings.filter;
    if (mode == filter_mode::none && !settings.dictionary.corpus_tail.empty() &&
        settings.dictionary.lit_freq != decltype(settings.dictionary.lit_freq){}) {
        // A trained dictionary is incompatible with filtering: the parser
        // matches into the corpus tail as raw bytes, which the filter
        // transform would make meaningless. Downgrade to `none`.
        mode = filter_mode::none;
    }
    std::uint32_t original_crc = crc32::compute_best(input);
    std::vector<std::byte> work;
    if (mode != filter_mode::none) {
        work = apply_filter(input, mode, false, offset_in_file);
        input = tzip::span<const std::byte>(work.data(), work.size());
    }
    const std::uint8_t marker = mode == filter_mode::delta   ? k_filter_marker_delta
                                : mode == filter_mode::x86 ? k_filter_marker_x86
                                                           : k_filter_marker_none;

    // Fast incompressible-data probe: a cheap multi-region sample rejects
    // blocks whose redundancy is provably too low to beat a stored block
    // (e.g. JPEG/PNG/MP4/APK payloads), avoiding a full LZ77/Huffman pass.
    if (probe::looks_incompressible(input, settings)) {
        // Filtered stored blocks carry the marker as their first payload
        // byte; raw-stored data is CRC-checked against the original bytes
        // after the filter inversion. An inactive filter leaves the stored
        // layout untouched (no marker byte, wire identical to older
        // versions).
        // The compressed size covers the marker byte when a filter is
        // active; the uncompressed size stays the original byte count
        // (the layout sums uncomp sizes to size the output buffer, so
        // inflating it would leave a one-byte hole and desync the block
        // offsets that follow).
        const std::uint32_t comp_bytes =
            marker != k_filter_marker_none ? static_cast<std::uint32_t>(k_filter_marker_size + input.size())
                                           : static_cast<std::uint32_t>(input.size());
        std::vector<std::byte> out;
        out.reserve(13u + comp_bytes);
        out.push_back(static_cast<std::byte>(block_type::stored));
        le::store_u32(out, comp_bytes);
        le::store_u32(out, static_cast<std::uint32_t>(input.size()));
        le::store_u32(out, original_crc);
        if (marker != k_filter_marker_none) {
            out.push_back(static_cast<std::byte>(marker));
        }
        for (auto b : input)
            out.push_back(b);
        return out;
    }

    // Raw LZ77 blocks (v1.7) skip Huffman modeling: the parser produces the
    // ordinary token stream and the emitter writes it with fixed-length
    // codes directly. A trained dictionary is incompatible with the raw
    // path (the prefix materialization relies on the Huffman window), so a
    // dictionary silently downgrades the block to the Huffman path.
    const bool raw_eligible = settings.raw_mode && (mode == filter_mode::none) &&
                              (settings.dictionary.corpus_tail.empty() ||
                               settings.dictionary.lit_freq == decltype(settings.dictionary.lit_freq){});

    lz77::parser parser(input, settings);
    if (!settings.dictionary.corpus_tail.empty() &&
        settings.dictionary.lit_freq != decltype(settings.dictionary.lit_freq){}) {
        parser.load_prefix(std::vector<std::byte>(settings.dictionary.corpus_tail));
    }
    parser.parse();

    // Declared early because the raw preset may return before the Huffman
    // path computes its own uncompressed-byte count.
    std::uint64_t uncomp = 0;

    // The raw preset short-circuits the Huffman pipeline entirely: tokens
    // become fixed-length codes with no frequency counting or table
    // packing, and the block decides between raw LZ77 and stored.
    if (raw_eligible) {
        if (parser.has_match()) {
            std::vector<std::byte> raw_stream;
            block_encoder raw_enc(settings, is_last);
            raw_enc.emit_raw(parser.tokens());
            raw_stream = raw_enc.take_raw();
            uncomp = static_cast<std::uint64_t>(input.size());
            auto raw_size = static_cast<std::uint64_t>(13u + input.size());
            std::vector<std::byte> out;
            out.reserve(std::min<std::size_t>(13u + raw_stream.size(),
                                              static_cast<std::size_t>(raw_size)));
            if (13u + raw_stream.size() < raw_size && !raw_stream.empty()) {
                out.push_back(static_cast<std::byte>(block_type::raw_lz77));
                le::store_u32(out, static_cast<std::uint32_t>(raw_stream.size()));
                le::store_u32(out, static_cast<std::uint32_t>(uncomp));
                le::store_u32(out, original_crc);
                for (auto b : raw_stream)
                    out.push_back(b);
            } else {
                out.push_back(static_cast<std::byte>(block_type::stored));
                le::store_u32(out, static_cast<std::uint32_t>(input.size()));
                le::store_u32(out, static_cast<std::uint32_t>(input.size()));
                le::store_u32(out, original_crc);
                for (auto b : input)
                    out.push_back(b);
            }
            return out;
        }

        // No matches at all: store the block verbatim — a raw token stream
        // of pure literals is always larger than the stored payload.
        {
            std::vector<std::byte> out;
            out.reserve(13u + input.size());
            out.push_back(static_cast<std::byte>(block_type::stored));
            le::store_u32(out, static_cast<std::uint32_t>(input.size()));
            le::store_u32(out, static_cast<std::uint32_t>(input.size()));
            le::store_u32(out, original_crc);
            for (auto b : input)
                out.push_back(b);
            return out;
        }
    }

    block_encoder enc(settings, is_last);
    // v1.4 trained dictionary: seed the per-block frequencies with the
    // corpus prior before the block's own symbols are counted, so the
    // block's Huffman tables inherit short codes for corpus-common
    // symbols even when the block itself is too short to reveal them.
    if (!settings.dictionary.corpus_tail.empty()) {
        enc.seed_frequencies(settings.dictionary);
    }
    bool any_match = false;
    for (const auto &t : parser.tokens()) {
        if (t.type == token::match)
            any_match = true;
    }

    if (!any_match) {
        // Stored block when no redundancy was found; a filtered block
        // still carries its marker as the first payload byte (an inactive
        // filter leaves the layout untouched).
        // The compressed size covers the marker byte when a filter is
        // active; the uncompressed size stays the original byte count
        // (the layout sums uncomp sizes to size the output buffer, so
        // inflating it would leave a one-byte hole and desync the block
        // offsets that follow).
        const std::uint32_t comp_bytes =
            marker != k_filter_marker_none ? static_cast<std::uint32_t>(k_filter_marker_size + input.size())
                                           : static_cast<std::uint32_t>(input.size());
        std::vector<std::byte> out;
        out.reserve(13u + comp_bytes);
        out.push_back(static_cast<std::byte>(block_type::stored));
        le::store_u32(out, comp_bytes);
        le::store_u32(out, static_cast<std::uint32_t>(input.size()));
        le::store_u32(out, original_crc);
        if (marker != k_filter_marker_none) {
            out.push_back(static_cast<std::byte>(marker));
        }
        for (auto b : input)
            out.push_back(b);
        return out;
    }

    if (marker != k_filter_marker_none) {
        // The filter marker is the bitstream's first literal: the decoder
        // reads it before any user data and knows which inverse transform
        // to apply after the Huffman stream is exhausted.
        enc.emit_literal(marker);
    }
    for (const auto &t : parser.tokens()) {
        if (t.type == token::literal) {
            enc.emit_literal(t.byte);
        } else if (t.type == token::match) {
            enc.emit_match(t.length, t.distance);
        } else {
            enc.emit_end();
        }
    }

    auto stream_res = enc.finalize();
    if (!stream_res)
        return tzip::unexpected{stream_res.error()};

    // The Huffman engine counts the marker literal among its emitted
    // symbols, but the marker never reaches the output buffer — the
    // uncompressed size must therefore be the original byte count, not the
    // engine's symbol total (which would be one byte larger for a filtered
    // block and fail the decoder's length check).
    uncomp = enc.uncompressed_bytes() - (marker != k_filter_marker_none ? 1u : 0u);
    std::vector<std::byte> &stream = *stream_res;

    // Raw blocks are not available here: the Huffman path always runs when
    // the preset does not allow raw emission, so this is documented only
    // for clarity (raw_eligible blocks returned above).
    // For the maximum strategy, iterate re-partitioning (Zopfli-style):
    // re-cut the token stream against the table built in the previous pass
    // and keep any result that shrinks the block.
    if (settings.max_iterations > 0 && stream.size() < input.size()) {
        std::vector<token> tokens;
        tokens.reserve(parser.tokens().size());
        for (const auto &t : parser.tokens())
            tokens.push_back(t);
        for (std::uint32_t iter = 0; iter < settings.max_iterations; ++iter) {
            auto [lit_snapshot, dist_snapshot] = enc.table_snapshot();
            block_encoder retry(settings, is_last);
            retry.repartition(lit_snapshot, dist_snapshot, tokens);
            auto next_res = retry.finalize();
            if (next_res && next_res->size() < stream.size()) {
                stream = std::move(*next_res);
            } else {
                break;
            }
        }
    }

    // Regular Huffman path: if the bitstream does not beat the stored
    // payload, fall back to a stored block so that small or
    // incompressible data never expands.
    auto raw_size = static_cast<std::uint64_t>(13u + input.size());
    if (13u + stream.size() >= raw_size || stream.empty()) {
        // A filtered block falls back to the stored layout with its marker
        // as the first payload byte (raw_size compares against the original
        // byte count on purpose: the marker byte is accounted for by the
        // stored encoder itself).
        const std::uint32_t comp_bytes =
            marker != k_filter_marker_none ? static_cast<std::uint32_t>(k_filter_marker_size + input.size())
                                           : static_cast<std::uint32_t>(input.size());
        std::vector<std::byte> out;
        out.reserve(13u + comp_bytes);
        out.push_back(static_cast<std::byte>(block_type::stored));
        le::store_u32(out, comp_bytes);
        le::store_u32(out, static_cast<std::uint32_t>(input.size()));
        le::store_u32(out, original_crc);
        if (marker != k_filter_marker_none) {
            out.push_back(static_cast<std::byte>(marker));
        }
        for (auto b : input)
            out.push_back(b);
        return out;
    }

    std::vector<std::byte> out;
    out.reserve(13u + stream.size());
    out.push_back(static_cast<std::byte>(block_type::compressed));
    le::store_u32(out, static_cast<std::uint32_t>(stream.size()));
    le::store_u32(out, static_cast<std::uint32_t>(uncomp));
    le::store_u32(out, original_crc);
    for (auto b : stream)
        out.push_back(b);
    return out;
}

// Sparse zero block (v1.8): encodes a run of zero bytes as a header-only
// block — no payload is stored, so the writer can represent the holes of a
// sparse file without storing a single zero byte. uncomp_size must be in
// [1, k_max_block_uncompressed] and is the number of zero bytes the block
// decodes to; the block CRC covers exactly that zero run.
[[nodiscard]] inline std::vector<std::byte>
compress_block_sparse(std::size_t uncomp_size) {
    std::vector<std::byte> out;
    out.reserve(13u);
    out.push_back(static_cast<std::byte>(block_type::sparse));
    le::store_u32(out, 0u);
    le::store_u32(out, static_cast<std::uint32_t>(uncomp_size));
    le::store_u32(out, crc32::compute_zeros(uncomp_size));
    return out;
}

// Pool-friendly variant of compress_block: writes the finished block into
// `sink` (which must be empty) and returns the number of bytes written.
// The parallel compressor hands each worker a recycled workspace from the
// buffer pool, so the transient footprint is bounded by the pool's slot
// count times the block size instead of one full result vector per block.
// The emitted bitstream is byte-for-byte identical to compress_block().
[[nodiscard]] inline result<std::size_t>
compress_block_into(tzip::span<const std::byte> input, const compress_settings &settings,
                    bool is_last, std::vector<std::byte> &sink,
                    std::uint64_t offset_in_file = 0u) {
    auto r = compress_block(input, settings, is_last, offset_in_file);
    if (!r) {
        return tzip::unexpected{r.error()};
    }
    const std::size_t n = r->size();
    sink.clear();
    sink.reserve(n);
    sink.insert(sink.end(), r->begin(), r->end());
    return n;
}

// Decode a compressed block body (the bitstream that follows the 13-byte
// block header). CRC integrity is already enforced by the block header,
// so this entry point validates only the bit accounting: the decoder must
// finish exactly at the end of the given body. When `tail` is provided
// (v1.4 trained dictionary) the corpus tail is materialized at the head of
// the output buffer before the block's symbols are decoded, mirroring the
// encoder's dictionary-backed window; the returned payload never includes
// the tail itself.
[[nodiscard]] inline result<std::vector<std::byte>>
decompress_block(tzip::span<const std::byte> data,
                 tzip::span<const std::byte> tail = {}) {
    if (data.size() < 3u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    // Rebuild the minimal block header (compressed type, payload = body).
    std::vector<std::byte> framed;
    framed.reserve(13u);
    framed.push_back(std::byte{static_cast<std::uint8_t>(block_type::compressed)});
    le::store_u32(framed, static_cast<std::uint32_t>(data.size()));
    // uncomp size and CRC are unknown to a body-only caller; the CRC is
    // already carried in the block header, and this function only verifies
    // that the bitstream is self-consistent and fully consumed.
    le::store_u32(framed, static_cast<std::uint32_t>(data.size()));
    le::store_u32(framed, 0u);
    std::vector<std::byte> payload(framed.begin(), framed.end());
    payload.insert(payload.end(), data.begin(), data.end());
    std::vector<std::byte> out;
    block_decoder dec;
    if (!tail.empty()) {
        dec.load_prefix(tail);
    }
    auto consumed = dec.decode(tzip::span<const std::byte>(payload), 0u, out, true, false);
    if (!consumed) {
        return tzip::unexpected{consumed.error()};
    }
    if (*consumed != payload.size()) {
        return tzip::unexpected{error{error_code::corrupt_data}};
    }
    // The returned payload never includes the dictionary tail.
    if (!tail.empty()) {
        if (out.size() < tail.size()) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(tail.size()));
    }
    return out;
}

} // namespace tzip

#endif // TZIP_DETAIL_BLOCK_CODEC_HPP

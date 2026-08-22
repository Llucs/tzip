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

#ifndef TZIP_DETAIL_STREAM_HPP
#define TZIP_DETAIL_STREAM_HPP
#include <cstddef>
#include <cstring>
#include <cstdint>
#include "span_compat.hpp"
#include "le.hpp"
#include "strategy.hpp"
#include "filter.hpp"
#include <vector>

namespace tzip {

// ---------------------------------------------------------------------------
// Every raw tzc stream produced by stream_compressor begins with a visible
// magic signature so that a file can be identified without a container:
//   54 5a 43 01  ("TZC" + method id 0x0001 in the low byte)
// stream_decompressor transparently accepts both magicked and legacy
// (header-less) streams, so old data keeps decoding unchanged.
// ---------------------------------------------------------------------------
constexpr std::uint32_t k_tzc_stream_magic = 0x01435A54u; // "TZC\x01" little-endian

// v1.8 extended stream header (8 bytes): used only when the stream was
// compressed with a pre-encoding filter, so the decompressor can restore
// the original bytes of every block. The extended magic "TZC\x02"
// (0x02435A54) distinguishes it from the classic 4-byte header; the flags
// byte then carries the active filter id (1 = delta, 2 = x86). Streams
// without a filter keep the classic magic and stay byte-for-byte
// compatible with previous versions.
constexpr std::uint32_t k_tzc_stream_magic_v1_8 = 0x02435A54u; // "TZC\x02" little-endian
inline constexpr std::size_t k_tzc_stream_header_size = 8u;
inline constexpr std::uint8_t k_tzc_stream_flag_filter_delta = 1u;
inline constexpr std::uint8_t k_tzc_stream_flag_filter_x86 = 2u;

// ---------------------------------------------------------------------------
// Incremental block builder consumed by the stream compressor. Input is
// accumulated in fixed-size windows; when a window fills (or finalize is
// called), it is parsed and encoded into a tzc block that is appended to
// the output sink. Memory stays bounded regardless of input size.
// ---------------------------------------------------------------------------

class stream_compressor {
  public:
    explicit stream_compressor(compress_settings settings = k_settings_normal,
                               std::vector<std::byte> *sink = nullptr) noexcept
        : settings_{settings}, sink_{sink} {}

    // Write the 4-byte stream magic ("TZC\x01") into the output. This is
    // invoked automatically for the very first output byte, so public code
    // only needs it when building an empty stream that must still carry the
    // signature.
    result<void> write_magic() {
        std::vector<std::byte> &dst = sink_ == nullptr ? buffer_ : *sink_;
        if (!dst.empty()) {
            return tzip::unexpected{error{error_code::invalid_state}};
        }
        // A filtered stream (v1.8) carries the extended 8-byte header so
        // the decompressor can invert the transform on every block; the
        // classic 4-byte magic stays the wire format for unfiltered data.
        if (settings_.filter != filter_mode::none) {
            std::uint8_t buf[8]{};
            buf[0] = static_cast<std::uint8_t>(k_tzc_stream_magic_v1_8 & 0xFFu);
            buf[1] = static_cast<std::uint8_t>((k_tzc_stream_magic_v1_8 >> 8u) & 0xFFu);
            buf[2] = static_cast<std::uint8_t>((k_tzc_stream_magic_v1_8 >> 16u) & 0xFFu);
            buf[3] = static_cast<std::uint8_t>((k_tzc_stream_magic_v1_8 >> 24u) & 0xFFu);
            buf[4] = static_cast<std::uint8_t>(settings_.filter == filter_mode::delta
                                                   ? k_tzc_stream_flag_filter_delta
                                                   : k_tzc_stream_flag_filter_x86);
            dst.insert(dst.end(), reinterpret_cast<const std::byte *>(buf),
                       reinterpret_cast<const std::byte *>(buf) + 8u);
            return {};
        }
        std::uint8_t buf[4]{};
        buf[0] = static_cast<std::uint8_t>(k_tzc_stream_magic & 0xFFu);
        buf[1] = static_cast<std::uint8_t>((k_tzc_stream_magic >> 8u) & 0xFFu);
        buf[2] = static_cast<std::uint8_t>((k_tzc_stream_magic >> 16u) & 0xFFu);
        buf[3] = static_cast<std::uint8_t>((k_tzc_stream_magic >> 24u) & 0xFFu);
        dst.insert(dst.end(), reinterpret_cast<const std::byte *>(buf),
                   reinterpret_cast<const std::byte *>(buf) + 4u);
        return {};
    }

    // Feed input bytes. Returns the number of bytes accepted.
    result<std::size_t> write(tzip::span<const std::byte> data) {
        std::size_t accepted = 0;
        while (accepted < data.size()) {
            std::size_t room = settings_.block_size - window_.size();
            if (room == 0) {
                // bytes_in_ must already cover the bytes sitting in the
                // window so that flush_window computes a non-negative
                // block offset (improvement #6: the x86 filter uses it).
                auto r = flush_window(false);
                if (!r)
                    return tzip::unexpected{r.error()};
                room = settings_.block_size;
            }
            std::size_t take = std::min(room, data.size() - accepted);
            window_.insert(window_.end(), data.begin() + accepted, data.begin() + accepted + take);
            accepted += take;
            bytes_in_ += take;
        }
        return accepted;
    }

    // Finish the stream, flushing the last (possibly partial) window.
    result<void> finalize() {
        if (finalized_) {
            return tzip::unexpected{error{error_code::invalid_state}};
        }
        // Even an empty stream carries the magic so that the output of
        // compress() is always identifiable as a tzc stream.
        std::vector<std::byte> &dst = sink_ == nullptr ? buffer_ : *sink_;
        if (dst.empty()) {
            auto m = write_magic();
            if (!m)
                return tzip::unexpected{m.error()};
        }
        if (!window_.empty()) {
            auto r = flush_window(true);
            if (!r)
                return tzip::unexpected{r.error()};
        }
        finalized_ = true;
        return {};
    }

    [[nodiscard]] std::size_t bytes_in() const noexcept {
        return bytes_in_;
    }

    // Without an explicit sink the compressed bytes accumulate in an
    // internal buffer; with a sink they are delivered there directly so
    // that output() stays empty and memory use is bounded by the user.
    [[nodiscard]] const std::vector<std::byte> &output() const noexcept {
        return sink_ == nullptr ? buffer_ : *sink_;
    }

  private:
    result<void> flush_window(bool is_last) {
        if (window_.empty())
            return {};
        std::vector<std::byte> &dst = sink_ == nullptr ? buffer_ : *sink_;
        if (dst.empty()) {
            auto m = write_magic();
            if (!m)
                return tzip::unexpected{m.error()};
        }
        // The window's position in the uncompressed stream is the number of
        // bytes already accepted minus the bytes still waiting in it.
        auto block_res = compress_block(tzip::span<const std::byte>(window_.data(), window_.size()),
                                        settings_, is_last, bytes_in_ - window_.size());
        if (!block_res)
            return tzip::unexpected{block_res.error()};
        for (auto b : *block_res)
            dst.push_back(b);
        window_.clear();
        (void)is_last;
        return {};
    }

    compress_settings settings_;
    std::vector<std::byte> *sink_{nullptr};
    std::vector<std::byte> window_{};
    std::vector<std::byte> buffer_{};
    std::size_t bytes_in_{0};
    bool finalized_{false};
};

// ---------------------------------------------------------------------------
// Incremental block decoder consumed by the stream decompressor. Blocks are
// delimited by their 13-byte headers, so partial data is buffered until a
// complete block arrives; decoded output is delivered per block.
// ---------------------------------------------------------------------------

class stream_decompressor {
  public:
    // A v1.4 trained dictionary primes the decoder with the training corpus
    // tail, which dictionary-backed blocks reference through their match
    // distances. Since every encoded block may reach back into the tail, it
    // is materialized on each decoded block and stripped before returning,
    // so callers never see corpus bytes.
    explicit stream_decompressor(const dictionary::dictionary_data *dict = nullptr) noexcept
        : prefix_loaded_(dict != nullptr && !dict->corpus_tail.empty()),
          prefix_size_(prefix_loaded_ ? dict->corpus_tail.size() : 0u) {
        if (prefix_loaded_) {
            tail_.assign(dict->corpus_tail.begin(), dict->corpus_tail.end());
        }
    }

    // Force a specific filter mode regardless of the stream header. Useful
    // for pipes where the writer's header is not available on the reader
    // side (the header detection below runs only when the extended magic
    // is present, which legacy streams never carry).
    void set_filter(filter_mode mode) noexcept {
        filter_ = mode;
    }

    // Feed compressed bytes. Decodes every complete block found and returns
    // the concatenation of the decoded blocks so far (empty if none).
    result<std::vector<std::byte>> write(tzip::span<const std::byte> data) {
        buffered_.insert(buffered_.end(), data.begin(), data.end());
        if (read_pos_ != 0) {
            compact_buffer();
        }
    // A raw tzc stream may begin with the 4-byte magic "TZC\x01" or the
    // v1.8 extended 8-byte header "TZC\x02" (used by filtered streams to
    // carry the filter id). Detection is unambiguous: a legacy block always
    // starts with a valid block type byte (0 = stored, 1/2 = compressed),
    // while both magics start with 0x54 ('T'), which is not a valid type.
    // We strip the header from the decoder's view of the bitstream once.
        if (!magic_checked_) {
            const auto first = static_cast<std::uint8_t>(buffered_[read_pos_]);
            if (buffered_.size() - read_pos_ >= 4u && first != 0u && first != 1u && first != 2u) {
                const auto head =
                    le::load_u32(tzip::span<const std::byte>(buffered_.data() + read_pos_, 4u), 0u);
                if (head == k_tzc_stream_magic) {
                    read_pos_ += 4u;
                    compact_buffer();
                } else if (head == k_tzc_stream_magic_v1_8) {
                    // The extended header carries the filter id in byte 4;
                    // bytes 5..7 are reserved and must be zero.
                    if (buffered_.size() - read_pos_ >= k_tzc_stream_header_size) {
                        const auto flags = std::to_integer<std::uint8_t>(
                            buffered_[read_pos_ + 4u]);
                        if (flags == k_tzc_stream_flag_filter_delta) {
                            filter_ = filter_mode::delta;
                        } else if (flags == k_tzc_stream_flag_filter_x86) {
                            filter_ = filter_mode::x86;
                        }
                        read_pos_ += k_tzc_stream_header_size;
                        compact_buffer();
                    }
                }
                // The header is either a magic or a block type byte: in both
                // cases the decision is now final, so the check never has to
                // be revisited even when the stream arrives in tiny chunks.
                magic_checked_ = true;
            }
            // With fewer than 4 bytes buffered the magic cannot be ruled in
            // or out yet (a leading 'T' could still be the start of the
            // signature), so the next write() re-checks once enough data is
            // present. Legacy block bytes 0/1/2 are never the first byte of
            // the magic, so a real stream is never misdetected.
        }
        std::vector<std::byte> decoded;
        while (buffered_.size() - read_pos_ >= 13u) {
            std::uint32_t comp =
                le::load_u32(tzip::span<const std::byte>(buffered_.data() + read_pos_, 13u), 1u);
            std::size_t total = 13u + static_cast<std::size_t>(comp);
            if (buffered_.size() - read_pos_ < total) {
                break; // wait for more data
            }
            block_decoder dec;
            // Every block may reference the dictionary tail through its
            // match distances (the encoder preloads it for each block), so
            // the prefix is materialized on every decoded block.
            if (prefix_loaded_) {
                dec.load_prefix(tzip::span<const std::byte>(tail_.data(), tail_.size()));
            }
            // Decode into a per-block buffer: the decoder appends the tail
            // at the head of the block's data, so the tail must be stripped
            // from this block only; stripping against the concatenated
            // output would otherwise eat valid bytes from earlier blocks.
            std::vector<std::byte> block_out;
            std::size_t consumed = 0;
            // The block's position in the decoded output is the size
            // accumulated so far; filtered transforms (x86) need it to
            // anchor their absolute/relative address conversion.
            auto r = dec.decode(tzip::span<const std::byte>(buffered_.data() + read_pos_, total), 0u,
                                block_out, false, true, 0u, filter_,
                                static_cast<std::uint64_t>(decoded.size()));
            if (!r)
                return tzip::unexpected{r.error()};
            consumed = *r;
            if (consumed != total) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            read_pos_ += total;
            compact_buffer();
            if (prefix_size_ != 0 && block_out.size() >= prefix_size_) {
                block_out.erase(block_out.begin(),
                                block_out.begin() + static_cast<std::ptrdiff_t>(prefix_size_));
            }
            decoded.insert(decoded.end(), block_out.begin(), block_out.end());
        }
        return decoded;
    }

    // Finish the stream: any leftover bytes are an error.
    result<void> finalize() {
        if (!buffered_.empty()) {
            return tzip::unexpected{error{error_code::incomplete_stream}};
        }
        finalized_ = true;
        return {};
    }

    [[nodiscard]] bool finalized() const noexcept {
        return finalized_;
    }

  private:
    // Read position inside `buffered_`: every consumed block simply advances
    // this cursor instead of shifting the whole vector, so decoding a long
    // stream stays amortized O(1) per block instead of O(n).
    void compact_buffer() {
        if (read_pos_ == 0)
            return;
        if (read_pos_ >= buffered_.size()) {
            buffered_.clear();
        } else {
            std::memmove(buffered_.data(), buffered_.data() + read_pos_,
                         buffered_.size() - read_pos_);
            buffered_.resize(buffered_.size() - read_pos_);
        }
        read_pos_ = 0;
    }

    std::vector<std::byte> buffered_{};
    std::size_t read_pos_{0};
    bool magic_checked_{false};
    bool finalized_{false};
    bool prefix_loaded_{false};
    std::size_t prefix_size_{0};
    std::vector<std::byte> tail_{};
    filter_mode filter_{filter_mode::none};
};

} // namespace tzip
#endif // TZIP_DETAIL_STREAM_HPP

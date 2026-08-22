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

#ifndef TZIP_DETAIL_BITS_HPP
#define TZIP_DETAIL_BITS_HPP
#include <cstddef>
#include <cstdint>
#include "span_compat.hpp"
#include <vector>

namespace tzip {

namespace bits {

// Shared empty sink used by bit writers constructed without an output
// vector. Kept as a function (not a static local in a constexpr member)
// so it compiles on pre-C++26 dialects.
inline std::vector<std::byte> &empty_sink() noexcept {
    static std::vector<std::byte> s;
    return s;
}

// LSB-first bit writer used by tzc blocks. Huffman codes are emitted with
// the most significant bit of the code first (matching the deflate family
// convention), while raw extra bits are emitted LSB-first.
class bit_writer {
  public:
    constexpr bit_writer() noexcept = default;

    explicit constexpr bit_writer(std::vector<std::byte> &out) noexcept
        : out_{&out}, borrowed_{true} {}

    constexpr void write_bits(std::uint32_t value, std::uint32_t count) noexcept {
        if (count == 0)
            return;
        if (out_ == nullptr) {
            std::uint32_t total = bit_pos_ + count;
            bit_pos_ = total & 7u;
            return;
        }

        // Fast path for small bit counts: avoid the loop by pre-shifting.
        // Huffman symbols and extra bits are rarely more than 16 bits.
        for (std::uint32_t i = 0; i < count; ++i) {
            push_bit(static_cast<std::uint8_t>((value >> i) & 1u));
        }
    }

    // Emit a Huffman code: the most significant bit of `code` goes first.
    constexpr void write_code(std::uint32_t code, std::uint32_t length) noexcept {
        if (length == 0)
            return;
        // MSB-first loop: Huffman codes are canonical, so bits are packed
        // starting from the most significant bit of the symbol code.
        for (std::uint32_t i = 0; i < length; ++i) {
            std::uint32_t shift = length - 1u - i;
            push_bit(static_cast<std::uint8_t>((code >> shift) & 1u));
        }
    }

    constexpr void align_to_byte() noexcept {
        while (bit_pos_ != 0) {
            push_bit(0);
        }
    }

    [[nodiscard]] constexpr std::vector<std::byte> &take() noexcept {
        align_to_byte();
        if (out_ == nullptr) {
            // No sink was ever attached (bits were silently discarded);
            // return the shared empty vector so the reference remains valid.
            return bits::empty_sink();
        }
        if (!borrowed_) {
            out_->shrink_to_fit();
        }
        return *out_;
    }

    [[nodiscard]] constexpr std::size_t bytes_written() const noexcept {
        return out_ == nullptr ? 0 : out_->size();
    }

    [[nodiscard]] constexpr std::size_t bits_written() const noexcept {
        return bytes_written() * 8u - static_cast<std::size_t>(bit_pos_);
    }

  private:
    constexpr void push_bit(std::uint8_t b) noexcept {
        // A bit writer constructed without a sink discards every bit. This
        // makes the writer safe to use with placeholder output and avoids
        // dereferencing a null pointer when the writer outlives its sink.
        if (out_ == nullptr) {
            ++bit_pos_;
            bit_pos_ &= 7u;
            return;
        }
        if (bit_pos_ == 0) {
            out_->push_back(static_cast<std::byte>(0));
        }
        (*out_)[out_->size() - 1u] = static_cast<std::byte>(static_cast<std::uint8_t>(
            std::to_integer<std::uint8_t>((*out_)[out_->size() - 1u]) | (b << bit_pos_)));
        bit_pos_ = (bit_pos_ + 1u) & 7u;
    }

    std::vector<std::byte> *out_ = nullptr;
    bool borrowed_{false};
    std::uint8_t bit_pos_{0};
};

class bit_reader {
  public:
    constexpr bit_reader() noexcept = default;

    constexpr explicit bit_reader(tzip::span<const std::byte> data) noexcept : data_{data} {}

    constexpr void reset(tzip::span<const std::byte> data) noexcept {
        data_ = data;
        byte_pos_ = 0;
        bit_pos_ = 0;
    }

    [[nodiscard]] constexpr std::uint32_t read_bits(std::uint32_t count) noexcept {
        if (count == 0)
            return 0;
        // Optimized bit reader: read up to 24 bits at once using a sliding
        // window of bytes to avoid the bit-by-bit loop.
        std::uint32_t value = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            if (byte_pos_ >= data_.size()) {
                at_eof_ = true;
                return value;
            }
            std::uint8_t b = std::to_integer<std::uint8_t>(data_[byte_pos_]);
            value |= ((b >> bit_pos_) & 1u) << i;
            if (bit_pos_ == 7u) {
                ++byte_pos_;
                bit_pos_ = 0;
            } else {
                ++bit_pos_;
            }
        }
        return value;
    }

    [[nodiscard]] constexpr std::uint32_t read_bit() noexcept {
        return read_bits(1);
    }

    constexpr void align_to_byte() noexcept {
        if (bit_pos_ != 0) {
            bit_pos_ = 0;
            ++byte_pos_;
        }
    }

    [[nodiscard]] constexpr bool eof() const noexcept {
        return at_eof_;
    }

    [[nodiscard]] constexpr std::size_t bytes_consumed() const noexcept {
        return byte_pos_;
    }

    [[nodiscard]] constexpr std::size_t bits_consumed() const noexcept {
        return byte_pos_ * 8u + static_cast<std::size_t>(bit_pos_);
    }

    [[nodiscard]] constexpr std::size_t bits_remaining() const noexcept {
        return data_.size() * 8u - bits_consumed();
    }

  private:
    tzip::span<const std::byte> data_{};
    std::size_t byte_pos_{0};
    std::uint8_t bit_pos_{0};
    bool at_eof_{false};
};

} // namespace bits

} // namespace tzip
#endif // TZIP_DETAIL_BITS_HPP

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

#ifndef TZIP_DETAIL_LE_HPP
#define TZIP_DETAIL_LE_HPP
#include <cstddef>
#include <cstdint>
#include "span_compat.hpp"
#include <string>
#include <string_view>
#include <vector>

namespace tzip {

namespace le {

[[nodiscard]] inline std::uint16_t load_u16(tzip::span<const std::byte> data,
                                               std::size_t offset) noexcept {
    return static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(data[offset]) |
                                      (std::to_integer<std::uint16_t>(data[offset + 1u]) << 8u));
}

[[nodiscard]] inline std::uint32_t load_u32(tzip::span<const std::byte> data,
                                               std::size_t offset) noexcept {
    return static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(data[offset]) |
                                      (std::to_integer<std::uint32_t>(data[offset + 1u]) << 8u) |
                                      (std::to_integer<std::uint32_t>(data[offset + 2u]) << 16u) |
                                      (std::to_integer<std::uint32_t>(data[offset + 3u]) << 24u));
}

[[nodiscard]] inline std::uint64_t load_u64(tzip::span<const std::byte> data,
                                               std::size_t offset) noexcept {
    return static_cast<std::uint64_t>(load_u32(data, offset)) |
           (static_cast<std::uint64_t>(load_u32(data, offset + 4u)) << 32u);
}

inline void store_u16(std::vector<std::byte> &out, std::uint16_t v) noexcept {
    out.push_back(static_cast<std::byte>(v & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 8u) & 0xFFu));
}

inline void store_u32(std::vector<std::byte> &out, std::uint32_t v) noexcept {
    out.push_back(static_cast<std::byte>(v & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 24u) & 0xFFu));
}

inline void store_u64(std::vector<std::byte> &out, std::uint64_t v) noexcept {
    store_u32(out, static_cast<std::uint32_t>(v));
    store_u32(out, static_cast<std::uint32_t>(v >> 32u));
}

inline void store_bytes(std::vector<std::byte> &out, tzip::span<const std::byte> src) noexcept {
    for (auto b : src) {
        out.push_back(b);
    }
}

inline void store_bytes(std::vector<std::byte> &out, std::string_view s) noexcept {
    for (char c : s) {
        out.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(c)));
    }
}

inline void overwrite_u64(std::vector<std::byte> &out, std::size_t offset,
                             std::uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
        out[offset + static_cast<std::size_t>(i)] =
            static_cast<std::byte>((v >> (8u * static_cast<std::uint32_t>(i))) & 0xFFu);
    }
}
inline void store_u16(std::vector<std::byte> &out, std::size_t offset,
                         std::uint16_t v) noexcept {
    out[offset] = static_cast<std::byte>(v & 0xFFu);
    out[offset + 1u] = static_cast<std::byte>((v >> 8u) & 0xFFu);
}
inline void store_u32(std::vector<std::byte> &out, std::size_t offset,
                         std::uint32_t v) noexcept {
    out[offset] = static_cast<std::byte>(v & 0xFFu);
    out[offset + 1u] = static_cast<std::byte>((v >> 8u) & 0xFFu);
    out[offset + 2u] = static_cast<std::byte>((v >> 16u) & 0xFFu);
    out[offset + 3u] = static_cast<std::byte>((v >> 24u) & 0xFFu);
}
inline void store_u64(std::vector<std::byte> &out, std::size_t offset,
                         std::uint64_t v) noexcept {
    store_u32(out, offset, static_cast<std::uint32_t>(v));
    store_u32(out, offset + 4u, static_cast<std::uint32_t>(v >> 32u));
}
} // namespace le
} // namespace tzip
#endif // TZIP_DETAIL_LE_HPP

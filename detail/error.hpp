/*
   TZIP — Turbo ZIP. Header-only, zero-dependency lossless compression
   library and archive format for C++26 (C++17-compatible fallback build).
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
   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR DATA, OR BUSINESS
   INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
   IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
   OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
   ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - TZIP source repository : https://github.com/Llucs/tzip
*/

#ifndef TZIP_DETAIL_ERROR_HPP
#define TZIP_DETAIL_ERROR_HPP
#include <cstdint>
#include <string>
#include <system_error>
#include <string_view>
#include <version>
#if defined(__cpp_lib_expected) && (__cpp_lib_expected >= 202202L)
#include <expected>
#define TZIP_EXPECTED_IN_NAMESPACE std
#else
#include "expected.hpp"
#define TZIP_EXPECTED_IN_NAMESPACE tzip::fallback
#endif

namespace tzip {

// ---------------------------------------------------------------------------
// Error model — tzip::expected based (TZIP_EXPECTED is the concrete type:
// the standard tzip::expected when available, otherwise the bundled
// minimal fallback from detail/expected.hpp). result<T> is always
// tzip::expected<T, error>, so callers never touch the namespace.
// ---------------------------------------------------------------------------

// C++17 class template argument deduction is only available for class
// templates, not alias templates (P1021 lands with C++20). On compilers
// where std::expected is an alias template (like libc++), or where CTAD
// on aliases is not yet available, we wrap the unexpected type in a
// concrete class so that `tzip::unexpected{error{}}` call sites deduce
// correctly across all toolchains.
template <typename E>
class unexpected : public TZIP_EXPECTED_IN_NAMESPACE::unexpected<E> {
  public:
    constexpr unexpected() noexcept = default;
    constexpr unexpected(const E &e) noexcept(std::is_nothrow_copy_constructible_v<E>)
        : TZIP_EXPECTED_IN_NAMESPACE::unexpected<E>(e) {}
    constexpr unexpected(E &&e) noexcept(std::is_nothrow_move_constructible_v<E>)
        : TZIP_EXPECTED_IN_NAMESPACE::unexpected<E>(std::move(e)) {}
    using TZIP_EXPECTED_IN_NAMESPACE::unexpected<E>::error;
};
template <typename E>
unexpected(E) -> unexpected<E>;

enum class error_code : std::uint8_t {
    ok = 0,
    io_error = 1,
    file_not_found = 2,
    invalid_signature = 3,
    unsupported_version = 4,
    corrupt_data = 5,
    checksum_mismatch = 6,
    unexpected_end_of_data = 7,
    invalid_argument = 8,
    out_of_memory = 9,
    buffer_too_small = 10,
    entry_not_found = 11,
    duplicate_entry = 12,
    not_open = 13,
    invalid_state = 14,
    exceeds_max_size = 15,
    compression_failed = 16,
    decompression_failed = 17,
    invalid_block_type = 18,
    invalid_huffman_table = 19,
    incomplete_stream = 20,
    path_traversal = 21,
    invalid_encoding = 22,
    invalid_dictionary = 23,
};

class error {
  public:
    constexpr error() noexcept = default;
    constexpr explicit error(error_code c) noexcept : code_{c} {}
    constexpr error(error_code c, std::size_t block) noexcept : code_{c}, block_index_{block},
                                                                has_block_{true} {}

    [[nodiscard]] constexpr error_code code() const noexcept {
        return code_;
    }
    [[nodiscard]] constexpr bool ok() const noexcept {
        return code_ == error_code::ok;
    }

    // Block index where the error was detected (valid when
    // has_block_index() is true). The parallel decoder and the archive
    // reader fill this in so a bad CRC points at the exact block.
    [[nodiscard]] constexpr std::size_t block_index() const noexcept {
        return block_index_;
    }
    [[nodiscard]] constexpr bool has_block_index() const noexcept {
        return has_block_;
    }

    // Text description including the failing block index when known,
    // e.g. "corrupt data (block 12)".
    [[nodiscard]] std::string message() const {
        std::string s{message_code()};
        if (has_block_)
            s += " (block " + std::to_string(block_index_) + ")";
        return s;
    }

    [[nodiscard]] constexpr bool operator==(const error &other) const noexcept {
        return code_ == other.code_ && block_index_ == other.block_index_ &&
               has_block_ == other.has_block_;
    }

  private:
    [[nodiscard]] constexpr std::string_view message_code() const noexcept {
        switch (code_) {
            case error_code::ok:
                return "ok";
            case error_code::io_error:
                return "io error";
            case error_code::file_not_found:
                return "file not found";
            case error_code::invalid_signature:
                return "invalid tzip signature";
            case error_code::unsupported_version:
                return "unsupported tzip version";
            case error_code::corrupt_data:
                return "corrupt data";
            case error_code::checksum_mismatch:
                return "checksum mismatch";
            case error_code::unexpected_end_of_data:
                return "unexpected end of data";
            case error_code::invalid_argument:
                return "invalid argument";
            case error_code::out_of_memory:
                return "out of memory";
            case error_code::buffer_too_small:
                return "buffer too small";
            case error_code::entry_not_found:
                return "entry not found";
            case error_code::duplicate_entry:
                return "duplicate entry";
            case error_code::not_open:
                return "archive not open";
            case error_code::invalid_state:
                return "invalid state";
            case error_code::exceeds_max_size:
                return "exceeds maximum size";
            case error_code::compression_failed:
                return "compression failed";
            case error_code::decompression_failed:
                return "decompression failed";
            case error_code::invalid_block_type:
                return "invalid block type";
            case error_code::invalid_huffman_table:
                return "invalid huffman table";
            case error_code::incomplete_stream:
                return "incomplete stream";
            case error_code::path_traversal:
                return "path traversal detected";
            case error_code::invalid_encoding:
                return "invalid utf-8 encoding";
            case error_code::invalid_dictionary:
                return "invalid dictionary";
        }
        return "unknown";
    }

    [[nodiscard]] constexpr operator error_code() const noexcept {
        return code_;
    }

  private:
    error_code code_{error_code::ok};
    std::size_t block_index_{0};
    bool has_block_{false};
};

template <typename T>
using expected = TZIP_EXPECTED_IN_NAMESPACE::expected<T, error>;

// result<T> is the public error type used across the whole API.
template <typename T> using result = expected<T>;

inline constexpr error k_ok{};

} // namespace tzip

namespace std {

template <> struct is_error_code_enum<tzip::error_code> : std::true_type {};

} // namespace std
#endif // TZIP_DETAIL_ERROR_HPP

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

#ifndef TZIP_DETAIL_ARCHIVE_FORMAT_HPP
#define TZIP_DETAIL_ARCHIVE_FORMAT_HPP
#include <array>
#include <cstddef>
#include <cstdint>
#include "span_compat.hpp"
#include <string>
#include <string_view>
#include <vector>

#include "compat_constants.hpp"
#include "crc32.hpp"
#include "error.hpp"
#include "le.hpp"
#include "utf8.hpp"
#include "version.hpp"

namespace tzip {

// 8-byte signature bytes.
inline constexpr std::uint64_t k_signature = 0x33221100'50495A54ull;        // "TZIP\0\x11\x22\x33"
inline constexpr std::uint64_t k_index_signature = 0x00584449'50495A54ull;  // "TZIPIDX\0"
inline constexpr std::uint64_t k_footer_signature = 0x00444E45'50495A54ull; // "TZIPEND\0"

inline constexpr std::size_t k_archive_header_size = 56u;
inline constexpr std::size_t k_entry_local_header_min = 34u; // 2 + name + 4 + 8 + 8 + 4 + 8
inline constexpr std::size_t k_block_index_entry = 8u;       // comp(4) + uncomp(4)
inline constexpr std::size_t k_central_entry_size =
    44u; // hash(8)+offset(8)+size(8)+crc(4)+mode(4)+mtime(8)+name_len(4)
inline constexpr std::size_t k_footer_size =
    32u; // sig(8)+index_offset(8)+index_size(8)+index_crc(4)+archive_crc(4)

// SHA-256 digest appended after an entry's block index when the archive
// carries the k_archive_flag_sha256 header flag (v1.8, improvement #7).
inline constexpr std::size_t k_entry_sha256_size = 32u;

struct entry_info {
    std::string name{};
    std::uint64_t size{0};
    std::uint64_t compressed_size{0};
    std::uint64_t mtime_ns{0};
    std::uint32_t mode{0644};
    std::uint32_t crc32{0};
    std::array<std::uint8_t, 32> sha256{}; // filled when the archive uses
                                           // the SHA-256 checksum mode
                                           // (v1.8, improvement #7)
    bool has_sha256{false};
    std::uint64_t name_hash{0};
    std::uint64_t local_offset{0};
    std::uint64_t blocks_offset{0};
    std::uint32_t block_count{0};
    std::vector<std::pair<std::uint32_t, std::uint32_t>> blocks{}; // compressed, uncompressed
};

// Block-level verification status produced by archive_reader::repair_entry.
// Blocks whose bitstream could be decoded and whose decoded bytes match
// the CRC stored in the on-disk block header report ok = true. A bad block
// does not invalidate the others, so a partially corrupted archive can
// still yield recoverable content.
struct block_repair_report {
    struct block_status {
        std::uint32_t index{0};
        bool ok{false};
        std::uint64_t expected_bytes{0};  // uncomp size stored in the block
        std::uint64_t decoded_bytes{0};   // bytes actually decoded
        std::uint64_t recovered_bytes{0}; // best-effort bytes salvaged from a
                                          // damaged block (rebuild mode only;
                                          // uncertified — no CRC coverage)
        bool partial{false};              // true when recovered_bytes came from
                                          // a block whose payload failed CRC
    };
    std::vector<block_status> blocks{};
    std::vector<std::byte> recovered{}; // concatenated bytes from ok blocks
    std::size_t recovered_bytes{0};
    std::size_t expected_bytes{0}; // entry size
    bool recoverable{false};       // every block verified and decoded
                                   // to the exact expected size
};

struct archive_info {
    std::uint32_t version{0};
    std::uint32_t flags{0}; // bits 0..2 carry v1.8 features; see
                            // k_archive_flag_filter_* in archive.hpp
    std::uint64_t block_size{k_default_block_size};
    std::uint64_t index_offset{0};
    std::uint64_t index_size{0};
    std::uint64_t archive_size{0};
    std::uint32_t entry_count{0};
    std::uint32_t header_crc{0};
};
// 1.0 backward-compatibility reader (header/footer/central index layouts
// used by TZIP 1.0 archives). Included after the struct definitions so
// that its functions can take entry_info/archive_info, while the write
// paths in archive_serial below remain 1.1-only.
#include "archive_compat.hpp"

namespace archive_serial {

// Appends exactly k_archive_header_size bytes to `out`. The caller MUST pass
// an empty vector (or one whose trailing bytes are intended to be overwritten
// by the header's own CRC) — pre-sizing the vector to k_archive_header_size
// would duplicate the header's leading zeros on the wire.
inline void write_archive_header(std::vector<std::byte> &out, const archive_info &info,
                                 std::uint32_t header_crc = 0u) {
    out.reserve(out.size() + k_archive_header_size);
    std::size_t start = out.size();
    std::uint64_t sig = k_signature;
    for (int i = 0; i < 8; ++i) {
        out.push_back(
            static_cast<std::byte>((sig >> (8u * static_cast<std::uint32_t>(i))) & 0xFFu));
    }
    le::store_u32(out, info.version);
    le::store_u32(out, info.flags);
    le::store_u64(out, info.block_size);
    le::store_u64(out, info.index_offset);
    le::store_u64(out, info.index_size);
    le::store_u64(out, info.archive_size);
    le::store_u32(out, info.entry_count);
    if (header_crc == 0u) {
        header_crc = crc32::compute_best(
            tzip::span<const std::byte>(out.data() + start, k_archive_header_size - 4u));
    }
    le::store_u32(out, header_crc);
}

inline result<archive_info> read_archive_header(tzip::span<const std::byte> data) {
    // v1.0 archives wrote a shorter 24-byte header (magic + version + flags
    // + block_size + index_offset) with no header CRC and no entry count;
    // the version field is the only discriminator, so peek it after the
    // magic check and dispatch to the compat parser when it is 1.0.
    if (data.size() < 12u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = 0;
    for (int i = 0; i < 8; ++i) {
        sig |= static_cast<std::uint64_t>(
                   std::to_integer<std::uint8_t>(data[static_cast<std::size_t>(i)]))
               << (8u * static_cast<std::uint32_t>(i));
    }
    // TZIP 1.0 archives carry the original "TZIPSIGN" magic (with the 1.0
    // flag byte) and a shorter 32-byte header; the magic itself is the
    // primary discriminator, with the version field as the secondary one.
    if (sig == archive_compat::k_compat_signature) {
        return archive_compat::read_archive_header_v1(data);
    }
    if (sig != k_signature) {
        return tzip::unexpected{error{error_code::invalid_signature}};
    }
    std::uint32_t version = le::load_u32(data, 8u);
    if (version == tzip::k_version_v1_0) {
        return archive_compat::read_archive_header_v1(data);
    }
    if (data.size() < k_archive_header_size) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    archive_info info;
    info.version = version;
    info.flags = le::load_u32(data, 12u);
    info.block_size = le::load_u64(data, 16u);
    info.index_offset = le::load_u64(data, 24u);
    info.index_size = le::load_u64(data, 32u);
    info.archive_size = le::load_u64(data, 40u);
    info.entry_count = le::load_u32(data, 48u);
    info.header_crc = le::load_u32(data, 52u);
    std::uint32_t expected_crc =
        crc32::compute_best(tzip::span<const std::byte>(data.data(), k_archive_header_size - 4u));
    if (expected_crc != info.header_crc) {
        return tzip::unexpected{error{error_code::checksum_mismatch}};
    }
    if (info.version == 0 || info.version > tzip::k_version_code) {
        return tzip::unexpected{error{error_code::unsupported_version}};
    }
    if (info.block_size < k_min_block_uncompressed || info.block_size > k_max_block_uncompressed) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    return info;
}

inline void write_entry_header(std::vector<std::byte> &out, const entry_info &entry) {
    std::uint16_t name_len =
        static_cast<std::uint16_t>(std::min<std::size_t>(entry.name.size(), k_max_filename));
    le::store_u16(out, name_len);
    le::store_bytes(out, entry.name.substr(0, name_len));
    le::store_u32(out, entry.mode);
    le::store_u64(out, entry.mtime_ns);
    le::store_u64(out, entry.size);
    le::store_u32(out, entry.crc32);
    le::store_u64(out, entry.blocks_offset);
}

inline result<entry_info> read_entry_header(tzip::span<const std::byte> data, std::size_t offset) {
    if (data.size() < offset + 2u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    entry_info e;
    std::uint16_t name_len = le::load_u16(data, offset);
    std::size_t pos = offset + 2u;
    if (name_len > k_max_filename || data.size() < pos + name_len + 32u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    e.name.resize(name_len);
    for (std::uint16_t i = 0; i < name_len; ++i) {
        e.name[i] = static_cast<char>(std::to_integer<std::uint8_t>(data[pos + i]));
    }
    if (!utf8::is_valid(e.name)) {
        return tzip::unexpected{error{error_code::invalid_encoding}};
    }
    pos += name_len;
    e.mode = le::load_u32(data, pos);
    pos += 4u;
    e.mtime_ns = le::load_u64(data, pos);
    pos += 8u;
    e.size = le::load_u64(data, pos);
    pos += 8u;
    e.crc32 = le::load_u32(data, pos);
    pos += 4u;
    e.blocks_offset = le::load_u64(data, pos);
    pos += 8u;
    return e;
}

inline void write_block_index(std::vector<std::byte> &out,
                              const std::vector<std::pair<std::uint32_t, std::uint32_t>> &blocks) {
    le::store_u32(out, static_cast<std::uint32_t>(blocks.size()));
    for (const auto &[comp, uncomp] : blocks) {
        le::store_u32(out, comp);
        le::store_u32(out, uncomp);
    }
}

// Reads the entry block index written by write_block_index: 4-byte count
// followed by count pairs of (comp_size, uncomp_size).
[[nodiscard]] inline result<std::vector<std::pair<std::uint32_t, std::uint32_t>>>
read_block_index(tzip::span<const std::byte> data, std::size_t offset) {
    if (data.size() < offset + 4u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint32_t count = le::load_u32(data, offset);
    if (count == 0u || count > 1u << 28u) {
        return tzip::unexpected{error{error_code::corrupt_data}};
    }
    if (data.size() < offset + 4u + static_cast<std::size_t>(count) * k_block_index_entry) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> blocks;
    blocks.reserve(count);
    std::size_t pos = offset + 4u;
    for (std::uint32_t i = 0; i < count; ++i) {
        blocks.emplace_back(le::load_u32(data, pos), le::load_u32(data, pos + 4u));
        pos += k_block_index_entry;
    }
    return blocks;
}

inline void write_central_index(std::vector<std::byte> &out,
                                const std::vector<entry_info> &entries) {
    std::size_t start = out.size();
    std::uint64_t sig = k_index_signature;
    for (int i = 0; i < 8; ++i) {
        out.push_back(
            static_cast<std::byte>((sig >> (8u * static_cast<std::uint32_t>(i))) & 0xFFu));
    }
    le::store_u32(out, static_cast<std::uint32_t>(entries.size()));
    for (const auto &e : entries) {
        le::store_u64(out, e.name_hash);
        le::store_u64(out, e.local_offset);
        le::store_u64(out, e.size);
        le::store_u32(out, e.crc32);
        le::store_u32(out, e.mode);
        le::store_u64(out, e.mtime_ns);
        std::uint16_t name_len =
            static_cast<std::uint16_t>(std::min<std::size_t>(e.name.size(), k_max_filename));
        le::store_u16(out, name_len);
        le::store_u16(out, 0u); // padding to maintain 4-byte alignment
        le::store_bytes(out, std::string_view(e.name).substr(0, name_len));
    }
    std::uint32_t crc =
        crc32::compute_best(tzip::span<const std::byte>(out.data() + start, out.size() - start));
    le::store_u32(out, crc);
}

// Reads the central index. Version-aware: archives written by TZIP 1.0
// (version 0x00010000) use a name-first entry layout without per-entry
// offsets, while 1.1 archives use the fixed 44-byte layout with mtime and
// local/block offsets. The writer always emits the 1.1 layout.
inline result<std::vector<entry_info>>
read_central_index(tzip::span<const std::byte> data, std::size_t offset, std::size_t size,
                   std::uint32_t version = tzip::k_version_code) {
    if (version == tzip::k_version_v1_0) {
        return archive_compat::read_central_index_v1(data, offset, size);
    }
    if (size < 12u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = 0;
    for (int i = 0; i < 8; ++i) {
        sig |= static_cast<std::uint64_t>(
                   std::to_integer<std::uint8_t>(data[offset + static_cast<std::size_t>(i)]))
               << (8u * static_cast<std::uint32_t>(i));
    }
    if (sig != k_index_signature) {
        return tzip::unexpected{error{error_code::invalid_signature}};
    }
    std::uint32_t count = le::load_u32(data, offset + 8u);
    std::vector<entry_info> entries;
    entries.reserve(count);
    std::size_t pos = offset + 12u;
    std::uint32_t expected_crc = le::load_u32(data, offset + size - 4u);
    std::uint32_t crc =
        crc32::compute_best(tzip::span<const std::byte>(data.data() + offset, size - 4u));
    if (crc != expected_crc) {
        return tzip::unexpected{error{error_code::checksum_mismatch}};
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        if (pos + 44u > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        entry_info e;
        e.name_hash = le::load_u64(data, pos);
        pos += 8u;
        e.local_offset = le::load_u64(data, pos);
        pos += 8u;
        e.size = le::load_u64(data, pos);
        pos += 8u;
        e.crc32 = le::load_u32(data, pos);
        pos += 4u;
        e.mode = le::load_u32(data, pos);
        pos += 4u;
        e.mtime_ns = le::load_u64(data, pos);
        pos += 8u;
        std::uint16_t name_len = le::load_u16(data, pos);
        pos += 4u; // skip 16-bit name_len + 16-bit padding
        if (name_len > k_max_filename || pos + name_len > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        e.name.resize(name_len);
        for (std::uint32_t k = 0; k < name_len; ++k) {
            e.name[k] = static_cast<char>(std::to_integer<std::uint8_t>(data[pos + k]));
        }
        if (!utf8::is_valid(e.name)) {
            return tzip::unexpected{error{error_code::invalid_encoding}};
        }
        pos += name_len;
        entries.push_back(std::move(e));
    }
    return entries;
}

inline void write_footer(std::vector<std::byte> &out, std::uint64_t index_offset,
                         std::uint64_t index_size, std::uint32_t index_crc,
                         std::uint32_t archive_crc) {
    std::uint64_t sig = k_footer_signature;
    for (int i = 0; i < 8; ++i) {
        out.push_back(
            static_cast<std::byte>((sig >> (8u * static_cast<std::uint32_t>(i))) & 0xFFu));
    }
    le::store_u64(out, index_offset);
    le::store_u64(out, index_size);
    le::store_u32(out, index_crc);
    le::store_u32(out, archive_crc);
}

// Locate the footer by scanning backward from the end of the archive.
// Version-aware: TZIP 1.0 footers are 24 bytes (signature + index offset +
// index size + archive size, no CRCs), while 1.1 footers are 32 bytes and
// carry the index and archive CRCs. The footer layout is selected by the
// header version; both layouts share the same 8-byte signature.
inline result<std::array<std::uint64_t, 4>>
read_footer(tzip::span<const std::byte> data, std::uint32_t version = tzip::k_version_code) {
    if (version == tzip::k_version_v1_0) {
        auto v1 = archive_compat::read_footer_v1(data);
        if (!v1) {
            return tzip::unexpected{v1.error()};
        }
        // Pad to the same 4-element shape the caller expects: index offset,
        // index size, index CRC (none in 1.0), archive CRC (none in 1.0).
        std::array<std::uint64_t, 4> v{};
        v[0] = (*v1)[0];
        v[1] = (*v1)[1];
        v[2] = 0u;
        v[3] = 0u;
        return v;
    }
    if (data.size() < 32u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::size_t max_scan = std::min<std::size_t>(data.size() - 8u, 65536u);
    for (std::size_t i = 0; i < max_scan; ++i) {
        std::size_t base = data.size() - 8u - i;
        std::uint64_t sig = 0;
        for (int j = 0; j < 8; ++j) {
            sig |= static_cast<std::uint64_t>(
                       std::to_integer<std::uint8_t>(data[base + static_cast<std::size_t>(j)]))
                   << (8u * static_cast<std::uint32_t>(j));
        }
        if (sig == k_footer_signature && base + k_footer_size <= data.size()) {
            std::array<std::uint64_t, 4> v{};
            v[0] = le::load_u64(data, base + 8u);
            v[1] = le::load_u64(data, base + 16u);
            v[2] = static_cast<std::uint64_t>(le::load_u32(data, base + 24u));
            v[3] = static_cast<std::uint64_t>(le::load_u32(data, base + 28u));
            if (v[0] + v[1] <= base + 8u && v[0] + v[1] + k_footer_size <= data.size()) {
                return v;
            }
        }
    }
    return tzip::unexpected{error{error_code::invalid_signature}};
}

} // namespace archive_serial

} // namespace tzip

#endif // TZIP_DETAIL_ARCHIVE_FORMAT_HPP

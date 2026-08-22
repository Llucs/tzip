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

#ifndef TZIP_DETAIL_ARCHIVE_COMPAT_HPP
#define TZIP_DETAIL_ARCHIVE_COMPAT_HPP
// TZIP 1.1 — backward compatibility with archives written by TZIP 1.0.
//
// Version 1.0 used a different wire layout, verified against the original
// 1.0 source (lib/format/format.{hpp,cpp}, lib/archive/archive.{hpp,cpp}):
//   header  32 B — sig("TZIPSIGN" with flag byte)+version(4)+flags(4)+
//             block_size(8)+index_offset(8); no header CRC, no entry count.
//   entry data — blocks begin immediately after the header; there are NO
//             per-entry local headers. Entries' blocks are laid out
//             contiguously and the central index is the only source of
//             entry metadata. The 1.0 reader restarts scanning at the
//             header for every entry, so entries must be read in archive
//             order — this reader reproduces that exact sequencing.
//   blocks  16 B headers — type(1)+pad(1)+comp(4)@2+uncomp(4)@6+crc(4)@10.
//             The per-block CRC was stored but never verified by 1.0.
//   index   sig("TZIPIDX\0")+count(4)+entries+idx_crc(4). Entries are
//             name_len(2)+name+total_compressed(8)+total_uncompressed(8)+
//             block_count(4)+mtime_ns(8)+mode(4)+name_hash(8)+crc32(4)+
//             size(8).
//   footer  32 B — sig("TZIPEND\0")+index_offset(8)+index_size(8)+
//             archive_size(8); no CRCs.
//
// The 1.1 codec (TZC) itself did not change, so every 1.0 block can still
// be decoded by the 1.1 decoder. This module adds version-aware *readers*
// only; archives continue to be written exclusively in the 1.1 layout so
// the container format stays simple and self-describing.
// NOTE: this header is included by archive_format.hpp itself, so it must
// NOT include archive_format.hpp back (circular dependency). The three
// magic constants below mirror archive_format.hpp's 1.1 values but use the
// signature bytes the 1.0 writer actually emitted — archive_format.hpp and
// this header MUST stay synchronized with the published wire format.
#include "compat_constants.hpp"
#include "crc32.hpp"
#include "error.hpp"
#include "hash.hpp"
#include "le.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include "span_compat.hpp"
#include <string>
#include <system_error>
#include <vector>
// The magic bytes are the real 1.0 signatures from lib/format/format.cpp:
// archive: "TZIP" | "SIGN" with the 0x01000000 flag byte ORed into the
//          second half; index: "TZIPIDX\0"; footer: "TZIPEND\0".
// This header is only ever included while namespace tzip is already
// open (by archive_format.hpp and tzip.hpp), so it declares its contents
// directly in namespace archive_compat without re-opening namespace tzip.
namespace archive_compat {
inline constexpr std::uint64_t k_compat_signature = 0x4E474953'51495A54ull;
inline constexpr std::uint64_t k_compat_index_signature = 0x00584449'50495A54ull;
inline constexpr std::uint64_t k_compat_footer_signature = 0x00444E45'50495A54ull;
// Fixed size of a 1.0 central-index entry after its name (all fields):
// total_compressed(8)+total_uncompressed(8)+block_count(4)+mtime_ns(8)+
// mode(4)+name_hash(8)+crc32(4)+size(8) = 52 bytes.
inline constexpr std::size_t k_v1_central_entry_tail = 8u + 8u + 4u + 8u + 4u + 8u + 4u + 8u;
// 1.0 archive header: magic(8)+version(4)+flags(4)+block_size(8)+index_offset(8).
// No header CRC and no entry count — the reader derives both from the index.
[[nodiscard]] inline result<archive_info> read_archive_header_v1(tzip::span<const std::byte> data) {
    if (data.size() < k_v1_header_size) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = le::load_u64(data, 0u);
    if (sig != k_compat_signature) {
        return tzip::unexpected{error{error_code::invalid_signature}};
    }
    archive_info info;
    info.version = le::load_u32(data, 8u);
    info.flags = le::load_u32(data, 12u);
    info.block_size = le::load_u64(data, 16u);
    info.index_offset = le::load_u64(data, 24u);
    if (info.version == 0 || info.version > k_version_v1_1) {
        return tzip::unexpected{error{error_code::unsupported_version}};
    }
    if (info.block_size < 1024u || info.block_size > 1u << 24u) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    info.header_crc = 0u;  // 1.0 headers carry no CRC
    info.entry_count = 0u; // 1.0 headers carry no count
    info.index_size = 0u;  // only known after the footer is parsed
    info.archive_size = 0u;
    return info;
}
// 1.0 footer: magic(8)+index_offset(8)+index_size(8)+archive_size(8). No CRCs.
[[nodiscard]] inline result<std::array<std::uint64_t, 3>>
read_footer_v1(tzip::span<const std::byte> data) {
    if (data.size() < k_v1_footer_size) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = le::load_u64(data, data.size() - k_v1_footer_size);
    if (sig != k_compat_footer_signature) {
        return tzip::unexpected{error{error_code::invalid_signature}};
    }
    std::array<std::uint64_t, 3> v{};
    v[0] = le::load_u64(data, data.size() - k_v1_footer_size + 8u);
    v[1] = le::load_u64(data, data.size() - k_v1_footer_size + 16u);
    v[2] = le::load_u64(data, data.size() - k_v1_footer_size + 24u);
    if (v[0] + v[1] + k_v1_footer_size != data.size()) {
        return tzip::unexpected{error{error_code::corrupt_data}};
    }
    return v;
}
// 1.0 central index: sig(8)+count(4)+entries+idx_crc(4). Entries are
// name-first with block aggregates (total compressed/uncompressed, block
// count) and per-entry metadata (mtime, mode, name hash, entry CRC, size).
//
// Per the 1.0 reader's design, entries' blocks occupy the archive body
// contiguously with NO local headers; each entry starts where the previous
// one's blocks ended. This rebuilds the per-entry layout (local_offset,
// blocks_offset, block_count) so the 1.1 read() path — which walks the
// block chain via the block index — works uniformly for both versions.
[[nodiscard]] inline result<std::vector<entry_info>>
read_central_index_v1(tzip::span<const std::byte> data, std::size_t offset, std::size_t size) {
    if (size < 12u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = le::load_u64(data, offset);
    if (sig != k_compat_index_signature) {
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
    std::uint64_t local_cursor = k_v1_header_size;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (pos + 2u > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        std::uint16_t name_len = le::load_u16(data, pos);
        pos += 2u;
        if (name_len > 32767u || pos + name_len > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        entry_info e;
        e.name.resize(name_len);
        for (std::uint16_t k = 0; k < name_len; ++k) {
            e.name[k] = static_cast<char>(std::to_integer<std::uint8_t>(data[pos + k]));
        }
        if (!utf8::is_valid(e.name)) {
            return tzip::unexpected{error{error_code::invalid_encoding}};
        }
        pos += name_len;
        if (pos + k_v1_central_entry_tail > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        std::uint64_t total_compressed = le::load_u64(data, pos);
        pos += 8u;
        // total_uncompressed(8): the 1.0 writer stored the entry's raw
        // size here; capture it as uncompressed_total for the validation
        // that runs once e.size is available.
        std::uint64_t uncompressed_total = le::load_u64(data, pos);
        pos += 8u;
        std::uint32_t block_count = le::load_u32(data, pos);
        pos += 4u;
        e.mtime_ns = le::load_u64(data, pos);
        pos += 8u;
        e.mode = le::load_u32(data, pos);
        pos += 4u;
        e.name_hash = le::load_u64(data, pos);
        pos += 8u;
        e.crc32 = le::load_u32(data, pos);
        pos += 4u;
        e.size = le::load_u64(data, pos);
        pos += 8u;
        e.local_offset = local_cursor;
        e.block_count = block_count;
        if (uncompressed_total != e.size) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        // In 1.0, blocks for entry i start where entry i-1's blocks ended.
        // The 1.0 reader used the central index's total_uncompressed as the
        // entry's expected size; the compressed footprint is only known by
        // walking the block headers, which is what the per-block CRC audit
        // does anyway. `blocks_offset` is left as local_offset and the 1.1
        // read() path discovers each block header's compressed size on the
        // fly, stopping when the decoded total reaches `size`.
        e.blocks_offset = local_cursor;
        e.compressed_size = total_compressed;
        // The 1.0 reader had no bound on where an entry's blocks end, so
        // the reader here computes it conservatively from the next entry
        // (or the index) — but only the current entry's metadata is needed
        // by the read path; the cursor advances by nothing here because
        // 1.0 provides no per-entry compressed total. Instead, the read()
        // implementation stops after block_count blocks or `size` bytes.
        local_cursor += total_compressed;
        (void)i;
        entries.push_back(std::move(e));
    }
    return entries;
}
// ---------------------------------------------------------------------------
// Small v1.0 writer helpers — used by the test suite (and scripts) to build
// archives in the published 1.0 wire layout so the 1.1 reader's backward
// compatibility path can be exercised end-to-end. Archives created by the
// library itself always use the 1.1 layout.
// ---------------------------------------------------------------------------

// 1.0 archive header: magic(8)+version(4)+flags(4)+block_size(8)+index_offset(8).
inline void write_archive_header_v1(std::vector<std::byte> &out, std::uint64_t block_size) {
    out.resize(out.size() + 32u, std::byte{0});
    std::size_t base = out.size() - 32u;
    le::store_u64(out, base, k_compat_signature);
    le::store_u32(out, base + 8u, static_cast<std::uint32_t>(k_version_v1_0));
    le::store_u32(out, base + 12u, 0u);
    le::store_u64(out, base + 16u, block_size);
    le::store_u64(out, base + 24u, 0u); // index_offset patched after writing
}

inline void patch_v1_header_index_offset(std::vector<std::byte> &out, std::uint64_t index_offset) {
    le::store_u64(out, 24u, index_offset);
}

// 1.0 block header: type(1)+pad(1)+comp(4)@2+uncomp(4)@6+crc(4)@10. Type 0
// is a stored block (raw bytes follow the header); type 2 is a compressed
// block (the raw bitstream follows, with no embedded tzc block header).
inline void write_block_header_v1(std::vector<std::byte> &out, std::uint8_t type,
                                  std::uint32_t comp, std::uint32_t uncomp,
                                  std::uint32_t crc32_value) {
    out.resize(out.size() + k_v1_block_header_size, std::byte{0});
    std::size_t base = out.size() - k_v1_block_header_size;
    out[base] = static_cast<std::byte>(type);
    out[base + 1u] = std::byte{0};
    le::store_u32(out, base + 2u, comp);
    le::store_u32(out, base + 6u, uncomp);
    le::store_u32(out, base + 10u, crc32_value);
}

// 1.0 central index entry: name_len(2)+name+total_compressed(8)+
// total_uncompressed(8)+block_count(4)+mtime(8)+mode(4)+name_hash(8)+
// crc32(4)+total_size(8). Returns the number of entry bytes written.
inline std::size_t write_central_entry_v1(std::vector<std::byte> &out, std::string_view name,
                                          std::uint64_t total_compressed,
                                          std::uint64_t total_uncompressed,
                                          std::uint32_t block_count, std::uint64_t mtime_ns,
                                          std::uint32_t mode, std::uint64_t name_hash,
                                          std::uint32_t crc32_value, std::uint64_t total_size) {
    std::size_t base = out.size();
    out.resize(base + 2u + name.size() + k_v1_central_entry_tail, std::byte{0});
    le::store_u16(out, base, static_cast<std::uint16_t>(name.size()));
    for (std::size_t i = 0; i < name.size(); ++i) {
        out[base + 2u + i] = static_cast<std::byte>(static_cast<std::uint8_t>(name[i]));
    }
    std::size_t pos = base + 2u + name.size();
    le::store_u64(out, pos, total_compressed);
    pos += 8u;
    le::store_u64(out, pos, total_uncompressed);
    pos += 8u;
    le::store_u32(out, pos, block_count);
    pos += 4u;
    le::store_u64(out, pos, mtime_ns);
    pos += 8u;
    le::store_u32(out, pos, mode);
    pos += 4u;
    le::store_u64(out, pos, name_hash);
    pos += 8u;
    le::store_u32(out, pos, crc32_value);
    pos += 4u;
    le::store_u64(out, pos, total_size);
    return out.size() - base;
}

// 1.0 footer: magic(8)+index_offset(8)+index_size(8)+archive_size(8). No CRCs.
inline void write_footer_v1(std::vector<std::byte> &out, std::uint64_t index_offset,
                            std::uint64_t index_size, std::uint64_t archive_size) {
    out.resize(out.size() + k_v1_footer_size, std::byte{0});
    std::size_t base = out.size() - k_v1_footer_size;
    le::store_u64(out, base, k_compat_footer_signature);
    le::store_u64(out, base + 8u, index_offset);
    le::store_u64(out, base + 16u, index_size);
    le::store_u64(out, base + 24u, archive_size);
}

// 1.0 central index preamble: magic(8)+count(4), followed by the entries,
// finished with the index CRC32 (over everything except itself).
inline void write_central_index_v1(std::vector<std::byte> &out, std::uint32_t count) {
    out.resize(out.size() + 12u, std::byte{0});
    std::size_t base = out.size() - 12u;
    le::store_u64(out, base, k_compat_index_signature);
    le::store_u32(out, base + 8u, count);
}

// The index CRC covers the central index bytes only (from `index_offset` to
// the current end of `out`, not the whole archive) so that a reader loading
// the archive through the index region can verify it independently.
inline void seal_central_index_v1(std::vector<std::byte> &out, std::size_t index_offset) {
    std::uint32_t crc = crc32::compute_best(
        tzip::span<const std::byte>(out.data() + index_offset, out.size() - index_offset));
    out.resize(out.size() + 4u, std::byte{0});
    le::store_u32(out, out.size() - 4u, crc);
}

} // namespace archive_compat
#endif // TZIP_DETAIL_ARCHIVE_COMPAT_HPP

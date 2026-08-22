/*
   TZIP — Turbo ZIP. Single-header, zero-dependency lossless compression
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

// Test helper: builds a genuine TZIP 1.0 archive so the 1.1 reader's
// backward-compatibility path can be exercised end to end. It writes the
// exact v1.0 wire layout verified against the original 1.0 source:
// a 32-byte header (no header CRC, no entry count), no per-entry local
// headers (entry blocks follow the header contiguously), 16-byte block
// headers (type + pad + compressed@2 + uncompressed@6 + crc@10), a
// name-first central index with a trailing CRC, and a 24-byte footer
// without CRCs. Entry payloads are real tzc blocks produced by the
// library's codec, so decompression is tested against a cross-version
// archive, not a mock.
//
// Usage: make_v1_archive <out.tzip> <file> [file ...]

#include "tzip.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <cstdio>
#include "tzip/detail/print_compat.hpp"
#include <string>
#include <utility>
#include <vector>

#include "detail/archive_compat.hpp"

namespace tzip {

inline constexpr std::uint64_t k_v1_block_size = 256u * 1024u;

namespace {

inline void append(std::vector<std::byte> &out, const void *src, std::size_t n) {
    auto p = static_cast<const std::byte *>(src);
    out.insert(out.end(), p, p + n);
}

} // namespace

} // namespace tzip
// Helper to append raw bytes to the archive buffer (lives in global
// namespace; callers qualify explicitly or rely on ADL).
inline void append_bytes(std::vector<std::byte> &out, const void *src, std::size_t n) {
    auto p = static_cast<const std::byte *>(src);
    out.insert(out.end(), p, p + n);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        tzip::println(std::cerr, "usage: make_v1_archive <out.tzip> <file> [file ...]");
        return 2;
    }

    struct entry {
        std::string name;
        std::uint64_t crc32{0};
        std::size_t blocks_start{0};
        std::vector<std::pair<std::uint32_t, std::uint32_t>> blocks; // comp, uncomp
    };

    std::vector<std::byte> out;
    std::vector<entry> entries;

    // The 32-byte v1.0 archive header comes FIRST (the reader parses it at
    // offset 0). write_archive_header_v1 appends, so it is called before
    // the entry data, and patch_v1_header_index_offset writes the index
    // offset at offset 24 within the file.
    tzip::archive_compat::write_archive_header_v1(out, tzip::k_v1_block_size);

    for (int i = 2; i < argc; ++i) {
        std::filesystem::path p(argv[i]);
        std::error_code ec;
        std::uint64_t size = std::filesystem::file_size(p, ec);
        if (ec) {
            tzip::println(std::cerr, "error: {}", ec.message());
            return 1;
        }
        std::ifstream in(p, std::ios::binary);
        if (!in) {
            tzip::println(std::cerr, "error: cannot open {}", p.string());
            return 1;
        }

        entry e;
        e.name = p.filename().string();
        std::vector<std::byte> content(static_cast<std::size_t>(size));
        in.read(reinterpret_cast<char *>(content.data()), static_cast<std::streamsize>(size));
        e.crc32 = tzip::crc32::compute(tzip::span<const std::byte>(content.data(), content.size()));

        // No local headers in 1.0: entry blocks begin where the previous
        // entry's blocks ended, starting immediately after the header.
        e.blocks_start = out.size();
        tzip::compress_settings settings;
        settings.block_size = tzip::k_v1_block_size;
        std::uint64_t remaining = content.size();
        std::size_t pos = 0;
        while (remaining > 0) {
            std::size_t window =
                static_cast<std::size_t>(std::min<std::uint64_t>(remaining, tzip::k_v1_block_size));
            const bool is_last = (window == remaining);
            // Use the stream API (compress()) so the block output matches
            // the library's published wire format, including the 4-byte
            // stream magic, just like the suite's v1 builder does.
            auto block_res =
                tzip::compress(tzip::span<const std::byte>(content.data() + pos, window), settings);
            if (!block_res) {
                tzip::println(std::cerr, "error: compression failed");
                return 1;
            }
            const std::uint32_t uncomp = static_cast<std::uint32_t>(window);
            // v1.0 block headers are 16 bytes: type(1)+pad(1)+comp(4)@2+
            // uncomp(4)@6+crc(4)@10, followed by the compressed payload.
            // A 1.0 compressed block is the raw bitstream immediately
            // after the header (the embedded 13-byte tzc header is NOT
            // carried), so `comp` records the bitstream length; stored
            // blocks use outer type 0 and the 1.0 writer tagged
            // compressed blocks with type 2.
            // compress_block() returns [1 B type][4 B comp][4 B uncomp]
            // [4 B crc][payload] — no stream magic (the magic is only added
            // by the stream API). Stored blocks carry the 13-byte header
            // too; compressed blocks carry the same header fields (the
            // header doubles as the 1.0 outer header), so `comp` records
            // the payload length after the 13-byte header.
            const std::uint8_t v1_type =
                (static_cast<std::uint8_t>((*block_res)[4u]) == 1u) ? 2u : 0u;
            const std::uint32_t comp = static_cast<std::uint32_t>(block_res->size() - 17u);
            tzip::archive_compat::write_block_header_v1(out, v1_type, comp, uncomp,
                                                        tzip::le::load_u32(*block_res, 13u));
            out.insert(out.end(), block_res->begin() + 17u,
                       block_res->begin() + static_cast<std::ptrdiff_t>(block_res->size()));
            e.blocks.emplace_back(comp, uncomp);
            pos += window;
            remaining -= window;
        }
        if (content.empty()) {
            // Empty-file sentinel block: type=stored, zeroed header and no
            // payload, matching the 1.0 writer's empty-entry layout.
            tzip::archive_compat::write_block_header_v1(out, 0u, 0u, 0u, 0u);
            e.blocks.emplace_back(16u, 0u);
        }

        entries.push_back(std::move(e));
    }

    // v1.0 central index: signature(8) + entry_count(4) + per-entry bytes +
    // index_crc(4) covering everything except the CRC field.
    const std::size_t central_pos = out.size();
    tzip::archive_compat::write_central_index_v1(out, static_cast<std::uint32_t>(entries.size()));
    for (const auto &e : entries) {
        std::uint64_t comp = 0;
        std::uint64_t uncomp = 0;
        for (const auto &b : e.blocks) {
            comp += static_cast<std::uint64_t>(b.first);
            uncomp += static_cast<std::uint64_t>(b.second);
        }
        tzip::archive_compat::write_central_entry_v1(
            out, e.name, comp, uncomp, static_cast<std::uint32_t>(e.blocks.size()), 0u, 0100644u,
            tzip::hash::name(e.name), static_cast<std::uint32_t>(e.crc32), uncomp);
    }
    tzip::archive_compat::seal_central_index_v1(out, central_pos);

    // v1.0 footer: signature(8) + index_offset(8) + index_size(8) +
    // archive_size(8). No CRCs.
    const std::uint64_t index_offset = static_cast<std::uint64_t>(central_pos);
    const std::uint64_t index_size = static_cast<std::uint64_t>(out.size() - central_pos);
    const std::uint64_t archive_size =
        static_cast<std::uint64_t>(out.size()) + static_cast<std::uint64_t>(tzip::k_v1_footer_size);
    tzip::archive_compat::write_footer_v1(out, index_offset, index_size, archive_size);

    // v1.0 archive header was already written at the front of the file;
    // just patch the index_offset field at offset 24 now that the central
    // index position is known.
    tzip::archive_compat::patch_v1_header_index_offset(out, index_offset);

    std::ofstream f(argv[1], std::ios::binary | std::ios::trunc);
    if (!f) {
        tzip::println(std::cerr, "error: cannot write {}", argv[1]);
        return 1;
    }
    f.write(reinterpret_cast<const char *>(out.data()), static_cast<std::streamsize>(out.size()));
    tzip::println("wrote v1.0 archive {} ({} entries, {} bytes)", argv[1], entries.size(),
                  out.size());
    return 0;
}

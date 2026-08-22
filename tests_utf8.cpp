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

// Extra UTF-8 name validation and preview tests — compiled as a sibling
// translation unit but linked into the same test executable. Follows the
// project's check framework conventions (CHECK with early return, RUN with
// pass accounting, extra_-prefixed helpers, English comments).
//
// Coverage: RFC 3629 strict UTF-8 enforcement on entry names (valid names
// round-trip; overlong, surrogate, truncated and lone-continuation names
// are rejected at pack time with invalid_encoding), traversal and
// ambiguity vectors rejected with path_traversal, a crafted archive whose
// central index carries a malformed UTF-8 name is refused by the reader,
// and the verbatim single-entry extraction path (reader.read) round-trips
// bytes into an arbitrary destination.

#include "tzip.hpp"

#include <filesystem>
#include <fstream>
#include <cstdio>
#include "detail/print_compat.hpp"
#include "detail/span_compat.hpp"
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_utf8_pass = 0;
int g_utf8_fail = 0;

#define CHECK(expr)                                                                                \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            tzip::println(stderr, "  FAIL {}:{} {}", __FILE__, __LINE__, #expr);                    \
            ++g_utf8_fail;                                                                         \
            return;                                                                                \
        }                                                                                          \
    } while (false)

#define RUN(fn)                                                                                    \
    do {                                                                                           \
        tzip::println("  running {} ...", #fn);                                                     \
        fn();                                                                                      \
        ++g_utf8_pass;                                                                             \
        tzip::println("    ok");                                                                    \
    } while (false)

std::vector<std::byte> utf8_make_bytes(std::size_t n, std::uint8_t fill) {
    std::vector<std::byte> data(n);
    for (std::size_t i = 0; i < n; ++i) {
        data[i] = static_cast<std::byte>(fill);
    }
    return data;
}

std::vector<std::byte> utf8_read_all_bytes(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    in.seekg(0, std::ios::end);
    auto size = static_cast<std::size_t>(in.tellg());
    in.seekg(0, std::ios::beg);
    std::vector<std::byte> data(size);
    in.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(size));
    return data;
}

void utf8_write_all_bytes(const fs::path &p, tzip::span<const std::byte> data) {
    std::ofstream out(p, std::ios::binary);
    out.write(reinterpret_cast<const char *>(data.data()),
              static_cast<std::streamsize>(data.size()));
}

} // namespace

// UTF-8 well-formed names must pack and round-trip unchanged.
void test_utf8_names_accepted() {
    fs::path workdir = std::filesystem::temp_directory_path() / "tzip_test_utf8_accept";
    fs::create_directories(workdir);
    fs::path archive = workdir / "u.tzip";

    // Multi-byte UTF-8 names: latin-1 accents, a 3-byte CJK glyph, a
    // 3-byte smiley and a currency mix. All are valid UTF-8 and
    // traversal-free.
    const std::vector<std::string> names = {
        "café.txt", "über_über.txt", "日本語.txt", "smile ☺.txt", "€uro_£.txt",
    };
    {
        tzip::archive_writer writer;
        CHECK(writer.open(archive).has_value());
        for (std::size_t i = 0; i < names.size(); ++i) {
            std::vector<std::byte> small = utf8_make_bytes(64, static_cast<std::uint8_t>(i + 1));
            auto a = writer.add_data(names[i],
                                     tzip::span<const std::byte>(small.data(), small.size()));
            CHECK(a.has_value());
        }
        CHECK(writer.finalize().has_value());
    }
    {
        tzip::archive_reader reader;
        CHECK(reader.open(archive).has_value());
        CHECK(reader.entries().size() == names.size());
        for (const auto &name : names) {
            auto e = reader.find(name);
            CHECK(e.has_value());
            auto content = reader.read(*e);
            CHECK(content.has_value());
            CHECK(content->size() == 64u);
            CHECK(e->name == name);
        }
    }
}

// Malformed UTF-8 (overlong, surrogate half, truncated tail, lone
// continuation, code points above U+10FFFF) must be rejected at pack
// time with invalid_encoding.
void test_utf8_invalid_rejected() {
    fs::path workdir = std::filesystem::temp_directory_path() / "tzip_test_utf8_reject";
    fs::create_directories(workdir);
    fs::path archive = workdir / "u.tzip";
    std::vector<std::byte> small = utf8_make_bytes(32, 0x22);

    struct case_t {
        std::string name;
    };
    const std::vector<case_t> cases = {
        // Overlong two-byte encoding of U+0000.
        {"\xC0\x80.bin"},
        // Overlong encoding of an ASCII character.
        {"\xC0\xAF.bin"},
        // UTF-16 surrogate half (U+D800).
        {"\xED\xA0\x80.bin"},
        // Truncated three-byte sequence (missing continuation bytes).
        {"caf\xE9.bin"},
        // Unexpected continuation byte without a lead.
        {"\x80lead.bin"},
        // Byte above 0xF4 (never valid in UTF-8).
        {"\xF8\x80\x80\x80\x80.bin"},
    };
    tzip::archive_writer writer;
    CHECK(writer.open(archive).has_value());
    for (const auto &c : cases) {
        auto a = writer.add_data(c.name,
                                 tzip::span<const std::byte>(small.data(), small.size()));
        CHECK(!a.has_value());
        CHECK(a.error().code() == tzip::error_code::invalid_encoding);
    }
}

// Traversal and ambiguity vectors must be rejected at pack time.
void test_unsafe_names_rejected() {
    fs::path workdir = std::filesystem::temp_directory_path() / "tzip_test_unsafe_names";
    fs::create_directories(workdir);
    fs::path archive = workdir / "u.tzip";
    std::vector<std::byte> small = utf8_make_bytes(32, 0x33);

    struct case_t {
        std::string name;
        tzip::error_code want;
    };
    const std::vector<case_t> cases = {
        {"..", tzip::error_code::path_traversal},
        {"../etc/shadow", tzip::error_code::path_traversal},
        {"foo/../../etc/passwd", tzip::error_code::path_traversal},
        {"/etc/passwd", tzip::error_code::path_traversal},
        {"..\\..\\windows\\system32", tzip::error_code::path_traversal},
        {"", tzip::error_code::invalid_argument},
        // An embedded NUL byte: constructed at runtime since a string
        // literal truncates at the first NUL.
        {std::string(1, 'a') + '\0' + 'b', tzip::error_code::path_traversal},
        {"ctrl\x01x", tzip::error_code::path_traversal},
    };
    tzip::archive_writer writer;
    CHECK(writer.open(archive).has_value());
    for (const auto &c : cases) {
        auto a = writer.add_data(c.name,
                                 tzip::span<const std::byte>(small.data(), small.size()));
        CHECK(!a.has_value());
        CHECK(a.error().code() == c.want);
    }
}

// A crafted archive with an invalid-UTF-8 entry name in the central index
// must not hand the caller garbage strings: the reader must fail the
// lookup with invalid_encoding.
void test_crafted_invalid_utf8_archive_rejected() {
    fs::path workdir = std::filesystem::temp_directory_path() / "tzip_test_utf8_craft";
    fs::create_directories(workdir);
    fs::path archive = workdir / "c.tzip";
    fs::path data_f = workdir / "payload.bin";
    auto payload = utf8_make_bytes(2048, 0x55);
    utf8_write_all_bytes(data_f, tzip::span<const std::byte>(payload.data(), payload.size()));

    auto r = tzip::pack(archive, {data_f});
    CHECK(r.has_value());

    std::vector<std::byte> bytes = utf8_read_all_bytes(archive);

    // Locate the central index signature, patch the entry name with
    // malformed UTF-8 of the same length, then re-emit the trailing
    // index CRC so the footer's CRC still matches.
    bool found = false;
    for (std::size_t i = 0; i + 8u < bytes.size(); ++i) {
        constexpr std::uint64_t k_idx_sig = 0x00584449'50495A54ull; // "TZIPIDX\0"
        std::uint64_t sig = 0;
        for (int b = 0; b < 8; ++b) {
            sig |= static_cast<std::uint64_t>(
                       std::to_integer<std::uint8_t>(bytes[i + static_cast<std::size_t>(b)]))
                   << (8u * static_cast<std::uint32_t>(b));
        }
        if (sig == k_idx_sig) {
            std::size_t sig_off = i;
            // Locate the footer to derive the authoritative index bounds
            // from index_offset + header size instead of magic offsets
            // past the signature.
            std::size_t footer_off = 0;
            for (std::size_t j = 0; j + 8u < bytes.size(); ++j) {
                constexpr std::uint64_t k_end_sig = 0x00444E45'50495A54ull; // "TZIPEND\0"
                std::uint64_t s = 0;
                for (int b = 0; b < 8; ++b) {
                    s |= static_cast<std::uint64_t>(
                               std::to_integer<std::uint8_t>(bytes[j + static_cast<std::size_t>(b)]))
                           << (8u * static_cast<std::uint32_t>(b));
                }
                if (s == k_end_sig) {
                    footer_off = j;
                    break;
                }
            }
            CHECK(footer_off > 0);
            // The footer stores index_offset (body-relative) and index_size
            // (including the trailing CRC): their sum equals the absolute
            // byte position of the index's end, which is right before the
            // footer itself.
            std::uint64_t idx_off =
                tzip::le::load_u64(tzip::span<const std::byte>(bytes.data(), bytes.size()),
                                   footer_off + 8u);
            std::uint64_t idx_size =
                tzip::le::load_u64(tzip::span<const std::byte>(bytes.data(), bytes.size()),
                                   footer_off + 16u);
            std::size_t index_end = static_cast<std::size_t>(idx_off + idx_size);
            std::size_t index_start =
                static_cast<std::size_t>(idx_off + tzip::k_archive_header_size);
            CHECK(index_end <= bytes.size());
            // 1.1 entry layout inside the index: name_hash(8) +
            // local_offset(8) + size(8) + crc32(4) + mode(4) + mtime(8)
            // = 40 bytes, then name_len(4) and the UTF-8 name itself.
            std::uint32_t entry_count =
                tzip::le::load_u32(tzip::span<const std::byte>(bytes.data(), bytes.size()),
                                   sig_off + 8u);
            CHECK(entry_count >= 1);
            std::size_t name_len_pos = sig_off + 8u + 4u + 40u; // first entry
            std::uint32_t name_len =
                tzip::le::load_u32(tzip::span<const std::byte>(bytes.data(), bytes.size()),
                                   name_len_pos);
            std::size_t name_off = name_len_pos + 4u;
            CHECK(name_off + name_len <= index_end);
            for (std::uint32_t k = 0; k < name_len; ++k) {
                bytes[name_off + k] = static_cast<std::byte>(0xC0 | (k & 0x07));
            }
            // Re-emit the index CRC: the footer stores it right after the
            // index size, and it covers the index excluding its own CRC.
            std::uint32_t index_crc = tzip::crc32::compute(
                tzip::span<const std::byte>(bytes.data() + index_start,
                                           index_end - index_start));
            tzip::le::store_u32(bytes, footer_off + 24u, index_crc);
            found = true;
            break;
        }
    }
    CHECK(found);
    utf8_write_all_bytes(archive, tzip::span<const std::byte>(bytes.data(), bytes.size()));

    tzip::archive_reader reader;
    auto o = reader.open(archive);
    if (o.has_value()) {
        // If the archive still opens, a lookup for the entry by its
        // original name must fail with invalid_encoding.
        auto e = reader.find("payload.bin");
        if (e.has_value()) {
            tzip::println(stderr, "    crafted name should not be readable");
            ++g_utf8_fail;
            return;
        }
        CHECK(e.error().code() == tzip::error_code::invalid_encoding);
    } else {
        // Opening failing outright (index/name audit) is also acceptable.
    }
}

// Verbatim single-entry extraction: the bytes read from the archive must
// be identical to the payload and the destination path is written as-is,
// with no directory structure, mode or mtime applied.
void test_preview_verbatim() {
    fs::path workdir = std::filesystem::temp_directory_path() / "tzip_test_preview";
    fs::create_directories(workdir);
    fs::path archive = workdir / "p.tzip";
    fs::path data_f = workdir / "src.bin";
    auto payload = utf8_make_bytes(320u * 1024u, 0xBB);
    utf8_write_all_bytes(data_f, tzip::span<const std::byte>(payload.data(), payload.size()));

    auto r = tzip::pack(archive, {data_f});
    CHECK(r.has_value());

    // Extract to an arbitrary destination name that bears no relation to
    // the stored entry name — the preview path must not reshape it.
    fs::path dest = workdir / "arbitrary_output.bin";
    {
        tzip::archive_reader reader;
        CHECK(reader.open(archive).has_value());
        auto e = reader.find("src.bin");
        CHECK(e.has_value());
        auto content = reader.read(*e);
        CHECK(content.has_value());
        CHECK(content->size() == payload.size());
        std::ofstream out(dest, std::ios::binary);
        out.write(reinterpret_cast<const char *>(content->data()),
                  static_cast<std::streamsize>(content->size()));
        CHECK(out.good());
    }
    std::vector<std::byte> round = utf8_read_all_bytes(dest);
    CHECK(std::equal(payload.begin(), payload.end(), round.begin(), round.end()));
}

// Hierarchical (slash-separated) names are now valid entry names and
// must round-trip through pack/unpack: nested directories are recreated
// under the extraction root, and the path-traversal guards still reject
// anything that would escape the root.
void test_hierarchical_names_accepted() {
    fs::path workdir = std::filesystem::temp_directory_path() / "tzip_test_hierarchical";
    fs::create_directories(workdir);
    fs::path archive = workdir / "h.tzip";
    fs::path extract_dir = workdir / "out";

    // A mix of deep nesting, Unicode components, an empty content file
    // and a component that happens to be a safe name that shares a
    // prefix with the extraction root (`a.b/evil` would previously have
    // been rejected character-wise; it is still safe).
    const std::vector<std::string> names = {
        "deep/one/two/three/file.bin",
        "café/日本語.txt",
        "a.b/evil.txt",
        "empty.dat",
    };
    {
        tzip::archive_writer writer;
        CHECK(writer.open(archive).has_value());
        for (std::size_t i = 0; i < names.size(); ++i) {
            std::vector<std::byte> small = utf8_make_bytes(64, static_cast<std::uint8_t>(i + 5));
            auto a = writer.add_data(names[i],
                                     tzip::span<const std::byte>(small.data(), small.size()));
            CHECK(a.has_value());
        }
        CHECK(writer.finalize().has_value());
    }
    {
        tzip::archive_reader reader;
        CHECK(reader.open(archive).has_value());
        CHECK(reader.entries().size() == names.size());
        auto u = reader.extract_all(extract_dir);
        CHECK(u.has_value());
        // All entries must exist as files under the extraction root.
        for (const auto &name : names) {
            fs::path target = extract_dir / name;
            CHECK(fs::exists(target));
            CHECK(fs::file_size(target) == 64u);
        }
        // The recreated directory structure must live entirely inside the
        // extraction root: no extra directories may appear above or next
        // to it.
        std::size_t expected_dirs = 0;
        for (const auto &entry : fs::recursive_directory_iterator(extract_dir)) {
            if (entry.is_directory())
                ++expected_dirs;
        }
        // deep, deep/one, deep/one/two, deep/one/two/three, a.b, café.
        CHECK(expected_dirs == 6u);
    }
}

void run_utf8_tests() {
    tzip::println("== utf-8 / preview ==");
    RUN(test_utf8_names_accepted);
    RUN(test_utf8_invalid_rejected);
    RUN(test_unsafe_names_rejected);
    RUN(test_hierarchical_names_accepted);
    RUN(test_crafted_invalid_utf8_archive_rejected);
    RUN(test_preview_verbatim);
    tzip::println("----");
    tzip::println("utf8/preview extra passed: {} / {}", g_utf8_pass, g_utf8_pass + g_utf8_fail);
    // Counters are reported inline, matching the suite's other extra
    // runners (g_pass/g_fail live in the anonymous namespace of the main
    // runner and are not linkable from a sibling TU).
}

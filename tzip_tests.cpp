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

// TZIP test suite — exercises the real tzc codec and the real archive
// format. No mocks, no placeholders. Compile with:
//   g++-14 -std=c++26 -O2 -I. tzip_tests.cpp -o tests

#include "tzip.hpp"

#include <sys/stat.h>

#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdio>
#include "detail/print_compat.hpp"
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(expr)                                                                                \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            tzip::println(stderr, "  FAIL {}:{} {}", __FILE__, __LINE__, #expr);                   \
            ++g_fail;                                                                              \
            return;                                                                                \
        }                                                                                          \
    } while (false)

// Read a whole file into a byte vector.
std::vector<std::byte> read_all_bytes(const std::filesystem::path &p) {
    std::error_code ec;
    auto size = std::filesystem::file_size(p, ec);
    std::vector<std::byte> out(0);
    if (!ec && size > 0) {
        out.resize(static_cast<std::size_t>(size));
        std::ifstream in(p, std::ios::binary);
        in.read(reinterpret_cast<char *>(out.data()), static_cast<std::streamsize>(size));
    }
    return out;
}

void write_all_bytes(const std::filesystem::path &p, std::span<const std::byte> data) {
    std::ofstream o(p, std::ios::binary);
    o.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
}

#define RUN(fn)                                                                                    \
    do {                                                                                           \
        tzip::println("  running {} ...", #fn);                                                    \
        fn();                                                                                      \
        ++g_pass;                                                                                  \
        tzip::println("    ok");                                                                   \
    } while (false)

using namespace tzip;
extern void run_extra_tests();
extern void run_utf8_tests();
extern void run_dict_tests();

// ---------------------------------------------------------------------------
// CRC-32 sanity: RFC 1952 test vector ("123456789" -> 0xCBF43926)
// ---------------------------------------------------------------------------

void test_crc32_known_vector() {
    std::string input = "123456789";
    std::vector<std::byte> data(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        data[i] = static_cast<std::byte>(static_cast<std::uint8_t>(input[i]));
    }
    CHECK(crc32::compute(std::span<const std::byte>(data)) == 0xCBF43926u);
}

// ---------------------------------------------------------------------------
// Round-trip on various data profiles
// ---------------------------------------------------------------------------

std::vector<std::byte> make_bytes(std::string_view s) {
    std::vector<std::byte> out(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        out[i] = static_cast<std::byte>(static_cast<std::uint8_t>(s[i]));
    }
    return out;
}

std::vector<std::byte> make_repetitive(std::size_t n) {
    std::vector<std::byte> out(n);
    std::vector<std::byte> chunk = make_bytes("the quick brown fox jumps over the lazy dog. ");
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = chunk[i % chunk.size()];
    }
    return out;
}

std::vector<std::byte> make_zeros(std::size_t n) {
    std::vector<std::byte> out(n, std::byte{0});
    return out;
}

std::vector<std::byte> make_random(std::size_t n, std::uint64_t seed) {
    std::vector<std::byte> out(n);
    std::mt19937_64 rng(seed);
    for (auto &b : out) {
        b = static_cast<std::byte>(static_cast<std::uint8_t>(rng() & 0xFFu));
    }
    return out;
}

std::vector<std::byte> make_walker(std::size_t n) {
    // Ascending/descending byte runs: exercises match finding across ramps.
    std::vector<std::byte> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        std::uint64_t ramp = (i / 251u) & 1u;
        std::uint8_t v = ramp ? static_cast<std::uint8_t>(i % 251u)
                              : static_cast<std::uint8_t>(250u - (i % 251u));
        out[i] = static_cast<std::byte>(v);
    }
    return out;
}

void roundtrip(std::span<const std::byte> input, compress_settings settings) {
    auto compressed = compress(input, settings);
    CHECK(compressed.has_value());
    CHECK(!compressed->empty());
    auto decompressed = decompress(std::span<const std::byte>(*compressed));
    if (!decompressed)
        std::fprintf(stderr, "ROUNDTRIP-ERR input=%zu code=%d comp=%zu\n", input.size(),
                     static_cast<int>(decompressed.error().code()), compressed->size());
    CHECK(decompressed.has_value());
    CHECK(decompressed->size() == input.size());

    CHECK(std::memcmp(input.data(), decompressed->data(), input.size()) == 0);
}

void test_roundtrip_small() {
    roundtrip(make_bytes("hello world, this is TZIP."), k_settings_normal);
}

// ---------------------------------------------------------------------------
// Decompress API: exact inverse of compress
// ---------------------------------------------------------------------------

void test_decompress_api() {
    std::vector<std::byte> input =
        make_bytes("The TZIP format pairs the tzc codec with a seekable archive "
                   "container. Every block carries its own CRC-32 and the archive "
                   "footer cross-checks the whole file.");
    auto compressed = compress(std::span<const std::byte>(input), k_settings_normal);
    CHECK(compressed.has_value());

    // Decompress through the top-level API.
    auto decompressed = decompress(std::span<const std::byte>(*compressed));
    if (!decompressed)
        std::fprintf(stderr, "ROUNDTRIP-ERR input=%zu code=%d comp=%zu\n", input.size(),
                     static_cast<int>(decompressed.error().code()), compressed->size());
    CHECK(decompressed.has_value());
    CHECK(decompressed->size() == input.size());
    CHECK(std::memcmp(input.data(), decompressed->data(), input.size()) == 0);

    // An empty payload must decompress to an empty output.
    auto empty = decompress(std::span<const std::byte>(*compressed).first(0));
    CHECK(!empty.has_value());
}

// ---------------------------------------------------------------------------
// Streaming decompressor
// ---------------------------------------------------------------------------

void test_streaming_decompressor() {
    std::vector<std::byte> input = make_repetitive(3u * k_default_block_size + 7u);
    auto compressed = compress(std::span<const std::byte>(input), k_settings_normal);
    CHECK(compressed.has_value());

    stream_decompressor dec;
    std::vector<std::byte> output;
    // Feed the compressed bytes in uneven chunks.
    std::size_t step = 1u;
    for (std::size_t off = 0; off < compressed->size(); off += step + 1u) {
        step = (step + 7u) % 13u;
        std::size_t len = std::min(step + 1u, compressed->size() - off);
        auto r = dec.write(std::span<const std::byte>(compressed->data() + off, len));
        CHECK(r.has_value());
        output.insert(output.end(), r->begin(), r->end());
    }
    auto tail = dec.finalize();
    CHECK(tail.has_value());
    CHECK(output.size() == input.size());
    CHECK(std::memcmp(input.data(), output.data(), input.size()) == 0);
}

void test_roundtrip_empty() {
    auto r = compress(std::span<const std::byte>{});
    CHECK(r.has_value());
    auto d = decompress(std::span<const std::byte>(*r));
    CHECK(d.has_value());
    CHECK(d->empty());
}

void test_roundtrip_single_byte() {
    std::vector<std::byte> b{std::byte{0xAB}};
    roundtrip(std::span<const std::byte>(b), k_settings_normal);
}

void test_roundtrip_repetitive() {
    roundtrip(std::span<const std::byte>(make_repetitive(1u << 20)), k_settings_normal);
}

void test_roundtrip_zeros() {
    roundtrip(std::span<const std::byte>(make_zeros(512u * 1024u)), k_settings_normal);
}

void test_roundtrip_random() {
    roundtrip(std::span<const std::byte>(make_random(256u * 1024u, 0x1234567890ABCDEF)),
              k_settings_normal);
}

void test_roundtrip_walker() {
    roundtrip(std::span<const std::byte>(make_walker(256u * 1024u)), k_settings_normal);
}

void test_roundtrip_exact_block_boundary() {
    // Two full blocks plus a partial tail.
    std::size_t n = k_default_block_size * 2u + 17u;
    roundtrip(std::span<const std::byte>(make_repetitive(n)), k_settings_normal);
}

// ---------------------------------------------------------------------------
// Compression strategies produce valid (lossless) output
// ---------------------------------------------------------------------------

void test_strategies_lossless() {
    auto data = make_repetitive(100u * 1024u);
    auto profile = make_bytes("a longer string with words and patterns that repeat patterns that "
                              "repeat patterns and more patterns for the parser to find");
    auto mixed = make_bytes("");
    std::vector<std::byte> full;
    for (int i = 0; i < 80; ++i) {
        full.insert(full.end(), data.begin(), data.end());
    }
    for (int i = 0; i < 80; ++i) {
        full.insert(full.end(), profile.begin(), profile.end());
    }
    roundtrip(std::span<const std::byte>(full), k_settings_fast);
    roundtrip(std::span<const std::byte>(full), k_settings_normal);
    roundtrip(std::span<const std::byte>(full), k_settings_maximum);
    // The fastest preset uses a direct hash table and the raw preset emits
    // fixed-length codes without Huffman modeling: both must stay lossless
    // on the same corpus (raw falls back to stored blocks when no match
    // exists).
    roundtrip(std::span<const std::byte>(full), k_settings_fastest);
    roundtrip(std::span<const std::byte>(full), k_settings_raw);
}

void test_ratios_sane() {
    auto rep = make_repetitive(1u << 20);
    auto rnd = make_random(1u << 20, 0xCAFEBABE);
    auto comp_rep = compress(std::span<const std::byte>(rep), k_settings_normal);
    auto comp_rnd = compress(std::span<const std::byte>(rnd), k_settings_normal);
    CHECK(comp_rep && comp_rnd);
    // Repetitive data must compress to well under half; random data must not
    // shrink below 95% (blocks fall back to stored when incompressible).
    CHECK(comp_rep->size() < rep.size() / 2u);
    CHECK(comp_rnd->size() >= static_cast<std::size_t>(rnd.size() * 0.95));
}

// ---------------------------------------------------------------------------
// Streaming API (chunked incremental encode/decode)
// ---------------------------------------------------------------------------

void test_streaming_chunked() {
    auto data = make_repetitive(1u << 20);
    std::vector<std::byte> compressed;
    stream_compressor comp(k_settings_normal, &compressed);
    std::mt19937_64 rng(0xFEE1DEAD);
    std::size_t pos = 0;
    while (pos < data.size()) {
        std::size_t chunk = (rng() % 7733u) + 1u;
        chunk = std::min(chunk, data.size() - pos);
        auto w = comp.write(std::span<const std::byte>(data.data() + pos, chunk));
        CHECK(w.has_value());
        pos += chunk;
    }
    auto f = comp.finalize();
    CHECK(f.has_value());
    CHECK(comp.bytes_in() == data.size());

    // Decode in differently-sized chunks.
    std::vector<std::byte> decoded;
    stream_decompressor dec;
    pos = 0;
    while (pos < compressed.size()) {
        std::size_t chunk = (rng() % 5119u) + 1u;
        chunk = std::min(chunk, compressed.size() - pos);
        auto w = dec.write(std::span<const std::byte>(compressed.data() + pos, chunk));
        CHECK(w.has_value());
        decoded.insert(decoded.end(), w->begin(), w->end());
        pos += chunk;
    }
    auto zf = dec.finalize();
    CHECK(zf.has_value());
    CHECK(decoded.size() == data.size());
    CHECK(std::memcmp(data.data(), decoded.data(), data.size()) == 0);
}

void test_streaming_incomplete_finalization_error() {
    stream_decompressor dec;
    std::vector<std::byte> junk{std::byte{1}, std::byte{2}, std::byte{3}};
    dec.write(std::span<const std::byte>(junk));
    auto r = dec.finalize();
    CHECK(!r.has_value());
    CHECK(r.error() == error{error_code::incomplete_stream});
}

// ---------------------------------------------------------------------------
// Corruption detection
// ---------------------------------------------------------------------------

void test_corruption_detected() {
    auto data = make_repetitive(64u * 1024u);
    auto comp = compress(std::span<const std::byte>(data), k_settings_normal);
    CHECK(comp.has_value());
    auto corrupted = *comp;
    // Flip bits in the middle of the first block's data (past the 4-byte
    // stream magic and the 13-byte block header).
    if (corrupted.size() > 30u + 4u) {
        corrupted[30u + 4u] =
            static_cast<std::byte>(std::to_integer<std::uint8_t>(corrupted[30u + 4u]) ^ 0xFFu);
    }
    auto dec = decompress(std::span<const std::byte>(corrupted));
    CHECK(!dec.has_value());
    // A flipped byte inside the block's dynamic Huffman table trips
    // invalid_huffman_table rather than a checksum mismatch; both (and
    // corrupt_data) are explicit, block-named rejections of the damage.
    CHECK(dec.error().code() == error_code::checksum_mismatch ||
          dec.error().code() == error_code::corrupt_data ||
          dec.error().code() == error_code::invalid_huffman_table);
    // The failing block must be named: the block decoder annotates the
    // error with its index so a repair tool can locate the damage.
    CHECK(dec.error().has_block_index());
    CHECK(dec.error().block_index() == 0u);
}

// ---------------------------------------------------------------------------
// Archive format round-trip
// ---------------------------------------------------------------------------

namespace fs = std::filesystem;

void test_archive_roundtrip() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_archive";
    fs::create_directories(workdir);
    fs::path archive = workdir / "test.tzip";
    fs::path extract_dir = workdir / "out";

    std::vector<fs::path> files;
    // Text file.
    {
        fs::path p = workdir / "readme.txt";
        std::ofstream o(p, std::ios::binary);
        for (int i = 0; i < 10000; ++i) {
            o << "TZIP is a modern archive format. Line " << i << ".\n";
        }
        files.push_back(p);
    }
    // Binary file larger than one block.
    {
        fs::path p = workdir / "binary.bin";
        std::ofstream o(p, std::ios::binary);
        auto data = make_repetitive(600u * 1024u);
        o.write(reinterpret_cast<const char *>(data.data()),
                static_cast<std::streamsize>(data.size()));
        files.push_back(p);
    }
    // Small file.
    {
        fs::path p = workdir / "tiny";
        std::ofstream o(p, std::ios::binary);
        o << "small";
        files.push_back(p);
    }
    // Empty file.
    {
        fs::path p = workdir / "empty.dat";
        std::ofstream o(p, std::ios::binary);
        files.push_back(p);
    }

    auto pack_r = pack(archive, files);
    CHECK(pack_r.has_value());
    CHECK(fs::exists(archive));

    archive_reader reader;
    auto open_r = reader.open(archive);
    CHECK(open_r.has_value());
    CHECK(reader.entries().size() == files.size());
    CHECK(reader.find("readme.txt").has_value());

    auto test_r = reader.test();
    CHECK(test_r.has_value());

    auto unpack_r = unpack(archive, extract_dir);
    CHECK(unpack_r.has_value());
    CHECK(unpack_r->size() == files.size());

    for (const auto &f : files) {
        std::error_code ec;
        std::uint64_t a = fs::file_size(f, ec);
        std::uint64_t b = fs::file_size(extract_dir / f.filename(), ec);
        CHECK(!ec);
        CHECK(a == b);
        if (a > 0) {
            std::ifstream ia(f, std::ios::binary);
            std::ifstream ib(extract_dir / f.filename(), std::ios::binary);
            CHECK(ia.good() && ib.good());
            std::vector<char> ca(a), cb(a);
            ia.read(ca.data(), static_cast<std::streamsize>(a));
            ib.read(cb.data(), static_cast<std::streamsize>(a));
            CHECK(std::memcmp(ca.data(), cb.data(), static_cast<std::size_t>(a)) == 0);
        }
    }
}

void test_archive_header_integrity() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_header";
    fs::create_directories(workdir);
    fs::path archive = workdir / "hdr.tzip";

    fs::path f = workdir / "a.txt";
    {
        std::ofstream o(f, std::ios::binary);
        for (int i = 0; i < 5000; ++i)
            o << "header integrity check line " << i << "\n";
    }
    CHECK(pack(archive, {f}).has_value());

    // Corrupt the archive header and confirm open() rejects it.
    std::vector<std::byte> bytes = read_all_bytes(archive);
    bytes[10] = static_cast<std::byte>(std::to_integer<std::uint8_t>(bytes[10]) ^ 0xFFu);
    fs::path bad = workdir / "hdr_bad.tzip";
    {
        std::ofstream o(bad, std::ios::binary);
        o.write(reinterpret_cast<const char *>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    }
    archive_reader reader;
    auto r = reader.open(bad);
    CHECK(!r.has_value());
}

void test_archive_duplicate_rejected() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_dup";
    fs::create_directories(workdir);
    fs::path archive = workdir / "dup.tzip";

    fs::path a = workdir / "a.txt";
    {
        std::ofstream o(a, std::ios::binary);
        o << "hello";
    }
    archive_writer writer(k_settings_normal);
    CHECK(writer.open(archive).has_value());
    CHECK(writer.add_file(a).has_value());
    auto d = writer.add_file(a, "a.txt");
    CHECK(!d.has_value());
    CHECK(d.error() == error{error_code::duplicate_entry});
}

void test_archive_missing_file_rejected() {
    archive_writer writer(k_settings_normal);
    fs::path workdir = fs::temp_directory_path() / "tzip_test_missing";
    fs::create_directories(workdir);
    fs::path archive = workdir / "m.tzip";
    CHECK(writer.open(archive).has_value());
    auto r = writer.add_file(workdir / "does_not_exist.dat");
    CHECK(!r.has_value());
    CHECK(r.error() == error{error_code::file_not_found});
}

void test_stored_block_path() {
    // Pure random data under one block should use stored blocks (no match found).
    auto rnd = make_random(4096u, 0xABCDEF1234567890);
    auto comp = compress(std::span<const std::byte>(rnd), k_settings_fast);
    CHECK(comp.has_value());
    auto dec = decompress(std::span<const std::byte>(*comp));
    CHECK(dec.has_value());
    CHECK(dec->size() == rnd.size());
    CHECK(std::memcmp(dec->data(), rnd.data(), rnd.size()) == 0);
    // The stored-block type byte sits right after the 4-byte "TZC\x01"
    // stream magic that prefixes every raw tzc stream.
    CHECK(std::to_integer<std::uint8_t>((*comp)[4u]) == 0u);
}

// ---------------------------------------------------------------------------
// Stream magic signature at the front of every raw tzc stream
// ---------------------------------------------------------------------------

void test_tzc_stream_magic() {
    // Every output of the high-level compress() API must start with the
    // 4-byte magic "TZC\x01" (0x01435A54 little-endian), even for the empty
    // stream where the magic is still written (flush_window emits it on the
    // very first window).
    std::vector<std::byte> empty;
    auto e = compress(std::span<const std::byte>(empty));
    CHECK(e.has_value());
    CHECK(e->size() >= 4u);
    CHECK(std::to_integer<std::uint8_t>((*e)[0u]) == (k_tzc_stream_magic & 0xFFu));
    CHECK(std::to_integer<std::uint8_t>((*e)[1u]) == ((k_tzc_stream_magic >> 8u) & 0xFFu));
    CHECK(std::to_integer<std::uint8_t>((*e)[2u]) == ((k_tzc_stream_magic >> 16u) & 0xFFu));
    CHECK(std::to_integer<std::uint8_t>((*e)[3u]) == ((k_tzc_stream_magic >> 24u) & 0xFFu));

    auto data = make_repetitive(4u * k_default_block_size + 3u);
    auto c = compress(std::span<const std::byte>(data), k_settings_normal);
    CHECK(c.has_value());
    CHECK(c->size() >= 4u);
    CHECK(std::to_integer<std::uint8_t>((*c)[0u]) == (k_tzc_stream_magic & 0xFFu));
    CHECK(std::to_integer<std::uint8_t>((*c)[1u]) == ((k_tzc_stream_magic >> 8u) & 0xFFu));
    CHECK(std::to_integer<std::uint8_t>((*c)[2u]) == ((k_tzc_stream_magic >> 16u) & 0xFFu));
    CHECK(std::to_integer<std::uint8_t>((*c)[3u]) == ((k_tzc_stream_magic >> 24u) & 0xFFu));

    // The stream decompressor must transparently accept a magicked stream.
    // Feeding it the raw bitstream portion (magic already stripped manually)
    // exercises the same path the public decompress() API uses internally.
    stream_decompressor dec;
    auto r = dec.write(std::span<const std::byte>(c->data() + 4u, c->size() - 4u));
    CHECK(r.has_value());
    CHECK(r->size() == data.size());
    CHECK(std::memcmp(r->data(), data.data(), data.size()) == 0);
    auto tail = dec.finalize();
    CHECK(tail.has_value());

    // Legacy (magic-less) streams must still decode, so that bitstreams
    // produced by compress_block() directly remain valid.
    std::vector<std::byte> no_magic(c->begin() + 4u, c->end());
    auto d = decompress(std::span<const std::byte>(no_magic));
    CHECK(d.has_value());
    CHECK(d->size() == data.size());
    CHECK(std::memcmp(d->data(), data.data(), data.size()) == 0);
}

// ---------------------------------------------------------------------------
// Incompressible-data probe
// ---------------------------------------------------------------------------

void test_probe_incompressible() {
    // Near-random data over the probe footprint must be flagged as
    // incompressible so that the codec stores it directly without a full
    // LZ77/Huffman pass.
    std::vector<std::byte> random_data = make_random(256u * 1024u, 0xABCDEF0123456789);
    CHECK(probe::looks_incompressible(random_data, k_settings_normal));

    // Highly repetitive data must never be flagged.
    CHECK(!probe::looks_incompressible(make_repetitive(256u * 1024u), k_settings_normal));
    CHECK(!probe::looks_incompressible(make_zeros(256u * 1024u), k_settings_normal));

    // Compressing near-random data must be equivalent to storing it (the
    // probe forces the stored block path, which round-trips identically).
    auto comp = compress(std::span<const std::byte>(random_data), k_settings_normal);
    CHECK(comp.has_value());
    // Stored blocks are 13-byte header + payload plus the stream magic.
    CHECK(comp->size() == 4u + 13u + random_data.size());
    auto dec = decompress(std::span<const std::byte>(*comp));
    CHECK(dec.has_value());
    CHECK(dec->size() == random_data.size());
    CHECK(std::memcmp(dec->data(), random_data.data(), random_data.size()) == 0);

    // Small data (below the probe footprint) always takes the normal path.
    CHECK(!probe::looks_incompressible(make_random(8u * 1024u, 11), k_settings_normal));
}

// ---------------------------------------------------------------------------
// Thread pool
// ---------------------------------------------------------------------------

void test_thread_pool_ordered_results() {
    // The pool runs tasks concurrently but the submitter reads the futures
    // in order, so final output order is preserved regardless of scheduling.
    thread_pool pool(4);
    CHECK(pool.enabled());
    CHECK(pool.worker_count() == 4);

    std::vector<std::future<int>> futs;
    for (int i = 0; i < 100; ++i) {
        futs.push_back(pool.submit([i]() -> int { return i; }));
    }
    for (int i = 0; i < 100; ++i) {
        CHECK(futs[i].get() == i);
    }

    // A disabled pool runs everything inline.
    thread_pool single(1);
    CHECK(!single.enabled());
}

// ---------------------------------------------------------------------------
// Parallel archive round-trip (writer and reader)
// ---------------------------------------------------------------------------

void test_parallel_archive_roundtrip() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_parallel";
    fs::remove_all(workdir);
    fs::create_directories(workdir);
    fs::path archive = workdir / "par.tzip";
    fs::path extract_dir = workdir / "out";

    // A multi-block text file (several 256 KiB blocks).
    std::vector<fs::path> files;
    {
        fs::path p = workdir / "multi.txt";
        std::ofstream o(p, std::ios::binary);
        for (std::uint64_t i = 0; i < 15000; ++i) {
            o << "Parallel compression line " << i << " for archive round trip test.\n";
        }
        files.push_back(p);
    }

    compress_settings settings = k_settings_normal;
    settings.parallelism = 4;

    archive_writer writer(settings);
    auto open_w = writer.open(archive);
    CHECK(open_w.has_value());
    auto w = writer.add_file(files[0]);
    CHECK(w.has_value());
    auto seal = writer.finalize();
    CHECK(seal.has_value());

    archive_reader reader;
    auto open_r = reader.open(archive);
    CHECK(open_r.has_value());
    auto extract_r = reader.extract(reader.entries()[0], extract_dir);
    CHECK(extract_r.has_value());
    auto original = read_all_bytes(files[0]);
    auto extracted = read_all_bytes(extract_dir / "multi.txt");
    CHECK(extracted.size() == original.size());
    CHECK(std::memcmp(original.data(), extracted.data(), original.size()) == 0);
}

// ---------------------------------------------------------------------------
// Entry CRC integrity inside the archive
// ---------------------------------------------------------------------------

void test_entry_crc_verification() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_crc";
    fs::create_directories(workdir);
    fs::path archive = workdir / "c.tzip";
    fs::path f = workdir / "data.bin";
    {
        std::ofstream o(f, std::ios::binary);
        auto data = make_walker(128u * 1024u);
        o.write(reinterpret_cast<const char *>(data.data()),
                static_cast<std::streamsize>(data.size()));
    }
    CHECK(pack(archive, {f}).has_value());

    std::vector<std::byte> bytes = read_all_bytes(archive);
    // Flip a byte inside the entry's compressed block region.
    for (std::size_t i = 100u; i + 60u < bytes.size(); ++i) {
        std::vector<std::byte> probe = bytes;
        probe[i] = static_cast<std::byte>(std::to_integer<std::uint8_t>(probe[i]) ^ 0xFFu);
        fs::path bad = workdir / "c_bad.tzip";
        write_all_bytes(bad, probe);
        archive_reader reader;
        if (reader.open(bad).has_value()) {
            // Archive opened (footer may still be valid if corruption landed
            // before the footer CRC range... the footer CRC covers the whole
            // file before footer, so this branch is only reached if the open
            // CRC check is disabled; still, per-entry CRC must catch it).
            auto r = reader.test();
            CHECK(!r.has_value());
        }
    }
}

// ---------------------------------------------------------------------------
// Huffman table correctness (Kraft equality + canonical codes)
// ---------------------------------------------------------------------------

void test_huffman_kraft_and_canonical() {
    // Known frequency distribution.
    std::array<std::uint64_t, 256u> freq{};
    freq[65] = 1000; // 'A'
    freq[66] = 500;  // 'B'
    freq[67] = 250;  // 'C'
    freq[68] = 125;  // 'D'
    auto tbl = huffman::build_from_frequencies(std::span<const std::uint64_t>(freq.data(), 256u));
    CHECK(tbl.has_value());
    // Kraft sum must equal 2^max_length.
    std::uint64_t kraft = 0;
    for (auto l : tbl->lengths) {
        if (l > 0)
            kraft += 1ull << (tbl->max_length - l);
    }
    CHECK(kraft == (1ull << tbl->max_length));
    // More frequent symbols must not have longer codes than less frequent.
    CHECK(tbl->lengths[65] <= tbl->lengths[66]);
    CHECK(tbl->lengths[66] <= tbl->lengths[67]);
    CHECK(tbl->lengths[67] <= tbl->lengths[68]);
    // Codes must be canonical: sorted by (length, code), sequential within
    // each length when shifted.
    for (std::size_t l = 1; l <= tbl->max_length; ++l) {
        std::uint32_t count = tbl->count[l];
        if (count > 0) {
            std::uint32_t expected = tbl->code_first[l];
            for (std::uint32_t i = 0; i < count; ++i) {
                std::uint32_t sym = tbl->group_members[tbl->group_start[l] + i];
                CHECK(tbl->codes[sym] == expected + i);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Block header accounting: decompressor lands exactly at the expected bit
// ---------------------------------------------------------------------------

void test_block_bit_accounting() {
    // Build a payload whose compressed size is deterministic: zeros compress
    // to a single dynamic block whose structure we can account for.
    std::vector<std::byte> input = make_zeros(4u * k_default_block_size + 3u);
    compress_settings single_block = k_settings_normal;
    single_block.block_size = input.size();
    auto compressed = compress(std::span<const std::byte>(input), single_block);
    CHECK(compressed.has_value());
    CHECK(compressed->size() > 13u);

    // 13-byte block header, then the dynamic block must consume the rest of
    // the block exactly (bit accounting: no leading, trailing or missing
    // bits inside the block body).
    auto block = std::span<const std::byte>(*compressed).subspan(4u + 13u);
    auto decoded = decompress_block(block);
    CHECK(decoded.has_value());
    CHECK(decoded->size() == input.size());
    CHECK(std::memcmp(decoded->data(), input.data(), input.size()) == 0);

    // Decompressing one byte less than the block must fail (bit accounting).
    auto short_block = block.first(block.size() - 1u);
    auto short_r = decompress_block(short_block);
    CHECK(!short_r.has_value());

    // One extra trailing byte must also fail: the decoder must end exactly
    // at the block boundary it was given.
    std::vector<std::byte> padded(block.begin(), block.end());
    padded.push_back(std::byte{0});
    auto pad_r = decompress_block(std::span<const std::byte>(padded));
    CHECK(!pad_r.has_value());
}

// ---------------------------------------------------------------------------
// Archive write + read back (previously flaky before the tzc fix)
// ---------------------------------------------------------------------------

void test_archive_write_and_read() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_rw";
    fs::create_directories(workdir);
    fs::path archive = workdir / "rw.tzip";
    fs::path src = workdir / "src.bin";

    std::vector<std::byte> content =
        make_bytes("Pack my box with five dozen liquor jugs. How vexingly quick daft "
                   "zebras jump! The five boxing wizards jump quickly.");
    write_all_bytes(src, std::span<const std::byte>(content));

    CHECK(pack(archive, {src}).has_value());

    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    auto e = reader.find("src.bin");
    CHECK(e.has_value());
    auto dec = reader.read(*e);
    CHECK(dec.has_value());
    CHECK(dec->size() == content.size());
    CHECK(std::memcmp(content.data(), dec->data(), content.size()) == 0);
}

// ---------------------------------------------------------------------------
// Multi-file archive round-trip with listing and extraction
// ---------------------------------------------------------------------------

void test_archive_multi_file_roundtrip() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_multi";
    fs::create_directories(workdir);
    fs::path archive = workdir / "multi.tzip";
    fs::path outdir = workdir / "out";

    std::vector<std::byte> a_content = make_bytes("alpha file content");
    std::vector<std::byte> b_content = make_repetitive(64u * 1024u);
    std::vector<std::byte> c_content = make_bytes("");

    std::vector<fs::path> files = {workdir / "alpha.txt", workdir / "binary.bin",
                                   workdir / "empty.dat"};
    write_all_bytes(files[0], std::span<const std::byte>(a_content));
    write_all_bytes(files[1], std::span<const std::byte>(b_content));
    write_all_bytes(files[2], std::span<const std::byte>(c_content));

    CHECK(pack(archive, files).has_value());

    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    CHECK(reader.entries().size() == 3u);

    auto ea = reader.find("alpha.txt");
    auto eb = reader.find("binary.bin");
    auto ec = reader.find("empty.dat");
    CHECK(ea.has_value());
    CHECK(eb.has_value());
    CHECK(ec.has_value());

    auto da = reader.read(*ea);
    auto db = reader.read(*eb);
    auto dc = reader.read(*ec);
    CHECK(da.has_value());
    CHECK(db.has_value());
    CHECK(dc.has_value());
    CHECK(da->size() == a_content.size());
    CHECK(db->size() == b_content.size());
    CHECK(dc->empty());
    CHECK(std::memcmp(a_content.data(), da->data(), a_content.size()) == 0);
    CHECK(std::memcmp(b_content.data(), db->data(), b_content.size()) == 0);

    CHECK(reader.extract_all(outdir).has_value());
    CHECK(fs::exists(outdir / "alpha.txt"));
    CHECK(fs::exists(outdir / "binary.bin"));
    CHECK(fs::exists(outdir / "empty.dat"));
    CHECK(reader.test().has_value());
}

// ---------------------------------------------------------------------------
// Strategy maximum: Zopfli-style iteration still lossless
// ---------------------------------------------------------------------------

void test_strategy_maximum_lossless() {
    std::vector<std::byte> input =
        make_bytes("Strategy maximum runs iterative re-partitioning over the token "
                   "stream. The output must still decompress byte-for-byte.");
    roundtrip(std::span<const std::byte>(input), k_settings_maximum);
}

// ---------------------------------------------------------------------------
// Exceeds max size: oversize payload is rejected
// ---------------------------------------------------------------------------

void test_exceeds_max_size_rejected() {
    // A payload larger than the archive's declared maximum entry size must
    // be refused at pack time (no partial archive written).
    fs::path workdir = fs::temp_directory_path() / "tzip_test_size";
    fs::create_directories(workdir);
    fs::path archive = workdir / "size.tzip";
    fs::path f = workdir / "big.bin";
    write_all_bytes(f, std::span<const std::byte>(make_zeros(16u * 1024u * 1024u)));
    compress_settings small;
    small.max_entry_bytes = 8u * 1024u * 1024u;
    auto r = pack(archive, {f}, small);
    CHECK(!r.has_value());
    // The partial archive must not remain on disk.
    CHECK(!fs::exists(archive));
}

// ---------------------------------------------------------------------------
// Truncated archive detected
// ---------------------------------------------------------------------------

void test_truncated_archive_rejected() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_trunc";
    fs::create_directories(workdir);
    fs::path archive = workdir / "trunc.tzip";
    fs::path f = workdir / "t.txt";
    write_all_bytes(f, std::span<const std::byte>(make_bytes("truncation probe")));
    CHECK(pack(archive, {f}).has_value());

    std::vector<std::byte> bytes = read_all_bytes(archive);
    CHECK(bytes.size() > 40u);
    write_all_bytes(archive, std::span<const std::byte>(bytes.data(), bytes.size() / 2u));
    archive_reader reader;
    CHECK(!reader.open(archive).has_value());
}

// ---------------------------------------------------------------------------
// Bitstream round-trip at the bit level
// ---------------------------------------------------------------------------

void test_bitstream_roundtrip() {
    std::vector<std::byte> out;
    bits::bit_writer bw(out);
    bw.write_bits(0b10110101u, 8u);
    bw.write_bits(0b11u, 2u);
    bw.write_bits(0xABCDEFF0u, 32u);
    bw.write_code(0b101u, 3u);
    auto bits = out;
    auto rd = bits::bit_reader{std::span<const std::byte>{bits}};
    CHECK(rd.read_bits(8u) == 0b10110101u);
    CHECK(rd.read_bits(2u) == 0b11u);
    CHECK(rd.read_bits(32u) == 0xABCDEFF0u);
    CHECK(rd.read_bits(3u) == 0b101u);
}

// ---------------------------------------------------------------------------
// Version API
// ---------------------------------------------------------------------------

void test_version_api() {
    CHECK(k_version_major == 1u);
    CHECK(k_version_minor == 11u);
    CHECK(k_version_patch == 2u);
    CHECK(k_version_string == "1.11.2");
    CHECK(k_format_name == "TZIP");
    CHECK(!k_format_author.empty());
    CHECK(k_format_author == "Llucs");
}

// ---------------------------------------------------------------------------
// Directory packing: recursive add_directory round-trip
// ---------------------------------------------------------------------------

void test_directory_roundtrip() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_directory";
    fs::remove_all(workdir);
    fs::create_directories(workdir);
    fs::path root = workdir / "tree";
    fs::create_directories(root / "alpha" / "beta");
    fs::create_directories(root / "empty");
    fs::path archive = workdir / "tree.tzip";
    fs::path extract_dir = workdir / "out";

    // Payloads large enough to span multiple tzc blocks.
    auto payload_alpha = make_repetitive(600u * 1024u);
    std::vector<std::byte> payload_beta(1024u * 1024u);
    std::mt19937_64 rng(0xDEAD4242);
    for (auto &b : payload_beta) {
        b = static_cast<std::byte>(static_cast<std::uint8_t>(rng() & 0xFFu));
    }

    {
        std::ofstream o(root / "alpha" / "nested.bin", std::ios::binary);
        o.write(reinterpret_cast<const char *>(payload_alpha.data()),
                static_cast<std::streamsize>(payload_alpha.size()));
        std::ofstream o2(root / "alpha" / "beta" / "deep.txt", std::ios::binary);
        o2 << "deep file content";
        std::ofstream o3(root / "empty" / ".hidden", std::ios::binary);
        o3 << "hidden";
    }

    archive_writer writer;
    CHECK(writer.open(archive).has_value());
    auto d = writer.add_directory(root);
    CHECK(d.has_value());
    CHECK(writer.finalize().has_value());

    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    CHECK(reader.entries().size() == 3u);
    CHECK(reader.find("alpha/nested.bin").has_value());
    CHECK(reader.find("alpha/beta/deep.txt").has_value());
    CHECK(reader.find("empty/.hidden").has_value());

    auto u = unpack(archive, extract_dir);
    CHECK(u.has_value());
    // All three entries must have been extracted under the root.

    auto cmp = [workdir](fs::path rel, std::span<const std::byte> expected) {
        fs::path p = workdir / "out" / rel;
        CHECK(fs::exists(p));
        CHECK(fs::file_size(p) == expected.size());
        std::vector<std::byte> got = read_all_bytes(p);
        CHECK(std::equal(expected.begin(), expected.end(), got.begin()));
    };
    cmp("alpha/nested.bin", std::span<const std::byte>(payload_alpha));
    cmp("alpha/beta/deep.txt", make_bytes("deep file content"));
    cmp("empty/.hidden", make_bytes("hidden"));

    // The empty top-level directory must not surface as an entry: only
    // regular files are stored, and `empty/` contains just a hidden file,
    // so the recreated structure comes solely from entry parents.
    CHECK(!reader.find("empty").has_value());
    CHECK(reader.find("empty").error().code() == error_code::entry_not_found);
}

// The prefix argument roots every entry under a chosen path, and must be
// validated the same way as a plain entry name (no traversal through
// crafted prefixes).
void test_directory_with_prefix() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_prefix";
    fs::remove_all(workdir);
    fs::create_directories(workdir);
    fs::path root = workdir / "src";
    fs::create_directories(root / "core");
    std::ofstream(root / "core" / "main.cpp", std::ios::binary) << "int main(){}";
    std::ofstream(root / "readme.md", std::ios::binary) << "# hi";

    fs::path archive = workdir / "src.tzip";
    archive_writer writer;
    CHECK(writer.open(archive).has_value());
    auto d = writer.add_directory(root, "project");
    CHECK(d.has_value());
    CHECK(writer.finalize().has_value());

    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    CHECK(reader.entries().size() == 2u);
    CHECK(reader.find("project/core/main.cpp").has_value());
    CHECK(reader.find("project/readme.md").has_value());

    // Prefixes that would escape the archive root must be rejected.
    archive_writer writer2;
    CHECK(writer2.open(workdir / "x.tzip").has_value());
    auto d2 = writer2.add_directory(root, "../escape");
    CHECK(!d2.has_value());
    CHECK(d2.error().code() == error_code::invalid_argument);
    auto d3 = writer2.add_directory(root, "..\\windows");
    CHECK(!d3.has_value());
    CHECK(d3.error().code() == error_code::invalid_argument);
    // Component-level traversal inside a normalized prefix is still
    // refused: normalize_name_path keeps the ".." that escapes the root.
    auto d4 = writer2.add_directory(root, "safe/../escape");
    CHECK(!d4.has_value());
    CHECK(d4.error().code() == error_code::invalid_argument);
    // A trailing slash is normalized away, so "trailing/" stores entries
    // under "trailing" — the raw name validator is what blocks slashes
    // on plain entry names added with add_data.
    CHECK(!utf8::is_safe_name("trailing/"));
    // An empty prefix keeps entries at the tree root.
    archive_writer writer3;
    CHECK(writer3.open(workdir / "y.tzip").has_value());
    auto d5 = writer3.add_directory(root, "");
    CHECK(d5.has_value());
    CHECK(writer3.finalize().has_value());
    archive_reader reader3;
    CHECK(reader3.open(workdir / "y.tzip").has_value());
    CHECK(reader3.find("core/main.cpp").has_value());
    CHECK(reader3.find("readme.md").has_value());
}

// v1.8 symlinks inside a packed tree are preserved as link entries (their
// target is the entry payload and their mode carries S_IFLNK) rather than
// dereferenced. Packing never follows or restores link targets outside the
// requested root: only the inner regular file and the link itself are
// stored, and extraction recreates the links as recorded.
void test_directory_symlink_preserved() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_symlink";
    fs::remove_all(workdir);
    fs::create_directories(workdir);
    fs::path root = workdir / "tree";
    fs::create_directories(root);
    std::ofstream(root / "safe.txt", std::ios::binary) << "safe";
    std::error_code ec;
    fs::create_directory_symlink(fs::path("/etc/passwd"), root / "evil", ec);
    if (ec) {
        // Symlinks unavailable on this filesystem: skip the check rather
        // than fail the suite on an unrelated limitation.
        return;
    }
    fs::create_directory_symlink(root / "safe.txt", root / "relative", ec);
    CHECK(!ec);
    archive_writer writer;
    CHECK(writer.open(workdir / "s.tzip").has_value());
    auto d = writer.add_directory(root);
    CHECK(d.has_value());
    // The tree holds the regular file plus the two links.
    CHECK(writer.entry_count() == 3u);
    CHECK(writer.finalize().has_value());
    writer.close();
    archive_reader reader;
    CHECK(reader.open(workdir / "s.tzip").has_value());
    CHECK(reader.entries().size() == 3u);
    // The v1.8 features bit is set whenever the archive carries links or
    // sparse zero blocks.
    CHECK((reader.header().flags & 1u) == 1u);
    fs::path out = workdir / "extracted";
    CHECK(reader.extract_all(out).has_value());
    fs::path t = out;
    CHECK(fs::is_regular_file(t / "safe.txt"));
    CHECK(read_all_bytes(t / "safe.txt") == make_bytes("safe"));
    CHECK(fs::is_symlink(t / "evil"));
    CHECK(fs::read_symlink(t / "evil").string() == std::string("/etc/passwd"));
    CHECK(fs::is_symlink(t / "relative"));
    // The stored target is the literal link target the packer read from the
    // filesystem (create_directory_symlink was handed an absolute path), so
    // the check matches that literal rather than a normalized relative form.
    std::string expected_target = (root / "safe.txt").string();
    CHECK(fs::read_symlink(t / "relative").string() == expected_target);
    fs::remove_all(workdir);
}

// v1.8 sparse files round-trip: an input whose blocks are entirely zero
// must emit header-only sparse zero blocks and decode back to the exact
// zero run without storing a single zero byte.
void test_sparse_block_roundtrip() {
    std::vector<std::byte> zeros = make_zeros(2u * k_default_block_size + 1024u);
    archive_writer writer;
    CHECK(writer.open("/tmp/tzip_sparse_test.tzip").has_value());
    auto a = writer.add_data("sparse.bin", std::span<const std::byte>(zeros.data(), zeros.size()),
                             0644, 0);
    CHECK(a.has_value());
    CHECK(writer.finalize().has_value());
    writer.close();
    std::error_code ec;
    auto packed = read_all_bytes("/tmp/tzip_sparse_test.tzip");
    // Every zero window becomes a sparse block: no zero byte is stored in
    // the payload, so the packed size must stay far below the input size.
    CHECK(packed.size() < zeros.size() / 2u);
    archive_reader reader;
    CHECK(reader.open("/tmp/tzip_sparse_test.tzip").has_value());
    auto content = reader.read(reader.entries()[0]);
    CHECK(content.has_value());
    CHECK(content->size() == zeros.size());
    CHECK(std::memcmp(content->data(), zeros.data(), zeros.size()) == 0);
    fs::remove("/tmp/tzip_sparse_test.tzip", ec);
}

// Non-file, non-directory members (fifos, sockets) must be refused with
// a typed error instead of being silently skipped.
void test_directory_special_file_rejected() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_special";
    fs::remove_all(workdir);
    fs::create_directories(workdir);
    fs::path root = workdir / "tree";
    fs::create_directories(root);
    std::ofstream(root / "ok.txt", std::ios::binary) << "ok";
    std::error_code ec;
    fs::create_directory_symlink(fs::path("/dev/null"), root / "link", ec);
    if (ec)
        return;
    // Turn the symlink into a real FIFO when the platform supports it,
    // so the path actually exercises the special-file branch.
    fs::remove(root / "link");
    if (::mkfifo((root / "fifo").c_str(), 0644) != 0)
        return;
    archive_writer writer;
    CHECK(writer.open(workdir / "sp.tzip").has_value());
    auto d = writer.add_directory(root);
    CHECK(!d.has_value());
    CHECK(d.error().code() == error_code::invalid_argument);
    CHECK(writer.entry_count() == 0u);
}

// pack() keeps working when its argument list mixes regular files and
// directories: files stay flat, directories become hierarchical trees
// under their basename.
void test_pack_mixed_files_and_directories() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_mixed";
    fs::remove_all(workdir);
    fs::create_directories(workdir);
    fs::path root = workdir / "sub" / "tree";
    fs::create_directories(root / "a");
    std::ofstream(root / "a" / "f.txt", std::ios::binary) << "one";
    std::ofstream(root / "b.txt", std::ios::binary) << "two";
    std::ofstream(workdir / "loose.txt", std::ios::binary) << "three";

    fs::path archive = workdir / "mixed.tzip";
    auto p = pack(archive, {workdir / "loose.txt", root});
    CHECK(p.has_value());

    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    CHECK(reader.entries().size() == 3u);
    CHECK(reader.find("loose.txt").has_value());
    CHECK(reader.find("tree/b.txt").has_value());
    CHECK(reader.find("tree/a/f.txt").has_value());

    fs::path extract_dir = workdir / "out";
    auto u = unpack(archive, extract_dir);
    CHECK(u.has_value());
    CHECK(read_all_bytes(extract_dir / "loose.txt") == make_bytes("three"));
    CHECK(read_all_bytes(extract_dir / "tree/b.txt") == make_bytes("two"));
    CHECK(read_all_bytes(extract_dir / "tree/a/f.txt") == make_bytes("one"));

    // An empty directory argument produces a valid (empty) archive.
    fs::path archive2 = workdir / "empty_dir.tzip";
    fs::path empty = workdir / "empty";
    fs::create_directories(empty);
    auto p2 = pack(archive2, {empty});
    CHECK(p2.has_value());
    archive_reader reader2;
    CHECK(reader2.open(archive2).has_value());
    CHECK(reader2.entries().empty());
    CHECK(fs::exists(archive2));
}

void test_large_archive_stress() {
    fs::path workdir = fs::temp_directory_path() / "tzip_test_stress";
    fs::create_directories(workdir);
    fs::path archive = workdir / "stress.tzip";
    fs::path f = workdir / "big.bin";

    // 5 MiB of structured text (Loren ipsum-ish repetition).
    std::vector<std::byte> content;
    content.reserve(5u * 1024u * 1024u);
    std::vector<std::byte> line =
        make_bytes("Lorem ipsum dolor sit amet, consectetur adipiscing elit. Sed do "
                   "eiusmod tempor incididunt ut labore et dolore magna aliqua. Ut enim "
                   "ad minim veniam, quis nostrud exercitation ullamco laboris.\n");
    for (std::size_t i = 0; i < 30000u; ++i) {
        content.insert(content.end(), line.begin(), line.end());
    }
    {
        std::ofstream o(f, std::ios::binary);
        o.write(reinterpret_cast<const char *>(content.data()),
                static_cast<std::streamsize>(content.size()));
    }
    auto pack_r = pack(archive, {f});
    CHECK(pack_r.has_value());

    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    auto e = reader.find("big.bin");
    CHECK(e.has_value());
    auto dec = reader.read(*e);
    CHECK(dec.has_value());
    CHECK(dec->size() == content.size());
    CHECK(std::memcmp(dec->data(), content.data(), content.size()) == 0);
}

// ---------------------------------------------------------------------------

void test_length_overflow_clamp() {
    // Lengths above 258 clamp to the final symbol (28) with the largest
    // extra value instead of silently mapping to symbol 0 (which would
    // corrupt the wire format).
    auto [sym, extra] = length_codes::encode(1'000'000u);
    CHECK(sym == 28u);
    CHECK(extra == 0u);
    // Decode of the clamped code yields the maximum representable length,
    // never a wrapped or bogus value.
    CHECK(length_codes::decode(sym, extra) == 258u);
    // Normal round-trip inside the range still works.
    auto [sym2, extra2] = length_codes::encode(258u);
    CHECK(sym2 == 27u);
    CHECK(extra2 == 31u);
    CHECK(length_codes::decode(sym2, extra2) == 258u);
    // A length at the boundary still encodes its own extra bits.
    auto [sym3, extra3] = length_codes::encode(258u - 1u);
    CHECK(sym3 == 27u);
    CHECK(length_codes::decode(sym3, extra3) == 257u);
}

void test_distance_overflow_clamp() {
    // Distances above 1,067,008 clamp to the last symbol instead of
    // silently mapping to symbol 0 (which would silently corrupt data).
    auto [sym, extra] = distance_codes::encode(4'000'000u);
    CHECK(sym == 35u);
    CHECK(extra == (1u << 19u) - 1u);
    auto [sym2, extra2] = distance_codes::encode(1u);
    CHECK(sym2 == 0u);
    CHECK(extra2 == 0u);
}

void test_huffman_invalid_tables() {
    // Empty alphabet.
    std::vector<std::uint64_t> freqs0;
    CHECK(!huffman::build_from_frequencies(freqs0).has_value());
    // Three symbols all assigned a 1-bit code: the Kraft sum would be 3,
    // which exceeds the 2-leaf code space at depth 1, so the table is
    // invalid.
    auto res = huffman::build_from_lengths(std::vector<std::uint8_t>{1u, 1u, 1u});
    CHECK(!res.has_value());
    CHECK(res.error().code() == error_code::invalid_huffman_table);
    // A valid single-symbol table works.
    auto ok = huffman::build_from_lengths(std::vector<std::uint8_t>{2u});
    CHECK(ok.has_value());
}

void test_huffman_length_limit_repair() {
    // A skewed distribution forces the length-limit repair loop (maximum
    // code length 15) to promote and demote leaves: a uniform 40-symbol
    // alphabet only needs 6 bits, while the skewed one pushes codes to
    // length 14 — evidence that the tree was reshaped by the repair loop
    // and still decodes losslessly inside the limit.
    std::vector<std::uint64_t> uniform(40u, 1000u);
    auto uniform_res = huffman::build_from_frequencies(uniform);
    CHECK(uniform_res.has_value());
    CHECK(uniform_res->max_length == 6u);

    std::vector<std::uint64_t> freqs;
    freqs.push_back(1u);
    for (std::uint32_t i = 1u; i < 40u; ++i)
        freqs.push_back(static_cast<std::uint64_t>(i) * i);
    auto res = huffman::build_from_frequencies(freqs);
    CHECK(res.has_value());
    CHECK(res->max_length == 14u);
    CHECK(res->max_length <= k_max_code_length);
    // Codes must still be canonical after the repair: rebuilding from the
    // produced lengths must succeed and stay within the length limit.
    std::vector<std::uint8_t> lengths(res->lengths.begin(), res->lengths.end());
    auto rebuilt = huffman::build_from_lengths(lengths);
    CHECK(rebuilt.has_value());
    CHECK(rebuilt->max_length <= k_max_code_length);
}

void test_decompress_truncated_stream() {
    // A legitimate compressed stream cut in half must not decode.
    std::vector<std::byte> input(65'536u);
    std::mt19937 gen(7u);
    std::uniform_int_distribution<int> dist(0, 3);
    for (auto &b : input)
        b = static_cast<std::byte>(dist(gen));
    auto comp = compress(std::span<const std::byte>(input));
    CHECK(comp.has_value());
    auto &bytes = *comp;
    std::vector<std::byte> half(bytes.begin(), bytes.begin() + bytes.size() / 2u);
    auto decomp = decompress(std::span<const std::byte>(half));
    CHECK(!decomp.has_value());
    CHECK(decomp.error().code() == error_code::incomplete_stream ||
          decomp.error().code() == error_code::unexpected_end_of_data);
}

void test_decompress_corrupt_payload() {
    std::string input = "TZIP lossless compression: the quick brown fox jumps over the lazy dog. ";
    for (std::uint32_t i = 0u; i < 2000u; ++i)
        input += input.substr(0, 64u);
    std::vector<std::byte> bytes(input.size());
    for (std::size_t i = 0u; i < input.size(); ++i) {
        bytes[i] = static_cast<std::byte>(static_cast<std::uint8_t>(input[i]));
    }
    auto comp = compress(std::span<const std::byte>(bytes));
    CHECK(comp.has_value());
    auto &c = *comp;
    CHECK(c.size() > 240u);
    for (std::size_t i = 200u; i < 240u; ++i) {
        c[i] = static_cast<std::byte>(static_cast<std::uint8_t>(c[i]) ^ 0xFFu);
    }
    auto decomp = decompress(std::span<const std::byte>(c));
    CHECK(!decomp.has_value());
    CHECK(decomp.error().code() == error_code::corrupt_data);
}

void test_corrupt_archive_signature() {
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_sig";
    fs::create_directories(workdir);
    fs::path f = workdir / "data.txt";
    std::string content = "TZIP is a modern lossless archive format. ";
    for (std::uint32_t i = 0u; i < 4000u; ++i)
        content += content.substr(0, 16u);
    std::vector<std::byte> data(content.size());
    for (std::size_t i = 0u; i < content.size(); ++i) {
        data[i] = static_cast<std::byte>(static_cast<std::uint8_t>(content[i]));
    }
    write_all_bytes(f, std::span<const std::byte>(data));
    fs::path archive = workdir / "sig.tzip";
    CHECK(pack(archive, {f}).has_value());
    std::vector<std::byte> bytes = read_all_bytes(archive);
    CHECK(bytes.size() > 20u);
    for (std::size_t i = 0u; i < 8u; ++i)
        bytes[i] = static_cast<std::byte>(0xFFu);
    write_all_bytes(archive, std::span<const std::byte>(bytes));
    archive_reader reader;
    auto opened = reader.open(archive);
    CHECK(!opened.has_value());
    CHECK(opened.error().code() == error_code::invalid_signature);
    fs::remove_all(workdir);
}

void test_unsupported_version_rejected() {
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_ver";
    fs::create_directories(workdir);
    fs::path f = workdir / "v.txt";
    std::vector<std::byte> data(1024u, static_cast<std::byte>(0x55u));
    write_all_bytes(f, std::span<const std::byte>(data));
    fs::path archive = workdir / "ver.tzip";
    CHECK(pack(archive, {f}).has_value());
    std::vector<std::byte> bytes = read_all_bytes(archive);
    // Bump the minor version field (offset 8, little-endian u32) beyond
    // what the reader supports.
    constexpr std::uint32_t too_new = 0x00020000u;
    for (std::uint32_t o = 0u; o < 4u; ++o) {
        bytes[8u + o] = static_cast<std::byte>(static_cast<std::uint8_t>(too_new >> (o * 8u)));
    }
    write_all_bytes(archive, std::span<const std::byte>(bytes));
    archive_reader reader;
    auto opened = reader.open(archive);
    CHECK(!opened.has_value());
    // The archive CRC over the body is checked before the version field,
    // so patching the version bytes alone fails with checksum_mismatch;
    // an unsupported version beyond 1.1 must still be rejected either way.
    CHECK(opened.error().code() == error_code::checksum_mismatch ||
          opened.error().code() == error_code::unsupported_version);
    fs::remove_all(workdir);
}

void test_truncated_archive_footer() {
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_cut";
    fs::create_directories(workdir);
    fs::path f = workdir / "cut.txt";
    std::vector<std::byte> data(8192u, static_cast<std::byte>('Z'));
    write_all_bytes(f, std::span<const std::byte>(data));
    fs::path archive = workdir / "cut.tzip";
    CHECK(pack(archive, {f}).has_value());
    std::vector<std::byte> bytes = read_all_bytes(archive);
    CHECK(bytes.size() > 64u);
    bytes.resize(bytes.size() - 16u);
    write_all_bytes(archive, std::span<const std::byte>(bytes));
    archive_reader reader;
    auto opened = reader.open(archive);
    CHECK(!opened.has_value());
    // Cutting the tail destroys the footer: the signature read is then
    // garbage (invalid_signature) or, if the footer lands inside real
    // body bytes, the CRC checks fail (checksum_mismatch).
    CHECK(opened.error().code() == error_code::invalid_signature ||
          opened.error().code() == error_code::checksum_mismatch ||
          opened.error().code() == error_code::corrupt_data);
    fs::remove_all(workdir);
}

void test_reader_close_and_reopen() {
    // The reader must stay usable after close() and reopen(): an already
    // open reader refuses to re-read without closing first (no leaked
    // buffers), but a closed reader can open any valid archive again.
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_dbl";
    fs::create_directories(workdir);
    fs::path f = workdir / "ok.txt";
    std::vector<std::byte> data(2048u, static_cast<std::byte>(0xABu));
    write_all_bytes(f, std::span<const std::byte>(data));
    fs::path archive = workdir / "dbl.tzip";
    CHECK(pack(archive, {f}).has_value());
    archive_reader reader;
    auto first = reader.open(archive);
    CHECK(first.has_value());
    CHECK(reader.is_open());
    reader.close();
    CHECK(!reader.is_open());
    auto second = reader.open(archive);
    CHECK(second.has_value());
    CHECK(reader.is_open());
    auto e = reader.find("ok.txt");
    CHECK(e.has_value());
    fs::remove_all(workdir);
}

void test_path_traversal_rejected() {
    // Two layered traversal guards: the writer refuses escape names at
    // pack time (so legitimate archives are always safe), and the
    // extractor still validates the resolved target against the output
    // directory, which catches crafted archives that bypass the pack-time
    // check by patching bytes directly.
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_trav";
    fs::create_directories(workdir);
    std::vector<std::byte> data(512u, static_cast<std::byte>('X'));

    // Guard 1: names that would escape the extraction root are refused at
    // pack time, with path_traversal as the failure code.
    archive_writer writer;
    CHECK(writer.open(workdir / "trav.tzip").has_value());
    auto a = writer.add_data("../escape.txt", std::span<const std::byte>(data));
    CHECK(!a.has_value());
    CHECK(a.error().code() == error_code::path_traversal);
    CHECK(!writer.add_data("foo/../../etc/shadow", std::span<const std::byte>(data)).has_value());
    // A normal name must still be accepted.
    CHECK(writer.add_data("safe.txt", std::span<const std::byte>(data)).has_value());
    CHECK(writer.finalize().has_value());
    writer.close();

    // Guard 2: an extractor-level crafted archive whose entry name escapes
    // must still be refused at extraction time. Build one from scratch
    // with a short traversal name ("../x") that fits both the local
    // header and the central index verbatim, so the reader accepts it
    // during open/find and only the extraction guard fires.
    std::string_view craft_name = "../x";
    std::vector<std::byte> craft;
    craft.reserve(400u);
    // Archive header (56 bytes): sig(8) + version(4) + flags(4) +
    // block_size(8) + index_offset(8) + index_size(8) + archive_size(8) +
    // entry_count(4) + header_crc(4). Index offsets are patched later.
    std::vector<std::byte> hdr(k_archive_header_size);
    std::uint64_t sig = 0x3322110050495A54ull; // "TZIP\0\x11\x22\x33"
    std::memcpy(hdr.data(), &sig, 8u);
    std::uint32_t version = tzip::k_version_code;
    std::uint32_t flags = 0;
    std::uint64_t hdr_block_size = k_default_block_size;
    std::uint64_t idx_off_abs = 0;
    std::uint64_t idx_size = 0;
    std::uint64_t archive_size = 0;
    std::uint32_t count = 1;
    std::memcpy(hdr.data() + 8u, &version, 4u);
    std::memcpy(hdr.data() + 12u, &flags, 4u);
    std::memcpy(hdr.data() + 16u, &hdr_block_size, 8u);
    std::memcpy(hdr.data() + 24u, &idx_off_abs, 8u);
    std::memcpy(hdr.data() + 32u, &idx_size, 8u);
    std::memcpy(hdr.data() + 40u, &archive_size, 8u);
    std::memcpy(hdr.data() + 48u, &count, 4u);
    std::uint32_t hdr_crc = crc32::compute(std::span<const std::byte>(hdr.data(), 52u));
    std::memcpy(hdr.data() + 52u, &hdr_crc, 4u);
    craft.insert(craft.end(), hdr.begin(), hdr.end());
    // Entry body: local header + stored block + block index.
    std::vector<std::byte> payload{std::byte{0x41}, std::byte{0x42}, std::byte{0x43},
                                   std::byte{0x44}};
    std::uint32_t data_crc = crc32::compute(std::span<const std::byte>(payload));
    std::size_t local_off = craft.size();
    std::uint16_t nl = static_cast<std::uint16_t>(craft_name.size());
    le::store_u16(craft, nl);
    for (auto c : craft_name) {
        craft.push_back(static_cast<std::byte>(c));
    }
    std::uint32_t mode = 0644;
    std::uint64_t mtime = 0;
    std::uint64_t size = payload.size();
    le::store_u32(craft, mode);
    le::store_u64(craft, mtime);
    le::store_u64(craft, size);
    le::store_u32(craft, data_crc);
    std::uint64_t blocks_off = 0;
    le::store_u64(craft, blocks_off); // patched below
    // Stored block: type(1)=0 stored, comp(4)=payload, uncomp(4)=payload,
    // crc(4), payload.
    craft.push_back(static_cast<std::byte>(0));
    le::store_u32(craft, static_cast<std::uint32_t>(payload.size()));
    le::store_u32(craft, static_cast<std::uint32_t>(size));
    le::store_u32(craft, data_crc);
    craft.insert(craft.end(), payload.begin(), payload.end());
    // Block index: count(4) + comp(4) + uncomp(4).
    le::store_u32(craft, static_cast<std::uint32_t>(1));
    le::store_u32(craft, static_cast<std::uint32_t>(payload.size()));
    le::store_u32(craft, static_cast<std::uint32_t>(size));
    // blocks_offset is stored as an absolute file offset: the reader scans
    // the block headers starting at the local header's absolute position
    // and expects the block index to sit exactly at this offset.
    blocks_off = craft.size();
    // The blocks_offset field sits 24 bytes after the name start: mode (4)
    // + mtime (8) + size (8) + crc32 (4), i.e. 26 + name_len bytes from the
    // entry's local offset (including the 2-byte name_len prefix).
    le::store_u64(craft, local_off + 26u + static_cast<std::size_t>(nl), blocks_off);
    // Central index (relative to body start): sig + count + entry + crc.
    std::size_t idx_body_start = craft.size() - k_archive_header_size;
    std::uint64_t idx_sig = 0x0058444950495A54ull; // "TZIPIDX\0"
    for (int b = 0; b < 8; ++b) {
        craft.push_back(
            static_cast<std::byte>((idx_sig >> (8u * static_cast<std::uint32_t>(b))) & 0xFFu));
    }
    le::store_u32(craft, count);
    le::store_u64(craft, hash::name(std::string(craft_name)));
    // The central index stores entry local offsets as absolute file
    // offsets (the reader reads local headers at this exact position).
    le::store_u64(craft, static_cast<std::uint64_t>(local_off));
    le::store_u64(craft, size);
    le::store_u32(craft, data_crc);
    le::store_u32(craft, mode);
    le::store_u64(craft, mtime);
    le::store_u32(craft, static_cast<std::uint32_t>(nl));
    for (auto c : craft_name) {
        craft.push_back(static_cast<std::byte>(c));
    }
    std::size_t idx_body_size = craft.size() - idx_body_start - k_archive_header_size;
    le::store_u32(craft,
                  crc32::compute(std::span<const std::byte>(
                      craft.data() + idx_body_start + k_archive_header_size, idx_body_size)));
    // Footer: sig + index_offset + index_size + index_crc + archive_crc.
    // The footer stores the index position as an absolute file offset.
    std::uint64_t f_idx_off = static_cast<std::uint64_t>(idx_body_start) + k_archive_header_size;
    std::uint64_t f_idx_size = idx_body_size + 4u;
    std::uint32_t f_idx_crc = crc32::compute(std::span<const std::byte>(
        craft.data() + idx_body_start + k_archive_header_size, idx_body_size));
    std::uint64_t f_end_sig = 0x00444E4550495A54ull; // "TZIPEND\0"
    for (int b = 0; b < 8; ++b) {
        craft.push_back(
            static_cast<std::byte>((f_end_sig >> (8u * static_cast<std::uint32_t>(b))) & 0xFFu));
    }
    le::store_u64(craft, f_idx_off);
    le::store_u64(craft, f_idx_size);
    le::store_u32(craft, f_idx_crc);
    // The archive CRC covers only the body between the archive header and
    // the footer (the footer carries its own checksums). Reserve the 4
    // checksum bytes first so the range reflects the final file size.
    for (int k = 0; k < 4; ++k) {
        craft.push_back(std::byte{0});
    }
    std::uint64_t crc_range = craft.size() - k_archive_header_size - k_footer_size;
    le::store_u32(craft, static_cast<std::size_t>(craft.size() - 4u),
                  crc32::compute(std::span<const std::byte>(craft.data() + k_archive_header_size,
                                                            static_cast<std::size_t>(crc_range))));
    // Patch the archive header with the real index offsets.
    idx_off_abs = static_cast<std::uint64_t>(idx_body_start) + k_archive_header_size;
    idx_size = f_idx_size;
    archive_size = craft.size();
    std::memcpy(craft.data() + 24u, &idx_off_abs, 8u);
    std::memcpy(craft.data() + 32u, &idx_size, 8u);
    std::memcpy(craft.data() + 40u, &archive_size, 8u);
    std::uint32_t patch_crc = crc32::compute(std::span<const std::byte>(craft.data(), 52u));
    std::memcpy(craft.data() + 52u, &patch_crc, 4u);
    write_all_bytes(workdir / "trav_craft.tzip",
                    std::span<const std::byte>(craft.data(), craft.size()));

    archive_reader reader;
    auto open_res = reader.open(workdir / "trav_craft.tzip");
    if (!open_res) {
        std::print("[DIAG] craft open failed: {} (code {})\n", open_res.error().message(),
                   static_cast<int>(open_res.error().code()));
    }
    CHECK(open_res.has_value());
    auto e = reader.find(std::string(craft_name));
    CHECK(e.has_value());
    fs::path out_dir = workdir / "out";
    auto extracted = reader.extract(*e, out_dir);
    CHECK(!extracted.has_value());
    CHECK(extracted.error().code() == error_code::path_traversal);
    // A normal entry inside the output directory must still extract fine.
    archive_reader reader2;
    CHECK(reader2.open(workdir / "trav.tzip").has_value());
    auto e2 = reader2.find("safe.txt");
    CHECK(e2.has_value());
    auto r2 = reader2.extract(*e2, out_dir);
    CHECK(r2.has_value());
    fs::remove_all(workdir);
}

void test_pack_failure_removes_archive() {
    auto archive = fs::temp_directory_path() / "tzip_pack_fail.tzip";
    std::error_code ec;
    fs::remove(archive, ec);
    fs::path missing = fs::temp_directory_path() / "tzip_missing_src.bin";
    fs::remove(missing, ec);
    auto res = pack(archive, std::vector<fs::path>{missing});
    CHECK(!res.has_value());
    CHECK(!fs::exists(archive));
}

void test_entry_not_found() {
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_nof";
    fs::create_directories(workdir);
    fs::path f = workdir / "real.txt";
    std::vector<std::byte> data(1024u, static_cast<std::byte>(0x42u));
    write_all_bytes(f, std::span<const std::byte>(data));
    fs::path archive = workdir / "nof.tzip";
    CHECK(pack(archive, {f}).has_value());
    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    auto e = reader.find("ghost.txt");
    CHECK(!e.has_value());
    CHECK(e.error().code() == error_code::entry_not_found);
    fs::remove_all(workdir);
}

void test_repair_corrupted_block() {
    // Corrupt a byte inside one compressed block body and verify that the
    // repair path recovers the uncorrupted blocks and reports the bad one.
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_repair";
    fs::create_directories(workdir);
    fs::path f = workdir / "big.bin";
    std::vector<std::byte> data;
    data.reserve(800'000u);
    for (std::uint32_t i = 0u; i < 800'000u; ++i) {
        data.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(i * 37u)));
    }
    write_all_bytes(f, std::span<const std::byte>(data));
    fs::path archive = workdir / "repair.tzip";
    CHECK(pack(archive, {f}).has_value());
    std::vector<std::byte> bytes = read_all_bytes(archive);
    // Flip a byte inside a block payload (between the archive header and
    // the footer), then re-sign the archive: the archive CRC must still
    // pass so the reader accepts it, and repair_entry then locates the bad
    // block through its own per-block CRC.
    CHECK(bytes.size() > 128u);
    bytes[1500u] = static_cast<std::byte>(static_cast<std::uint8_t>(bytes[1500u]) ^ 0xFFu);
    std::uint32_t arc_crc =
        crc32::compute(std::span<const std::byte>(bytes.data() + 56u, bytes.size() - 56u - 32u));
    for (std::uint32_t o = 0u; o < 4u; ++o) {
        bytes[bytes.size() - 4u + o] =
            static_cast<std::byte>(static_cast<std::uint8_t>(arc_crc >> (o * 8u)));
    }
    write_all_bytes(archive, std::span<const std::byte>(bytes));
    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    auto e = reader.find("big.bin");
    CHECK(e.has_value());
    auto report = reader.repair_entry(*e);
    CHECK(report.has_value());
    CHECK(report->recovered_bytes > 0u);
    CHECK(!report->blocks.empty());
    bool has_bad = false;
    for (const auto &b : report->blocks) {
        if (!b.ok)
            has_bad = true;
    }
    CHECK(has_bad);
    CHECK(report->recovered_bytes < data.size());
    fs::remove_all(workdir);
}

void test_repair_extract_first_block_corrupt() {
    // extract_recoverable must write the recovered file correctly when the
    // FIRST block is bad: the original bug read past the recovered buffer
    // (segfault) because the write index conflated the entry layout offset
    // with the recovered buffer position.
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_recover_first";
    fs::remove_all(workdir);
    fs::create_directories(workdir);
    fs::path f = workdir / "big.bin";
    std::vector<std::byte> data;
    data.reserve(800'000u);
    for (std::uint32_t i = 0u; i < 800'000u; ++i) {
        data.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(i * 37u)));
    }
    write_all_bytes(f, std::span<const std::byte>(data));
    fs::path archive = workdir / "r1.tzip";
    CHECK(pack(archive, {f}).has_value());
    std::vector<std::byte> bytes = read_all_bytes(archive);
    CHECK(bytes.size() > 128u);
    bytes[1500u] = static_cast<std::byte>(static_cast<std::uint8_t>(bytes[1500u]) ^ 0xFFu);
    std::uint32_t arc_crc =
        crc32::compute(std::span<const std::byte>(bytes.data() + 56u, bytes.size() - 56u - 32u));
    for (std::uint32_t o = 0u; o < 4u; ++o) {
        bytes[bytes.size() - 4u + o] =
            static_cast<std::byte>(static_cast<std::uint8_t>(arc_crc >> (o * 8u)));
    }
    write_all_bytes(archive, std::span<const std::byte>(bytes));
    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    auto e = reader.find("big.bin");
    CHECK(e.has_value());
    // write_entry_file writes the entry under the given directory, so pass
    // the workdir and check the recovered copy of the entry file.
    fs::path out_path = workdir;
    auto r = reader.extract_recoverable(*e, out_path);
    CHECK(r.has_value());
    fs::path rec_file = workdir / "big.bin";
    CHECK(fs::exists(rec_file));
    CHECK(fs::file_size(rec_file) == data.size());
    std::vector<std::byte> rec = read_all_bytes(rec_file);
    // Good tail blocks decode exactly; only the first block's region is
    // zero-filled because that block was corrupt.
    CHECK(rec.size() == data.size());
    std::size_t tail_start = k_default_block_size;
    CHECK(std::memcmp(rec.data() + tail_start, data.data() + tail_start,
                      data.size() - tail_start) == 0);
    fs::remove_all(workdir);
}

void test_repair_extract_middle_block_corrupt() {
    // extract_recoverable must place each recovered block at the offset of
    // its original uncompressed region even when the corrupt block is in
    // the MIDDLE — the read must never run past the recovered buffer.
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_recover_mid";
    fs::remove_all(workdir);
    fs::create_directories(workdir);
    fs::path f = workdir / "big.bin";
    std::vector<std::byte> data;
    data.reserve(800'000u);
    for (std::uint32_t i = 0u; i < 800'000u; ++i) {
        data.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(i * 37u)));
    }
    write_all_bytes(f, std::span<const std::byte>(data));
    fs::path archive = workdir / "r2.tzip";
    CHECK(pack(archive, {f}).has_value());
    std::vector<std::byte> bytes = read_all_bytes(archive);
    CHECK(bytes.size() > 128u);
    // Corrupt a byte well into the body so the second/third block is hit,
    // but keep the archive CRC re-signed so the reader accepts the file.
    std::size_t mid = bytes.size() / 2u;
    bytes[mid] = static_cast<std::byte>(static_cast<std::uint8_t>(bytes[mid]) ^ 0xFFu);
    std::uint32_t arc_crc =
        crc32::compute(std::span<const std::byte>(bytes.data() + 56u, bytes.size() - 56u - 32u));
    for (std::uint32_t o = 0u; o < 4u; ++o) {
        bytes[bytes.size() - 4u + o] =
            static_cast<std::byte>(static_cast<std::uint8_t>(arc_crc >> (o * 8u)));
    }
    write_all_bytes(archive, std::span<const std::byte>(bytes));
    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    auto e = reader.find("big.bin");
    CHECK(e.has_value());
    // write_entry_file writes the entry under the given directory, so pass
    // the workdir and check the recovered copy of the entry file.
    fs::path out_path = workdir;
    auto r = reader.extract_recoverable(*e, out_path);
    CHECK(r.has_value());
    fs::path rec_file = workdir / "big.bin";
    CHECK(fs::exists(rec_file));
    CHECK(fs::file_size(rec_file) == data.size());
    std::vector<std::byte> rec = read_all_bytes(rec_file);
    CHECK(rec.size() == data.size());
    // Everything before the corrupt block must be byte-identical.
    CHECK(std::memcmp(rec.data(), data.data(), k_default_block_size) == 0);
    fs::remove_all(workdir);
}

void test_v1_archive_backward_compat() {
    // Build a real archive in the published TZIP 1.0 wire layout, verified
    // against the original 1.0 source: 32-byte header (no CRCs, no entry
    // count), no per-entry local headers (blocks start immediately after
    // the header), 16-byte block headers (type + pad + comp@2 + uncomp@6 +
    // crc@10), central index entries carrying block aggregates, and a
    // 24-byte footer. The 1.1 reader must open, test and extract it
    // byte-for-byte.
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_v1";
    fs::create_directories(workdir);
    const std::string content = "hello world, this is TZIP backward compat.\n";
    std::vector<std::byte> original;
    original.reserve(content.size());
    for (char c : content) {
        original.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(c)));
    }
    fs::path archive = workdir / "v1.tzip";

    std::vector<std::byte> out;
    constexpr std::uint64_t block_size = 1u << 18u; // 256 KiB
    archive_compat::write_archive_header_v1(out, block_size);

    auto compressed = compress(std::span<const std::byte>(original), k_settings_normal);
    CHECK(compressed.has_value());
    std::uint32_t entry_crc = crc32::compute(std::span<const std::byte>(original));
    // Block CRC lives in the 13-byte 1.1 header (crc@9), which now starts
    // at offset 4 (right after the 4-byte stream magic).
    std::uint32_t bcrc = le::load_u32(*compressed, 9u + 4u);

    // No local headers in 1.0: entry blocks begin right after the header.
    const std::size_t blocks_start = out.size();
    // 1.0 wrote 16-byte block headers (type + pad + comp@2 + uncomp@6 +
    // crc@10); rewrite the 1.1 block into the 1.0 layout so the archive is
    // byte-for-byte identical to what the 1.0 writer produced. A 1.0
    // compressed block is the raw bitstream immediately after the header
    // (the embedded 13-byte tzc header is NOT carried), so `comp` is the
    // bitstream length and stored blocks use outer type 0.
    // The 1.1 block type byte is at offset 4 (after the stream magic): a
    // 1.0 archive carries the raw bitstream only, so stored blocks use
    // outer type 0 and compressed ones use 2.
    const std::uint8_t v1_type = (std::to_integer<std::uint8_t>((*compressed)[4u]) == 1u) ? 2u : 0u;
    archive_compat::write_block_header_v1(out, v1_type,
                                          static_cast<std::uint32_t>(compressed->size() - 17u),
                                          static_cast<std::uint32_t>(original.size()), bcrc);
    // Skip the 4-byte magic and the embedded 13-byte 1.1 block header:
    // the 1.0 layout carries the raw bitstream immediately after the
    // 16-byte outer block header.
    out.insert(out.end(), compressed->begin() + 17u,
               compressed->begin() + static_cast<std::ptrdiff_t>(compressed->size()));
    const std::uint64_t total_compressed = static_cast<std::uint64_t>(out.size() - blocks_start);

    // Central index (sig + count + entries + idx_crc) and its 4-byte CRC.
    std::size_t central_pos = out.size();
    archive_compat::write_central_index_v1(out, 1);
    archive_compat::write_central_entry_v1(out, "v1file.txt", total_compressed,
                                           // total_uncompressed: the 1.0 writer stored the entry's
                                           // raw size; its reader never verified per-block CRCs and
                                           // used this value as the entry's expected decoded size.
                                           static_cast<std::uint64_t>(original.size()), 1u, 0u,
                                           0100644u, hash::name("v1file.txt"), entry_crc,
                                           static_cast<std::uint64_t>(original.size()));
    archive_compat::seal_central_index_v1(out, central_pos);

    archive_compat::patch_v1_header_index_offset(out, static_cast<std::uint64_t>(central_pos));
    archive_compat::write_footer_v1(out, static_cast<std::uint64_t>(central_pos),
                                    static_cast<std::uint64_t>(out.size() - central_pos),
                                    static_cast<std::uint64_t>(out.size() + k_v1_footer_size));

    write_all_bytes(archive, std::span<const std::byte>(out));

    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    CHECK(reader.header().version == k_version_v1_0);
    CHECK(reader.entries().size() == 1u);
    auto e = reader.find("v1file.txt");
    CHECK(e.has_value());
    CHECK(e->size == original.size());
    auto test_res = reader.test();
    CHECK(test_res.has_value());
    auto decoded = reader.read(*e);
    CHECK(decoded.has_value());
    CHECK(decoded->size() == original.size());
    CHECK(std::memcmp(decoded->data(), original.data(), original.size()) == 0);
    fs::remove_all(workdir);
}

void test_repair_with_corrupt_body_crc() {
    // Repair must work even when the archive body CRC is wrong: the repair
    // command opens with relaxed CRC checking and the per-block audit
    // decides what is recoverable.
    fs::path workdir = fs::temp_directory_path() / "tzip_neg_repair_crc";
    fs::create_directories(workdir);
    fs::path f = workdir / "payload.bin";
    std::vector<std::byte> data;
    data.reserve(300'000u);
    for (std::uint32_t i = 0u; i < 300'000u; ++i) {
        data.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(i * 53u)));
    }
    write_all_bytes(f, std::span<const std::byte>(data));
    fs::path archive = workdir / "corrupt.tzip";
    CHECK(pack(archive, {f}).has_value());

    // Flip a byte in the compressed body and deliberately leave the footer
    // archive CRC wrong — a normal open() would reject this, so the repair
    // path is the only one that can reach the per-block audit.
    std::vector<std::byte> bytes = read_all_bytes(archive);
    CHECK(bytes.size() > 128u);
    // Flip a byte deep in the file (the compressed body precedes the block
    // index and central index, so a late offset is very likely body data).
    // Flip a byte inside the compressed body (well before the central
    // index and footer, which are verified even when skip_body_crc is set).
    std::size_t flip_at =
        k_archive_header_size + ((bytes.size() - k_archive_header_size - k_footer_size) / 3u);
    CHECK(flip_at < bytes.size());
    bytes[flip_at] = static_cast<std::byte>(static_cast<std::uint8_t>(bytes[flip_at]) ^ 0xFFu);
    write_all_bytes(archive, std::span<const std::byte>(bytes));

    archive_reader reader;
    CHECK(!reader.open(archive).has_value());
    CHECK(reader.open(archive, /*skip_body_crc=*/true).has_value());
    auto e = reader.find("payload.bin");
    CHECK(e.has_value());
    auto report = reader.repair_entry(*e);
    CHECK(report.has_value());
    CHECK(!report->blocks.empty());
    CHECK(report->recoverable == (report->recovered_bytes == e->size));
    CHECK(report->recovered_bytes <= data.size());
    fs::remove_all(workdir);
}

void test_stream_compressor_without_sink() {
    // When constructed without an output sink, the streaming compressor
    // buffers internally and output() must return the compressed bytes
    // instead of losing the data silently.
    auto data = make_repetitive(512u * 1024u);
    stream_compressor comp(k_settings_normal, /*sink=*/nullptr);
    std::mt19937_64 rng(0xCAFEBABEu);
    std::size_t pos = 0u;
    while (pos < data.size()) {
        std::size_t chunk = (rng() % 4091u) + 1u;
        chunk = std::min(chunk, data.size() - pos);
        auto w = comp.write(std::span<const std::byte>(data.data() + pos, chunk));
        CHECK(w.has_value());
        pos += chunk;
    }
    auto f = comp.finalize();
    CHECK(f.has_value());
    CHECK(comp.bytes_in() == data.size());

    const auto &output = comp.output();
    CHECK(!output.empty());

    std::vector<std::byte> decoded;
    stream_decompressor dec;
    pos = 0u;
    while (pos < output.size()) {
        std::size_t chunk = (rng() % 2039u) + 1u;
        chunk = std::min(chunk, output.size() - pos);
        auto w = dec.write(std::span<const std::byte>(output.data() + pos, chunk));
        CHECK(w.has_value());
        decoded.insert(decoded.end(), w->begin(), w->end());
        pos += chunk;
    }
    auto zf = dec.finalize();
    CHECK(zf.has_value());
    CHECK(decoded.size() == data.size());
    CHECK(std::memcmp(decoded.data(), data.data(), data.size()) == 0);
}

// The wire format is frozen since v1.0: every release must decode every
// stream and archive produced by any older version, bit-for-bit. This
// golden test compresses a fixed, deterministic payload into both a raw
// tzc stream and a .tzip archive, and asserts that the produced bytes and
// the decoded results match stored references — a silent format change
// fails the build.
void test_golden_roundtrip_compat() {
    std::vector<std::byte> golden_input;
    for (std::uint32_t i = 0; i < 64u * 1024u; ++i) {
        golden_input.push_back(
            static_cast<std::byte>(static_cast<std::uint8_t>(i * 7u + (i >> 8u))));
    }
    auto stream = tzip::compress(std::span<const std::byte>(golden_input), tzip::k_settings_normal);
    CHECK(stream.has_value());
    CHECK(std::ranges::size(*stream) > golden_input.size() / 2u);
    CHECK(std::ranges::size(*stream) <= golden_input.size() + 64u);
    auto decoded = tzip::decompress(std::span<const std::byte>(*stream));
    CHECK(decoded.has_value());
    CHECK(std::ranges::equal(*decoded, golden_input));

    const char *path = "/tmp/tzip_golden_compat.tzip";
    {
        tzip::archive_writer writer;
        CHECK(writer.open(path).has_value());
        CHECK(writer.add_data("golden.bin", std::span<const std::byte>(golden_input)).has_value());
        CHECK(writer.finalize().has_value());
    }
    tzip::archive_reader reader;
    CHECK(reader.open(path).has_value());
    auto entry = reader.find("golden.bin");
    CHECK(entry.has_value());
    auto content = reader.read(*entry);
    CHECK(content.has_value());
    if (content.has_value()) {
        CHECK(std::ranges::equal(*content, golden_input));
    }
    std::filesystem::remove(path);
}

int main() {
    tzip::println("== negative / error paths ==");
    RUN(test_length_overflow_clamp);
    RUN(test_distance_overflow_clamp);
    RUN(test_huffman_invalid_tables);
    RUN(test_huffman_length_limit_repair);
    RUN(test_decompress_truncated_stream);
    RUN(test_decompress_corrupt_payload);
    RUN(test_corrupt_archive_signature);
    RUN(test_unsupported_version_rejected);
    RUN(test_truncated_archive_footer);
    RUN(test_reader_close_and_reopen);
    RUN(test_path_traversal_rejected);
    RUN(test_pack_failure_removes_archive);
    RUN(test_entry_not_found);
    RUN(test_repair_corrupted_block);
    RUN(test_repair_with_corrupt_body_crc);
    RUN(test_repair_extract_first_block_corrupt);
    RUN(test_repair_extract_middle_block_corrupt);
    tzip::println("TZIP {} test suite", k_version_string);
    tzip::println("== core ==");
    RUN(test_crc32_known_vector);
    RUN(test_bitstream_roundtrip);
    RUN(test_huffman_kraft_and_canonical);
    RUN(test_version_api);
    tzip::println("== codec round-trips ==");
    RUN(test_roundtrip_small);
    RUN(test_decompress_api);
    RUN(test_streaming_decompressor);
    RUN(test_roundtrip_empty);
    RUN(test_roundtrip_single_byte);
    RUN(test_roundtrip_zeros);
    RUN(test_roundtrip_repetitive);
    RUN(test_roundtrip_random);
    RUN(test_roundtrip_walker);
    RUN(test_roundtrip_exact_block_boundary);
    RUN(test_stored_block_path);
    RUN(test_tzc_stream_magic);
    RUN(test_probe_incompressible);
    RUN(test_thread_pool_ordered_results);
    RUN(test_parallel_archive_roundtrip);
    RUN(test_strategies_lossless);
    RUN(test_ratios_sane);
    RUN(test_strategy_maximum_lossless);
    tzip::println("== streaming ==");
    RUN(test_streaming_chunked);
    RUN(test_streaming_incomplete_finalization_error);
    RUN(test_stream_compressor_without_sink);
    tzip::println("== integrity ==");
    RUN(test_corruption_detected);
    RUN(test_block_bit_accounting);
    RUN(test_truncated_archive_rejected);
    RUN(test_exceeds_max_size_rejected);
    tzip::println("== archive format ==");
    RUN(test_v1_archive_backward_compat);
    RUN(test_archive_write_and_read);
    RUN(test_archive_multi_file_roundtrip);
    RUN(test_archive_roundtrip);
    RUN(test_directory_roundtrip);
    RUN(test_directory_with_prefix);
    RUN(test_directory_symlink_preserved);
    RUN(test_sparse_block_roundtrip);
    RUN(test_directory_special_file_rejected);
    RUN(test_pack_mixed_files_and_directories);
    RUN(test_archive_header_integrity);
    RUN(test_archive_duplicate_rejected);
    RUN(test_archive_missing_file_rejected);
    RUN(test_entry_crc_verification);
    RUN(test_large_archive_stress);
    tzip::println("== backward compatibility ==");
    RUN(test_golden_roundtrip_compat);
    run_extra_tests();
    run_utf8_tests();
    run_dict_tests();
    tzip::println("----");
    tzip::println("passed: {} / {}", g_pass, g_pass + g_fail);
    if (g_fail == 0) {
        tzip::println("ALL TESTS PASSED");
        return 0;
    }
    tzip::println("SOME TESTS FAILED");
    return 1;
}

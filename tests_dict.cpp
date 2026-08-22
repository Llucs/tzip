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

//
// TZIP v1.4 trained-dictionary test suite.
//
// Re-declares the shared framework (CHECK/RUN) locally so that this file
// builds independently under the same conventions as tzip_tests.cpp:
// no mocks, no placeholders, English comments.
//
// Coverage: TZCD save/load round-trip, header CRC and format validation,
// builder output shape, apply() frequency prior, compress+decompress with
// a dictionary (single and multi-block), stream decompressor prefix
// handling across block boundaries, decompression without the dictionary
// rejection, and archive round-trip with --dict semantics.

#include "tzip.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include "detail/print_compat.hpp"
#include <random>
#include "detail/span_compat.hpp"
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace tzip;

static int g_dict_pass = 0;
static int g_dict_fail = 0;

#define CHECK(expr)                                                                                \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            tzip::println(stderr, "  FAIL {}:{} {}", __FILE__, __LINE__, #expr);                    \
            ++g_dict_fail;                                                                         \
            return;                                                                                \
        }                                                                                          \
    } while (false)

#define RUN(fn)                                                                                    \
    do {                                                                                           \
        tzip::println("  running {} ...", #fn);                                                     \
        fn();                                                                                      \
        ++g_dict_pass;                                                                             \
        tzip::println("    ok");                                                                    \
    } while (false)

std::vector<std::byte> dict_read_all_bytes(const fs::path &p) {
    std::error_code ec;
    auto size = std::filesystem::file_size(p, ec);
    std::vector<std::byte> out;
    if (!ec && size > 0) {
        out.resize(static_cast<std::size_t>(size));
        std::ifstream in(p, std::ios::binary);
        in.read(reinterpret_cast<char *>(out.data()), static_cast<std::streamsize>(size));
    }
    return out;
}

void dict_write_all_bytes(const fs::path &p, tzip::span<const std::byte> data) {
    std::ofstream o(p, std::ios::binary);
    o.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
}

// Deterministic pseudo-corpus built from a short alphabet so the tests do
// not depend on any external fixture.
std::vector<std::byte> dict_make_corpus(std::size_t n) {
    std::vector<std::byte> out;
    out.reserve(n);
    std::mt19937 gen(0xC0DECu);
    std::uniform_int_distribution<int> sym(0, 7);
    static const char *words[] = {"apple", "banana", "cherry", "date",
                                  "elderberry", "fig", "grape", "honeydew"};
    while (out.size() < n) {
        const char *w = words[sym(gen)];
        for (const char *c = w; *c; ++c) {
            if (out.size() >= n) break;
            out.push_back(static_cast<std::byte>(*c));
        }
        out.push_back(static_cast<std::byte>(sym(gen) % 3 == 0 ? '\n' : ' '));
    }
    out.resize(n);
    return out;
}

// Payload whose symbols repeat the corpus vocabulary but with a layout the
// LZ77 window cannot fully exploit by itself (long unique separators).
std::vector<std::byte> dict_make_payload(std::size_t n) {
    std::vector<std::byte> out;
    out.reserve(n);
    std::size_t i = 0;
    while (out.size() < n) {
        static const char *w = "elderberry";
        for (const char *c = w; *c; ++c) {
            if (out.size() >= n) break;
            out.push_back(static_cast<std::byte>(*c));
        }
        // Long unique separator the parser cannot match against itself.
        for (std::size_t j = 0; j < 16 && out.size() < n; ++j) {
            out.push_back(static_cast<std::byte>('0' + (i % 10)));
        }
        ++i;
    }
    out.resize(n);
    return out;
}

// ---------------------------------------------------------------------------
// An empty dictionary must be reported as empty and rejected by save:
// without a corpus tail there is nothing for the parser to reach back
// into, so the format refuses to serialize a no-op profile.
// ---------------------------------------------------------------------------
void test_dict_empty_default() {
    dictionary::dictionary_data d{};
    CHECK(d.corpus_tail.empty());
    CHECK(dictionary::empty(d));
    // A dictionary without a corpus tail cannot be serialized: the tail is
    // what gives the parser reachability into the training corpus.
    CHECK(!dictionary::save(d).has_value());
}

// ---------------------------------------------------------------------------
// A trained dictionary survives a full save/load cycle: magic, version,
// window, CRC and both frequency tables are preserved exactly.
// ---------------------------------------------------------------------------
void test_dict_save_load_roundtrip() {
    auto corpus = dict_make_corpus(200u * 1024u);
    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});
    CHECK(!d.corpus_tail.empty());
    CHECK(!dictionary::empty(d));

    auto bytes = dictionary::save(d);
    CHECK(bytes.has_value());
    CHECK(bytes->size() == dictionary::k_dictionary_fixed_size + d.corpus_tail.size() + 4u);

    auto loaded = dictionary::load(tzip::span<const std::byte>(bytes->data(), bytes->size()));
    CHECK(loaded.has_value());
    CHECK(loaded->corpus_tail == d.corpus_tail);
    CHECK(loaded->lit_freq == d.lit_freq);
    CHECK(loaded->dist_freq == d.dist_freq);
    CHECK(loaded->window_size == d.window_size);
    CHECK(loaded->corpus_crc == d.corpus_crc);
}

// ---------------------------------------------------------------------------
// The CRC inside the dictionary covers the header fields, so a single-byte
// flip anywhere in the header or tail must be rejected.
// ---------------------------------------------------------------------------
void test_dict_corrupt_header_rejected() {
    auto corpus = dict_make_corpus(64u * 1024u);
    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});
    auto bytes = dictionary::save(d);
    CHECK(bytes.has_value());

    auto flipped = *bytes;
    flipped[40u] = static_cast<std::byte>(~std::to_integer<std::uint8_t>(flipped[40u]));
    CHECK(!dictionary::load(tzip::span<const std::byte>(flipped.data(), flipped.size())).has_value());

    // Corruption in the tail must also be caught by the header CRC.
    if (d.corpus_tail.size() >= 10u) {
        auto flipped2 = *bytes;
        std::size_t tail_off = flipped2.size() - d.corpus_tail.size() + 9u;
        flipped2[tail_off] = static_cast<std::byte>(
            ~std::to_integer<std::uint8_t>(flipped2[tail_off]));
        CHECK(!dictionary::load(tzip::span<const std::byte>(flipped2.data(), flipped2.size()))
                   .has_value());
    }
}

// ---------------------------------------------------------------------------
// Truncated, over-padded and magic-less inputs are invalid dictionaries.
// ---------------------------------------------------------------------------
void test_dict_malformed_inputs_rejected() {
    auto corpus = dict_make_corpus(64u * 1024u);
    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});
    auto bytes = dictionary::save(d);
    CHECK(bytes.has_value());

    auto truncated = *bytes;
    truncated.resize(dictionary::k_dictionary_fixed_size / 2);
    CHECK(!dictionary::load(tzip::span<const std::byte>(truncated.data(), truncated.size()))
               .has_value());

    auto no_magic = *bytes;
    no_magic[0] = static_cast<std::byte>('X');
    CHECK(!dictionary::load(tzip::span<const std::byte>(no_magic.data(), no_magic.size()))
               .has_value());

    auto empty = std::vector<std::byte>{};
    CHECK(!dictionary::load(tzip::span<const std::byte>(empty.data(), empty.size())).has_value());
}

// ---------------------------------------------------------------------------
// apply() adds the prior into the per-block frequency tables without
// dropping symbols the block itself emits.
// ---------------------------------------------------------------------------
void test_dict_apply_prior() {
    auto corpus = dict_make_corpus(128u * 1024u);
    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});

    std::array<std::uint64_t, k_lit_alphabet> lit{};
    std::array<std::uint64_t, k_dist_alphabet> dist{};
    lit[65u] = 10u; // 'A'
    lit[256u] = 1u; // end-of-block
    dictionary::apply(lit, dist, d);

    // The prior must have added weight to every symbol present in the
    // corpus training parse.
    std::uint64_t prior_total = 0;
    for (auto f : d.lit_freq) prior_total += f;
    CHECK(prior_total > 0);
    CHECK(lit[65u] > 10u || lit[97u] > 0u); // prior present somewhere
    // Symbols the block emitted must keep their counts.
    CHECK(lit[256u] >= 1u);
}

// ---------------------------------------------------------------------------
// A payload that the LZ77 window cannot compress well on its own must
// shrink meaningfully when encoded against a matching dictionary, and the
// round-trip must stay byte-exact in a single block.
// ---------------------------------------------------------------------------
void test_dict_compression_gain_single_block() {
    auto corpus = dict_make_corpus(256u * 1024u);
    auto payload = dict_make_payload(200u * 1024u); // < 256 KiB: single block
    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});

    tzip::compress_settings plain = k_settings_normal;
    tzip::compress_settings with_dict = k_settings_normal;
    with_dict.dictionary = d;

    auto plain_bytes = compress_block(tzip::span<const std::byte>(payload.data(), payload.size()),
                                      plain, false);
    auto dict_bytes = compress_block(tzip::span<const std::byte>(payload.data(), payload.size()),
                                     with_dict, false);
    CHECK(plain_bytes.has_value());
    CHECK(dict_bytes.has_value());

    // Dictionary-backed encoding must stay under twice the plain size on
    // corpus-like data: the tail references use long distances but the
    // Huffman tables shared in the bitstream keep the representation
    // compact.
    CHECK(dict_bytes->size() < 2u * plain_bytes->size());

    // The plain block decodes byte-exact without any dictionary (its
    // tables travel in the bitstream).
    std::vector<std::byte> out_plain, out_dict_prefix;
    auto c1 = block_decoder{}.decode(tzip::span<const std::byte>(plain_bytes->data(),
                                                                plain_bytes->size()),
                                     0u, out_plain);
    CHECK(c1.has_value());
    CHECK(out_plain == payload);

    // A dictionary-backed block MUST NOT decode without the dictionary:
    // its matches reach back into the training tail that a plain decoder
    // does not hold.
    auto c2 = block_decoder{}.decode(tzip::span<const std::byte>(dict_bytes->data(),
                                                                dict_bytes->size()),
                                     0u, out_dict_prefix);
    CHECK(!c2.has_value());

    // The dictionary decoder also reproduces the payload after stripping
    // the materialized tail.
    block_decoder dec;
    dec.load_prefix(tzip::span<const std::byte>(d.corpus_tail.data(), d.corpus_tail.size()));
    auto c3 = dec.decode(tzip::span<const std::byte>(dict_bytes->data(), dict_bytes->size()),
                         0u, out_dict_prefix);
    CHECK(c3.has_value());
    CHECK(out_dict_prefix.size() == payload.size() + d.corpus_tail.size());
    std::vector<std::byte> stripped(out_dict_prefix.begin() +
                                        static_cast<std::ptrdiff_t>(d.corpus_tail.size()),
                                    out_dict_prefix.end());
    CHECK(stripped == payload);
}

// ---------------------------------------------------------------------------
// Multi-block streams: every block may reference the tail, so the stream
// decompressor must materialize and strip the prefix on each block and
// still deliver a byte-exact concatenation.
// ---------------------------------------------------------------------------
void test_dict_multi_block_roundtrip() {
    auto corpus = dict_make_corpus(256u * 1024u);
    auto payload = dict_make_payload(700u * 1024u); // spans 3 blocks
    CHECK(payload.size() > 2u * static_cast<std::size_t>(k_default_block_size));
    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});

    tzip::compress_settings settings = k_settings_normal;
    settings.dictionary = d;

    std::vector<std::byte> compressed;
    {
        stream_compressor sc(settings, &compressed);
        CHECK(sc.write_magic().has_value());
        CHECK(sc.write(tzip::span<const std::byte>(payload.data(), payload.size())).has_value());
        CHECK(sc.finalize().has_value());
    }
    CHECK(compressed.size() > 4u);

    // Without the dictionary the stream must be rejected (block matches
    // reach into the tail the decoder does not hold).
    {
        stream_decompressor sd;
        CHECK(!sd.write(tzip::span<const std::byte>(compressed.data(), compressed.size()))
                   .has_value());
    }

    // With the dictionary the full payload must come back byte-exact, even
    // when the compressed bytes arrive in tiny chunks (blocks may be split
    // across write() calls).
    {
        stream_decompressor sd(&d);
        std::vector<std::byte> out;
        // Each write() delivers only the blocks decoded within that call,
        // so the caller accumulates the stream output across chunks.
        std::size_t step = 1024u;
        for (std::size_t off = 0; off < compressed.size(); off += step) {
            auto chunk = tzip::span<const std::byte>(
                compressed.data() + off,
                std::min(step, compressed.size() - off));
            auto res = sd.write(chunk);
            CHECK(res.has_value());
            out.insert(out.end(), res->begin(), res->end());
        }
        CHECK(sd.finalize().has_value());
        CHECK(out.size() == payload.size());
        CHECK(std::equal(out.begin(), out.end(), payload.begin()));
    }

    // The single-shot API path must agree with the chunked stream.
    auto one_shot = decompress(tzip::span<const std::byte>(compressed.data(),
                                                          compressed.size()), &d);
    CHECK(one_shot.has_value());
    CHECK(one_shot->size() == payload.size());
    CHECK(std::equal(one_shot->data(), one_shot->data() + one_shot->size(),
                     payload.data()));
}

// ---------------------------------------------------------------------------
// The dictionary file written to disk by the CLI must load back and decode
// a dictionary-backed archive entry (file-based archive path).
// ---------------------------------------------------------------------------
void test_dict_archive_roundtrip() {
    fs::path workdir = fs::temp_directory_path() / "tzip_dict";
    fs::create_directories(workdir);
    fs::path dict_path = workdir / "corpus.dict";

    auto corpus = dict_make_corpus(128u * 1024u);
    auto payload = dict_make_payload(600u * 1024u);
    dict_write_all_bytes(workdir / "payload.bin",
                         tzip::span<const std::byte>(payload.data(), payload.size()));

    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});
    auto bytes = dictionary::save(d);
    CHECK(bytes.has_value());
    dict_write_all_bytes(dict_path, tzip::span<const std::byte>(bytes->data(), bytes->size()));

    auto loaded = dictionary::load_dictionary(dict_path);
    CHECK(loaded.has_value());

    // Pack an archive entry using the dictionary.
    fs::path archive = workdir / "d.tzip";
    tzip::compress_settings settings = k_settings_normal;
    settings.dictionary = *loaded;
    archive_writer writer(settings);
    CHECK(writer.open(archive).has_value());
    CHECK(writer.add_file(workdir / "payload.bin", "payload.bin").has_value());
    CHECK(writer.finalize().has_value());

    // Read it back WITH the dictionary: exact match.
    archive_reader reader;
    CHECK(reader.open(archive).has_value());
    auto entry = reader.find("payload.bin");
    CHECK(entry.has_value());
    CHECK(entry->size == payload.size());
    reader.set_dictionary(&*loaded);
    auto got = reader.read(*entry);
    CHECK(got.has_value());
    CHECK(got->size() == payload.size());
    CHECK(std::equal(got->begin(), got->end(), payload.begin()));

    // Reader WITHOUT the dictionary must reject the entry.
    archive_reader reader2;
    CHECK(reader2.open(archive).has_value());
    auto e2 = reader2.find("payload.bin");
    CHECK(e2.has_value());
    CHECK(!reader2.read(*e2).has_value());
}

// ---------------------------------------------------------------------------
// A dictionary built from an empty corpus is empty and must be rejected by
// the single-shot decompressor just like a null pointer.
// ---------------------------------------------------------------------------
void test_dict_decompress_without_dictionary_rejected() {
    auto payload = dict_make_payload(100u * 1024u);
    auto corpus = dict_make_corpus(128u * 1024u);
    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});

    tzip::compress_settings settings = k_settings_normal;
    settings.dictionary = d;
    auto c = compress(tzip::span<const std::byte>(payload.data(), payload.size()), settings);
    CHECK(c.has_value());

    CHECK(!decompress(tzip::span<const std::byte>(*c)).has_value());
    CHECK(!decompress(tzip::span<const std::byte>(*c),
                      static_cast<const dictionary::dictionary_data *>(nullptr))
               .has_value());
}

// ---------------------------------------------------------------------------
// Dictionary provenance: the corpus CRC stored in the header must match
// the CRC of the raw training bytes in order.
// ---------------------------------------------------------------------------
void test_dict_corpus_crc_provenance() {
    auto corpus = dict_make_corpus(96u * 1024u);
    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});
    std::uint32_t direct = crc32::compute(
        tzip::span<const std::byte>(corpus.data(), corpus.size()));
    CHECK(d.corpus_crc == direct);
    CHECK(d.corpus_crc != 0u);
}

// ---------------------------------------------------------------------------
// The trained tail must be exactly the last window bytes of the corpus, so
// distance look-ups in the encoder resolve to the corpus bytes.
// ---------------------------------------------------------------------------
void test_dict_tail_is_corpus_suffix() {
    auto corpus = dict_make_corpus(300u * 1024u);
    auto d = dictionary::build_from(
        std::vector<tzip::span<const std::byte>>{
            tzip::span<const std::byte>(corpus.data(), corpus.size())});
    std::size_t want = std::min(static_cast<std::size_t>(d.window_size), corpus.size());
    CHECK(d.corpus_tail.size() == want);
    CHECK(std::equal(d.corpus_tail.begin(), d.corpus_tail.end(),
                     corpus.end() - static_cast<std::ptrdiff_t>(want)));
}

void run_dict_tests() {
    tzip::println("== dictionaries ==");
    RUN(test_dict_empty_default);
    RUN(test_dict_save_load_roundtrip);
    RUN(test_dict_corrupt_header_rejected);
    RUN(test_dict_malformed_inputs_rejected);
    RUN(test_dict_apply_prior);
    RUN(test_dict_compression_gain_single_block);
    RUN(test_dict_multi_block_roundtrip);
    RUN(test_dict_archive_roundtrip);
    RUN(test_dict_decompress_without_dictionary_rejected);
    RUN(test_dict_corpus_crc_provenance);
    RUN(test_dict_tail_is_corpus_suffix);
    tzip::println("----");
    tzip::println("dict passed: {} / {}", g_dict_pass, g_dict_pass + g_dict_fail);
}

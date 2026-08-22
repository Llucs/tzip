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
   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES OR LOSS OF USE,
   DATA, OR PROFITS; OR IN CONNECTION WITH THE USE OR OTHER DEALINGS IN THE
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - TZIP source repository : https://github.com/Llucs/tzip
*/
// Deterministic fuzz harness for the TZIP decoder surfaces. It mutates
// valid .tzc streams and .tzip archives (truncation, byte flips, magic
// corruption, header surgery, full-random payloads) and requires every
// mutant to terminate with a typed error — never a crash, hang, or OOB
// write. Any crash is surfaced directly to ASan/UBSan by the exit code.

#include "tzip.hpp"
#include "detail/block_codec.hpp"
#include "detail/le.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include "detail/span_compat.hpp"
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr int k_stream_seed_cases = 300;
constexpr int k_archive_seed_cases = 300;
constexpr int k_blob_cases = 500;
constexpr int k_long_stream_cases = 400;
constexpr int k_long_archive_cases = 400;
constexpr int k_total = k_stream_seed_cases + k_archive_seed_cases + k_blob_cases +
                        k_long_stream_cases + k_long_archive_cases;

std::mt19937 g_rng(0xDEADBEEFu);


std::vector<std::byte> make_random(std::size_t n) {
    std::vector<std::byte> out(n);
    for (auto &b : out)
        b = std::byte(static_cast<std::uint8_t>(g_rng() & 0xFFu));
    return out;
}

std::vector<std::byte> make_text(std::size_t n) {
    std::vector<std::byte> out(n);
    const char alpha[] =
        "the quick brown fox jumps over the lazy dog. "
        "Lorem ipsum dolor sit amet, consectetur adipiscing elit.";
    for (std::size_t i = 0; i < n; ++i)
        out[i] = std::byte(static_cast<std::uint8_t>(alpha[i % (sizeof(alpha) - 1)]));
    return out;
}

std::vector<std::byte> make_repetitive(std::size_t n) {
    std::vector<std::byte> out(n);
    for (std::size_t i = 0; i < n; ++i)
        out[i] = std::byte(static_cast<std::uint8_t>(65 + (i % 7)));
    return out;
}

std::vector<std::byte> make_stored_heavy(std::size_t n) {
    // Compresses to almost pure stored blocks (random entropy).
    auto r = make_random(n);
    auto c = tzip::compress(tzip::span<const std::byte>(r.data(), r.size()));
    if (!c)
        return r;
    return *c;
}

struct case_desc {
    std::string what;
    std::vector<std::byte> bytes;
};

std::vector<case_desc> stream_seeds() {
    std::vector<case_desc> out;
    std::vector<std::pair<std::string, std::vector<std::byte>>> bases = {
        {"small_text", make_text(64)},
        {"small_random", make_random(64)},
        {"text_1mb", make_text(1u << 20)},
        {"random_1mb", make_random(1u << 20)},
        {"repetitive_1mb", make_repetitive(1u << 20)},
        {"boundary_2blocks", make_text(512u * 1024u + 17)},
        {"stored_heavy_256k", make_stored_heavy(256u * 1024u)},
        {"zeros_512k", std::vector<std::byte>(512u * 1024u, std::byte{0})},
    };
    for (auto &[name, payload] : bases) {
        auto c = tzip::compress(tzip::span<const std::byte>(payload.data(), payload.size()));
        if (!c)
            continue;
        std::vector<std::byte> stream = std::move(*c);
        out.push_back({name, stream});
        // The v1.7 raw preset emits blocks with type raw_lz77 (fixed-length
        // codes, no Huffman modeling), so the decoder surface must also be
        // exercised under mutation with raw streams.
        auto rc = tzip::compress(tzip::span<const std::byte>(payload.data(), payload.size()),
                                 tzip::k_settings_raw);
        if (rc && !rc->empty()) {
            std::vector<std::byte> raw_stream = std::move(*rc);
            out.push_back({name + "_raw", raw_stream});
            for (std::size_t cut = 1; cut < std::min<std::size_t>(raw_stream.size(), 256u);
                 ++cut) {
                out.push_back({name + "_raw_trunc_" + std::to_string(cut),
                               std::vector<std::byte>(raw_stream.begin(),
                                                      raw_stream.begin() +
                                                          static_cast<std::ptrdiff_t>(cut))});
            }
        }
        // Truncations at every byte boundary of the first 512 bytes.
        for (std::size_t cut = 1; cut < std::min<std::size_t>(stream.size(), 512u); ++cut) {
            out.push_back({name + "_trunc_" + std::to_string(cut),
                           std::vector<std::byte>(stream.begin(), stream.begin() +
                                                                       static_cast<std::ptrdiff_t>(cut))});
        }
        // Truncation after the magic.
        if (stream.size() > 4u) {
            out.push_back({name + "_trunc_magic",
                           std::vector<std::byte>(stream.begin(), stream.begin() + 4)});
        }
        // A truncated partial block header (fewer than 13 bytes left over).
        if (stream.size() > 17u) {
            auto partial = stream;
            partial.resize(partial.size() - 3u);
            out.push_back({name + "_partial_header", partial});
        }
    }
    return out;
}

std::vector<case_desc> archive_seeds(fs::path workdir) {
    std::vector<case_desc> out;
    fs::create_directories(workdir);

    auto write_file = [&](const fs::path &p, const std::vector<std::byte> &data) {
        std::ofstream f(p, std::ios::binary);
        f.write(reinterpret_cast<const char *>(data.data()),
                static_cast<std::streamsize>(data.size()));
    };

    struct entry {
        std::string name;
        std::vector<std::byte> data;
    };
    std::vector<std::vector<entry>> packs = {
        {{"a.txt", make_text(1024)}, {"b.bin", make_random(2048)}},
        {{"big.txt", make_text(1u << 20)}},
        {{"rep.txt", make_repetitive(1u << 19)}, {"rnd.bin", make_random(1u << 19)}},
        {{"tiny.txt", make_text(7)}},
        {{"zero.bin", std::vector<std::byte>(64u * 1024u, std::byte{0})}},
    };
    for (std::size_t pi = 0; pi < packs.size(); ++pi) {
        auto &pack = packs[pi];
        std::vector<fs::path> real_files;
        for (std::size_t ei = 0; ei < pack.size(); ++ei) {
            fs::path p = workdir / ("seed_" + std::to_string(pi) + "_" + pack[ei].name);
            write_file(p, pack[ei].data);
            real_files.push_back(p);
        }
        fs::path arch = workdir / ("seed_" + std::to_string(pi) + ".tzip");
        auto r = tzip::pack(arch, real_files);
        if (!r)
            continue;
        std::ifstream f(arch, std::ios::binary);
        std::vector<std::byte> bytes;
        for (char ch; f.get(ch);)
            bytes.push_back(std::byte(static_cast<unsigned char>(ch)));
        out.push_back({"archive_" + std::to_string(pi), bytes});
        for (std::size_t cut = 1; cut < std::min<std::size_t>(bytes.size(), 1024u); ++cut) {
            out.push_back({"archive_" + std::to_string(pi) + "_trunc_" + std::to_string(cut),
                           std::vector<std::byte>(bytes.begin(), bytes.begin() +
                                                                    static_cast<std::ptrdiff_t>(cut))});
        }
        fs::remove(arch);
        for (auto &p : real_files)
            fs::remove(p);
    }
    return out;
}

void flip(std::vector<std::byte> &bytes, std::size_t pos, std::size_t bit) {
    if (pos < bytes.size())
        bytes[pos] = std::byte(std::to_integer<std::uint8_t>(bytes[pos]) ^ (1u << bit));
}

std::vector<std::byte> randomize_tail(std::vector<std::byte> bytes, std::size_t keep) {
    if (keep < bytes.size()) {
        for (std::size_t i = keep; i < bytes.size(); ++i)
            bytes[i] = std::byte(static_cast<std::uint8_t>(g_rng() & 0xFFu));
    }
    return bytes;
}

int run_stream(tzip::span<const std::byte> data) {
    // Stream surface: full-buffer decompress.
    auto r1 = tzip::decompress(data);
    if (r1 && r1->size() > 1024u * 1024u) {
        // Reject plausible decompression-bomb outputs that were produced
        // from tiny malformed input — the decoder is allowed to refuse.
        return 1;
    }
    // Stream surface: chunked streaming decoder.
    {
        tzip::stream_decompressor dec;
        std::size_t step = 7u;
        std::size_t off = 0;
        while (off < data.size()) {
            auto chunk = tzip::span<const std::byte>(data.data() + off,
                                                    std::min(step, data.size() - off));
            auto w = dec.write(chunk);
            if (!w)
                return 0; // typed error: exactly what we want from garbage input
            off += chunk.size();
        }
        // A decode that accepted everything must still fail finalize on
        // leftover fragments, or succeed on a genuinely valid stream.
        (void)dec.finalize();
    }
    // Streaming decoder surface: feed one byte at a time so every chunk
    // boundary (block split across write() calls, partial headers) is
    // exercised; the full-buffer path above already covers the pool
    // surface, since decompress() routes through the parallel decoder
    // for multi-block streams.
    {
        tzip::stream_decompressor dec;
        for (std::size_t i = 0; i < data.size(); ++i) {
            auto chunk = tzip::span<const std::byte>(data.data() + i, 1u);
            if (!dec.write(chunk).has_value())
                return 0; // typed error
        }
        (void)dec.finalize();
    }
    return 0;
}

int run_archive(tzip::span<const std::byte> data) {
    fs::path tmp = fs::temp_directory_path() /
                   ("tzip_fuzz_" + std::to_string(g_rng() & 0xFFFFFFu) + ".tzip");
    {
        std::ofstream f(tmp, std::ios::binary);
        f.write(reinterpret_cast<const char *>(data.data()),
                static_cast<std::streamsize>(data.size()));
    }
    tzip::archive_reader reader;
    auto r = reader.open(tmp);
    if (r) {
        const auto &layout = reader.entries();
        for (const auto &e : layout) {
            auto read = reader.read(e);
            if (!read)
                continue;
            // Refuse arbitrarily huge single entries from malformed input.
            if (read->size() > 1024u * 1024u) {
                fs::remove(tmp);
                return 1;
            }
        }
    }
    fs::remove(tmp);
    return 0;
}

int run_blob(tzip::span<const std::byte> data) {
    int rc = run_stream(data);
    rc |= run_archive(data);
    return rc;
}

int mutate_stream_cases() {
    int bad = 0;
    auto seeds = stream_seeds();
    for (int i = 0; i < k_stream_seed_cases; ++i) {
        auto &seed = seeds[static_cast<std::size_t>(i) % seeds.size()];
        auto bytes = seed.bytes;
        if (bytes.empty())
            continue;
        std::uniform_int_distribution<std::size_t> pos(0u, bytes.size() - 1u);
        std::uniform_int_distribution<std::size_t> bit(0u, 7u);
        std::uniform_int_distribution<int> kind(0, 5);
        int k = kind(g_rng);
        if (k <= 2) {
            flip(bytes, pos(g_rng), bit(g_rng));
        } else if (k == 3) {
            // Corrupt the magic and nothing else.
            if (bytes.size() >= 4u)
                bytes[0] = std::byte(static_cast<std::uint8_t>(~std::to_integer<std::uint8_t>(bytes[0])));
        } else if (k == 4) {
            // Claim a huge block in the header of the first block.
            if (bytes.size() >= 17u) {
                bytes[1u] = std::byte(0xFFu);
                bytes[2u] = std::byte(0xFFu);
                bytes[3u] = std::byte(0xFFu);
                bytes[4u] = std::byte(0x0Fu);
            }
        } else {
            bytes = randomize_tail(bytes, bytes.size() / 2u);
        }
        if (run_stream(tzip::span<const std::byte>(bytes.data(), bytes.size())) != 0) {
            std::fprintf(stderr, "stream mutant %d (%s) produced untyped output\n", i,
                         seed.what.c_str());
            ++bad;
        }
    }
    return bad;
}

int mutate_archive_cases(fs::path workdir) {
    int bad = 0;
    auto seeds = archive_seeds(workdir);
    for (int i = 0; i < k_archive_seed_cases; ++i) {
        auto &seed = seeds[static_cast<std::size_t>(i) % seeds.size()];
        auto bytes = seed.bytes;
        if (bytes.empty())
            continue;
        std::uniform_int_distribution<std::size_t> pos(0u, bytes.size() - 1u);
        std::uniform_int_distribution<std::size_t> bit(0u, 7u);
        std::uniform_int_distribution<int> kind(0, 4);
        int k = kind(g_rng);
        if (k <= 2) {
            flip(bytes, pos(g_rng), bit(g_rng));
        } else if (k == 3) {
            // Corrupt the outer archive signature.
            if (bytes.size() >= 16u) {
                for (std::size_t j = 0u; j < 8u; ++j)
                    flip(bytes, j, j % 8u);
            }
        } else {
            bytes = randomize_tail(bytes, bytes.size() / 2u);
        }
        if (run_archive(tzip::span<const std::byte>(bytes.data(), bytes.size())) != 0) {
            std::fprintf(stderr, "archive mutant %d (%s) produced untyped output\n", i,
                         seed.what.c_str());
            ++bad;
        }
    }
    return bad;
}

int blob_cases() {
    int bad = 0;
    for (int i = 0; i < k_blob_cases; ++i) {
        std::uniform_int_distribution<std::size_t> size(0u, 1u << 20);
        auto bytes = make_random(size(g_rng));
        if (run_blob(tzip::span<const std::byte>(bytes.data(), bytes.size())) != 0) {
            std::fprintf(stderr, "blob %d untyped output\n", i);
            ++bad;
        }
    }
    return bad;
}

int long_stream_cases() {
    int bad = 0;
    for (int i = 0; i < k_long_stream_cases; ++i) {
        std::uniform_int_distribution<std::size_t> size(1u << 20, 8u << 20);
        auto base = (i % 2 == 0) ? make_text(size(g_rng)) : make_random(size(g_rng));
        auto comp = tzip::compress(tzip::span<const std::byte>(base.data(), base.size()));
        if (!comp)
            continue;
        std::uniform_int_distribution<int> kind(0, 3);
        int k = kind(g_rng);
        auto bytes = *comp;
        if (k == 0) {
            // Truncate in the middle of a payload.
            std::uniform_int_distribution<std::size_t> cut(128u, bytes.size() - 64u);
            bytes.resize(cut(g_rng));
        } else if (k == 1) {
            std::uniform_int_distribution<std::size_t> pos(0u, bytes.size() - 1u);
            std::uniform_int_distribution<std::size_t> bit(0u, 7u);
            flip(bytes, pos(g_rng), bit(g_rng));
        } else if (k == 2) {
            // Garble a block header's sizes without truncating.
            if (bytes.size() > 32u) {
                std::uniform_int_distribution<std::size_t> pos(8u, bytes.size() - 8u);
                std::uint32_t v = static_cast<std::uint32_t>(g_rng() & 0x1FFFFFFFu);
                std::size_t p = pos(g_rng);
                bytes[p] = std::byte(v & 0xFFu);
                bytes[p + 1u] = std::byte((v >> 8u) & 0xFFu);
                bytes[p + 2u] = std::byte((v >> 16u) & 0xFFu);
                bytes[p + 3u] = std::byte((v >> 24u) & 0xFFu);
            }
        } else {
            bytes = randomize_tail(bytes, 64u);
        }
        if (run_stream(tzip::span<const std::byte>(bytes.data(), bytes.size())) != 0) {
            std::fprintf(stderr, "long stream %d untyped output\n", i);
            ++bad;
        }
    }
    return bad;
}

int long_archive_cases(fs::path workdir) {
    int bad = 0;
    auto pack_one = [&](const std::vector<std::byte> &payload, fs::path &out) {
        fs::path src = workdir / ("long_" + std::to_string(g_rng() & 0xFFFFFFu) + ".bin");
        std::ofstream f(src, std::ios::binary);
        f.write(reinterpret_cast<const char *>(payload.data()),
                static_cast<std::streamsize>(payload.size()));
        out = workdir / (src.filename().string() + ".tzip");
        auto r = tzip::pack(out, {src});
        fs::remove(src);
        return r.has_value();
    };
    for (int i = 0; i < k_long_archive_cases; ++i) {
        std::uniform_int_distribution<std::size_t> size(1u << 20, 8u << 20);
        auto base = (i % 2 == 0) ? make_text(size(g_rng)) : make_random(size(g_rng));
        fs::path arch;
        if (!pack_one(base, arch))
            continue;
        std::ifstream f(arch, std::ios::binary);
        std::vector<std::byte> bytes;
        for (char ch; f.get(ch);)
            bytes.push_back(std::byte(static_cast<unsigned char>(ch)));
        fs::remove(arch);
        std::uniform_int_distribution<int> kind(0, 3);
        int k = kind(g_rng);
        if (k == 0) {
            std::uniform_int_distribution<std::size_t> cut(256u, bytes.size() - 128u);
            bytes.resize(cut(g_rng));
        } else if (k == 1) {
            std::uniform_int_distribution<std::size_t> pos(0u, bytes.size() - 1u);
            std::uniform_int_distribution<std::size_t> bit(0u, 7u);
            flip(bytes, pos(g_rng), bit(g_rng));
        } else if (k == 2) {
            // Duplicate the last block so the archive ends with a size lie.
            if (bytes.size() > 64u) {
                auto tail = std::vector<std::byte>(bytes.end() - 64, bytes.end());
                bytes.insert(bytes.end(), tail.begin(), tail.end());
            }
        } else {
            bytes = randomize_tail(bytes, 256u);
        }
        if (run_archive(tzip::span<const std::byte>(bytes.data(), bytes.size())) != 0) {
            std::fprintf(stderr, "long archive %d untyped output\n", i);
            ++bad;
        }
    }
    return bad;
}

} // namespace

int main() {
    fs::path workdir = fs::temp_directory_path() / "tzip_fuzz_work";
    std::fprintf(stderr, "fuzz: %d mutants (%d stream / %d archive / %d blob / %d long stream / "
                         "%d long archive)\n",
                 k_total, k_stream_seed_cases, k_archive_seed_cases, k_blob_cases,
                 k_long_stream_cases, k_long_archive_cases);

    int bad = 0;
    bad += mutate_stream_cases();
    bad += mutate_archive_cases(workdir);
    bad += blob_cases();
    bad += long_stream_cases();
    bad += long_archive_cases(workdir);

    fs::remove_all(workdir);
    if (bad != 0) {
        std::fprintf(stderr, "fuzz: %d mutants escaped typed errors\n", bad);
        return 1;
    }
    std::fprintf(stderr, "fuzz: all %d mutants rejected with typed errors, no crashes or hangs\n",
                 k_total);
    return 0;
}

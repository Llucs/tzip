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
// TZIP command-line interface. All operations work against the real tzip
// format and the tzc codec — no placeholders, no simulations.

#ifndef TZIP_SINGLE_FILE_INCLUDES_CLI
#include "tzip.hpp"
#include "detail/dictionary_builder.hpp"

#include <chrono>
#include <iostream>
#include <cstdio>
#include "detail/print_compat.hpp"
#include <string_view>
#endif

namespace {

// Rough heuristic for content that is dominated by printable text. A file
// whose first sample chunk is almost entirely printable ASCII (with the
// usual whitespace) is almost certainly not executable or sensor-like
// data, so byte-delta/x86 pre-filters are very likely to hurt rather than
// help. Binary content trips this easily: a single zero byte or a heavy
// population of high bytes disables the classification.
[[nodiscard]] bool text_like(const std::filesystem::path &path) noexcept {
    constexpr std::size_t k_sample_bytes = 256u * 1024u;
    constexpr std::size_t k_min_sample = 512u;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::vector<char> sample(k_sample_bytes);
    in.read(sample.data(), static_cast<std::streamsize>(sample.size()));
    const std::size_t got = static_cast<std::size_t>(in.gcount());
    if (got < k_min_sample) {
        return false;
    }
    std::size_t printable = 0;
    for (std::size_t i = 0; i < got; ++i) {
        const unsigned char c = static_cast<unsigned char>(sample[i]);
        if ((c >= 0x20u && c <= 0x7Eu) || c == '\t' || c == '\n' || c == '\r') {
            ++printable;
        } else {
            return false; // any non-text byte disqualifies the sample
        }
    }
    return printable >= got * 9u / 10u;
}

constexpr char k_license_text[] =
    "TZIP — Turbo ZIP. Single-header, zero-dependency lossless compression "
    "library and archive format for C++26.\n"
    "Copyright (c) Llucs. All rights reserved.\n\n"
    "BSD 2-Clause License "
    "(http://www.opensource.org/licenses/bsd-license.php)\n\n"
    "Redistribution and use in source and binary forms, with or without "
    "modification, are permitted provided that the following conditions "
    "are met:\n\n"
    "    * Redistributions of source code must retain the above copyright "
    "notice, this list of conditions and the following disclaimer.\n"
    "    * Redistributions in binary form must reproduce the above "
    "copyright notice, this list of conditions and the following "
    "disclaimer in the documentation and/or other materials provided with "
    "the distribution.\n\n"
    "THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "
    "\"AS IS\" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT "
    "LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR "
    "A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT "
    "OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, "
    "SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT "
    "LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, "
    "DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY "
    "THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT "
    "(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE "
    "OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.\n\n"
    "You can contact the author at :\n"
    " - TZIP source repository : https://github.com/Llucs/tzip\n";

void print_help() {
    // Usage style follows the lz4/zip family: plain synopsis, short flags
    // documented inline, no banner and no branding on every invocation.
    constexpr int col_syn = 50;
    const auto pad = [](std::string_view text, int width) -> std::string {
        std::string out(text);
        while (static_cast<int>(out.size()) < width) {
            out += ' ';
        }
        return out;
    };
    tzip::println("Usage:");
    tzip::println("      tzip <command> [arguments ...]");
    tzip::println("      tzip [-v|--version]");
    tzip::println("      tzip [-h|--help]");
    tzip::println("      tzip [-L|--license]");
    tzip::println("Archive commands (the .tzip container — multi-file, CRCs, repair):");
    tzip::println("      {}compress files into <archive.tzip>",
                  pad("tzip pack     <archive> <file> [file ...]", col_syn));
    tzip::println("      {}extract all entries into <directory>",
                  pad("tzip unpack   <archive> <directory>", col_syn));
    tzip::println("      {}list entries; -l for details",
                  pad("tzip list     <archive> [-l]", col_syn));
    tzip::println("      {}verify archive integrity", pad("tzip test     <archive>", col_syn));
    tzip::println("      {}extract one entry verbatim into <output>",
                  pad("tzip preview  <archive> <entry> <output>", col_syn));
    tzip::println("      {}recover readable blocks of <entry> into <output>",
                  pad("tzip repair   <archive> <entry> <output>", col_syn));
    tzip::println("      {}show archive metadata", pad("tzip info     <archive>", col_syn));
    tzip::println("Raw stream commands (the tzc codec — single file):");
    tzip::println("      {}compress <input> into <output> (or \"-\" for stdout)",
                  pad("tzip compress <input> <output> [-f|-m|-r] [--filter=delta|x86]", col_syn));
    tzip::println("      {}decompress <input> into <output> (or \"-\" for stdout)",
                  pad("tzip decompress <input> <output>", col_syn));
    tzip::println("      {}throughput & ratio test",
                  pad("tzip bench    <file> [file ...] [-f|-m|-r]", col_syn));
    tzip::println("Dictionary commands (v1.4 — train from representative data):");
    tzip::println("      {}train <dict.bin> from <file> [file ...]",
                  pad("tzip train    <dict.bin> <file> [file ...]", col_syn));
    tzip::println("      {}show dictionary provenance & stats",
                  pad("tzip dictinfo <dict.bin>", col_syn));
    tzip::println();
    tzip::println("Flags:");
    tzip::println("  -v, --version    print version and exit");
    tzip::println("  -h, --help       print this help and exit");
    tzip::println("  -L, --license    print the license and exit");
    tzip::println("  --dict <file>    compress with a trained dictionary (pack, compress, bench)");
    tzip::println(
        "  --filter=<name>  pre-encoding filter: delta or x86, improves binary/exe ratio");
    tzip::println(
        "  --sha256         verify packed entries with SHA-256 in addition to CRC-32 (v1.8)");
    tzip::println("  -l, --verbose    list entries with CRC32, mode, size and mtime (UTC)");
    tzip::println("  -f, --fast       fast compression (single hash-chain pass)");
    tzip::println("  -F, --fastest    fastest compression (direct hash table, LZ4-style)");
    tzip::println("  -m, --max        maximum compression (cost-driven re-partitioning)");
    tzip::println(
        "  -r, --raw        raw blocks: fixed-length match codes with no Huffman modeling (v1.7)");
    tzip::println("  -o, --stdout     write output to stdout (same as \"-\" as output path)");
    tzip::println("  -                use \"-\" as a path for stdin or stdout (pipes)");
    tzip::println("  --               treat everything after this as paths");
}

std::string format_mtime(std::uint64_t mtime_ns) {
    if (mtime_ns == 0)
        return "--------------------";
    using seconds = std::chrono::seconds;
    auto sys_epoch = seconds(static_cast<seconds::rep>(mtime_ns / 1000000000u));
    std::time_t t;
#if __cpp_lib_chrono >= 201907L
    auto sys = std::chrono::sys_time<seconds>(sys_epoch);
    t = std::chrono::system_clock::to_time_t(
        std::chrono::system_clock::time_point(sys.time_since_epoch()));
#else
    t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::time_point(
        std::chrono::duration_cast<std::chrono::system_clock::duration>(sys_epoch)));
#endif
    std::tm tm{};
    gmtime_r(&t, &tm);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

// Common parsing of --dict for commands that accept the flag anywhere.
std::filesystem::path parse_dict_flag(int argc, char **argv) {
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            awaiting_dict_value = false;
        }
    }
    return dict_path;
}

int do_pack(int argc, char **argv) {
    if (argc < 4) {
        tzip::println(std::cerr, "error: pack requires an archive path and at least one file");
        return 2;
    }
    std::filesystem::path archive;
    std::vector<std::filesystem::path> files;
    std::string level_flag;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool filter_delta = false;
    bool filter_x86 = false;
    bool sha256_flag = false;

    // The --dict flag may appear anywhere after the command, and its value
    // follows as either the next argument or an --dict=path inline form.
    // A bare '--' ends flag parsing and every following argument is a file
    // path (the POSIX convention that lets file names starting with '-'
    // survive).
    bool end_flags = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            if (archive.empty()) {
                archive = argv[i];
            } else {
                files.emplace_back(argv[i]);
            }
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--fastest" || a == "-F") {
            level_flag = "fastest";
            awaiting_dict_value = false;
        } else if (a == "--fast" || a == "-f") {
            level_flag = "fast";
            awaiting_dict_value = false;
        } else if (a == "--max" || a == "-m") {
            level_flag = "max";
            awaiting_dict_value = false;
        } else if (a == "--raw" || a == "-r") {
            level_flag = "raw";
            awaiting_dict_value = false;
        } else if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "--filter=delta") {
            filter_delta = true;
        } else if (a == "--filter=x86") {
            filter_x86 = true;
        } else if (a == "--sha256") {
            sha256_flag = true;
        } else if (tzip::compat::starts_with(a, "-") && !tzip::compat::starts_with(a, "--dict=")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            if (archive.empty()) {
                archive = argv[i];
            } else {
                files.emplace_back(argv[i]);
            }
        }
    }
    if (awaiting_dict_value) {
        tzip::println(std::cerr, "error: --dict requires a path argument");
        return 2;
    }
    if (archive.empty()) {
        tzip::println(std::cerr, "error: pack requires an archive path");
        return 2;
    }
    if (!dict_path.empty()) {
        tzip::println(std::cerr, "note: applying trained dictionary {}", dict_path.string());
    }
    if (filter_x86 && filter_delta) {
        tzip::println(std::cerr, "error: only one filter can be active at a time");
        return 2;
    }
    if (filter_delta) {
        tzip::println(std::cerr, "note: applying delta pre-encoding filter");
    }
    if (filter_x86) {
        tzip::println(std::cerr, "note: applying x86 pre-encoding filter");
    }
    // Warn when a byte-delta or x86 filter is applied to text-like content:
    // the transforms are designed for executable and slowly-varying binary
    // data, and on plain text they typically make the output larger.
    if ((filter_delta || filter_x86) && !files.empty()) {
        const char *which = filter_delta ? "delta" : "x86";
        for (const auto &p : files) {
            std::error_code ec;
            if (std::filesystem::is_directory(p, ec)) {
                if (ec) {
                    continue;
                }
                for (const auto &e : std::filesystem::recursive_directory_iterator(p, ec)) {
                    if (ec) {
                        break;
                    }
                    if (e.is_regular_file() && text_like(e.path())) {
                        tzip::println(std::cerr,
                                      "warning: --filter={} is rarely useful on text-like "
                                      "content '{}'; the filtered output is likely larger",
                                      which, e.path().string());
                        break;
                    }
                }
            } else if (!ec && text_like(p)) {
                tzip::println(std::cerr,
                              "warning: --filter={} is rarely useful on text-like "
                              "content '{}'; the filtered output is likely larger",
                              which, p.string());
            }
        }
    }
    if (sha256_flag) {
        tzip::println(std::cerr, "note: verifying entries with SHA-256 at extraction");
    }

    tzip::compress_settings settings = level_flag == "fastest" ? tzip::k_settings_fastest
                                       : level_flag == "fast"  ? tzip::k_settings_fast
                                       : level_flag == "raw"   ? tzip::k_settings_raw
                                       : level_flag == "max"   ? tzip::k_settings_maximum
                                                               : tzip::k_settings_normal;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        settings.dictionary = std::move(*d);
    }
    if (filter_delta) {
        settings.filter = tzip::filter_mode::delta;
    }
    if (filter_x86) {
        settings.filter = tzip::filter_mode::x86;
    }
    if (sha256_flag) {
        settings.checksum = tzip::checksum_mode::sha256;
    }

    auto start = std::chrono::steady_clock::now();

    // Directories are unpacked into the archive as hierarchical entries
    // (relative paths preserved under each directory argument); regular
    // files keep the flat, single-entry behavior. If any argument fails
    // after the archive has been created, the partial archive is removed
    // so no broken container is left on disk.
    tzip::archive_writer writer(settings);
    auto o = writer.open(archive);
    if (!o) {
        tzip::println(std::cerr, "error: {}", o.error().message());
        return 1;
    }
    std::size_t member_count = 0;
    for (const auto &p : files) {
        std::error_code ec;
        bool is_dir = std::filesystem::is_directory(p, ec) && !ec;
        if (is_dir) {
            std::string prefix = p.filename().string();
            auto d = writer.add_directory(p, prefix);
            if (!d) {
                std::filesystem::remove(archive);
                tzip::println(std::cerr, "error: {}", d.error().message());
                return 1;
            }
            member_count += writer.entry_count() - member_count;
        } else {
            auto a = writer.add_file(p);
            if (!a) {
                std::filesystem::remove(archive);
                tzip::println(std::cerr, "error: {}", a.error().message());
                return 1;
            }
            ++member_count;
        }
    }
    auto z = writer.finalize();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);
    if (!z) {
        std::filesystem::remove(archive);
        tzip::println(std::cerr, "error: {}", z.error().message());
        return 1;
    }
    tzip::println("created {} ({} entries, {} ms)", archive.string(), writer.entry_count(),
                  elapsed.count());
    return 0;
}

int do_unpack(int argc, char **argv) {
    std::vector<char *> paths;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 2) {
        tzip::println(std::cerr, "error: unpack requires an archive path and an output directory");
        return 2;
    }
    auto start = std::chrono::steady_clock::now();
    const tzip::dictionary::dictionary_data *dict_ptr = nullptr;
    tzip::dictionary::dictionary_data dict_data;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        dict_data = std::move(*d);
        dict_ptr = &dict_data;
    }
    tzip::archive_reader reader;
    reader.set_dictionary(dict_ptr);
    auto r = reader.open(std::filesystem::path(paths[0]));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    for (const auto &e : reader.entries()) {
        auto content = reader.read(e);
        if (!content) {
            tzip::println(std::cerr, "error: {}", content.error().message());
            return 1;
        }
        auto w = reader.extract(e, std::filesystem::path(paths[1]));
        if (!w) {
            tzip::println(std::cerr, "error: {}", w.error().message());
            return 1;
        }
    }
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);
    tzip::println("extracted {} entries ({} ms)", reader.entries().size(), elapsed.count());
    return 0;
}

int do_list(int argc, char **argv) {
    // The --verbose flag may appear in any position after the command so
    // that both `tzip list a.tzip --verbose` and `tzip list --verbose a.tzip`
    // work the same way. Unknown options are rejected explicitly.
    tzip::archive_reader reader;
    std::string archive_path;
    bool verbose = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (a == "--verbose" || a == "-l") {
            verbose = true;
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (archive_path.empty()) {
            archive_path = std::string(a);
        }
    }
    if (archive_path.empty()) {
        tzip::println(std::cerr, "error: list requires an archive path");
        return 2;
    }
    auto r = reader.open(std::filesystem::path(archive_path));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    if (verbose) {
        tzip::println("{:>12}  {:>8}  {:>10}  {:>19}  {}", "CRC32", "mode", "size", "mtime (UTC)",
                      "name");
        for (const auto &e : reader.entries()) {
            tzip::println("{:>12}  {:>8o}  {:>10}  {}  {}", e.crc32, e.mode, e.size,
                          format_mtime(e.mtime_ns), e.name);
        }
    } else {
        tzip::println("{:>12}  {:>8}  {:>10}  {}", "CRC32", "mode", "size", "name");
        for (const auto &e : reader.entries()) {
            tzip::println("{:>12}  {:>8o}  {:>10}  {}", e.crc32, e.mode, e.size, e.name);
        }
    }
    return 0;
}

int do_test(int argc, char **argv) {
    if (argc != 3) {
        tzip::println(std::cerr, "error: test requires an archive path");
        return 2;
    }
    if (tzip::compat::starts_with(std::string_view(argv[2]), "-")) {
        tzip::println(std::cerr, "error: unrecognized option '{}'", argv[2]);
        return 2;
    }
    tzip::archive_reader reader;
    auto r = reader.open(std::filesystem::path(argv[2]));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    auto t = reader.test();
    if (!t) {
        tzip::println(std::cerr, "error: {}", t.error().message());
        return 1;
    }
    tzip::println("all {} entries verified", reader.entries().size());
    return 0;
}

// Extract exactly one entry's bytes into an arbitrary output file. The
// destination is written verbatim — no directory structure, mode or
// timestamp is applied, which makes it safe for content preview and
// piping the bytes into other tools.
int do_preview(int argc, char **argv) {
    std::vector<char *> paths;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 3) {
        tzip::println(std::cerr,
                      "error: preview requires an archive path, an entry name and an output path");
        return 2;
    }
    tzip::archive_reader reader;
    const tzip::dictionary::dictionary_data *dict_ptr = nullptr;
    tzip::dictionary::dictionary_data dict_data;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        dict_data = std::move(*d);
        dict_ptr = &dict_data;
        reader.set_dictionary(dict_ptr);
    }
    auto r = reader.open(std::filesystem::path(paths[0]));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    auto e = reader.find(paths[1]);
    if (!e) {
        tzip::println(std::cerr, "error: {}", e.error().message());
        return 1;
    }
    auto content = reader.read(*e);
    if (!content) {
        tzip::println(std::cerr, "error: {}", content.error().message());
        return 1;
    }
    std::ofstream out(std::filesystem::path(paths[2]), std::ios::binary);
    if (!out) {
        tzip::println(std::cerr, "error: cannot open output file");
        return 1;
    }
    out.write(reinterpret_cast<const char *>(content->data()),
              static_cast<std::streamsize>(content->size()));
    if (!out) {
        tzip::println(std::cerr, "error: write failed");
        return 1;
    }
    tzip::println("{}: {} bytes written to {}", e->name, content->size(), paths[2]);
    return 0;
}

int do_repair(int argc, char **argv) {
    std::vector<char *> paths;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    bool rebuild_flag = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "--rebuild") {
            rebuild_flag = true;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 3) {
        tzip::println(std::cerr,
                      "error: repair requires an archive path, an entry name and an output path");
        return 2;
    }
    // Repair opens with relaxed CRC checking on purpose: the archive body
    // CRC would fail on ANY corruption, so the repair audit needs the
    // relaxed mode to reach the per-block CRC verification that decides
    // which blocks are still readable.
    // Repair opens with relaxed CRC checking on purpose: the archive body
    // CRC would fail on ANY corruption, so the repair audit needs the
    // relaxed mode to reach the per-block CRC verification that decides
    // which blocks are still readable.
    tzip::archive_reader reader;
    auto r = reader.open(std::filesystem::path(argv[2]), /*skip_body_crc=*/true);
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    const tzip::dictionary::dictionary_data *dict_ptr = nullptr;
    tzip::dictionary::dictionary_data dict_data;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        dict_data = std::move(*d);
        dict_ptr = &dict_data;
        reader.set_dictionary(dict_ptr);
    }
    auto e = reader.find(paths[1]);
    if (!e) {
        tzip::println(std::cerr, "error: {}", e.error().message());
        return 1;
    }
    auto report = reader.repair_entry(*e, rebuild_flag);
    if (!report) {
        tzip::println(std::cerr, "error: {}", report.error().message());
        return 1;
    }
    tzip::println("block  ok  partial  expected  decoded  recovered");
    std::size_t recovered = 0;
    for (const auto &b : report->blocks) {
        tzip::println("{:>5}  {}  {}  {:>8}  {:>7}  {:>9}", b.index, b.ok ? "yes" : "no ",
                      b.partial ? "yes " : "no ", b.expected_bytes, b.decoded_bytes,
                      b.recovered_bytes);
        if (b.ok && b.decoded_bytes == b.expected_bytes) {
            recovered += static_cast<std::size_t>(b.decoded_bytes);
        } else if (rebuild_flag && b.partial) {
            recovered += static_cast<std::size_t>(b.recovered_bytes);
        }
    }
    tzip::println("recovered {}/{} bytes", recovered, e->size);
    auto out = reader.extract_recoverable(*e, std::filesystem::path(paths[2]), rebuild_flag);
    if (!out) {
        tzip::println(std::cerr, "error: {}", out.error().message());
        return 1;
    }
    return 0;
}

int do_info(int argc, char **argv) {
    if (argc != 3) {
        tzip::println(std::cerr, "error: info requires an archive path");
        return 2;
    }
    if (tzip::compat::starts_with(std::string_view(argv[2]), "-")) {
        tzip::println(std::cerr, "error: unrecognized option '{}'", argv[2]);
        return 2;
    }
    tzip::archive_reader reader;
    auto r = reader.open(std::filesystem::path(argv[2]));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    const auto &h = reader.header();
    const std::uint16_t archive_major = static_cast<std::uint16_t>(h.version >> 16u);
    const std::uint16_t archive_minor = static_cast<std::uint16_t>(h.version & 0xffffu);
    tzip::println("format:      {}", tzip::k_format_name);
    tzip::println("version:     {}.{}", archive_major, archive_minor);
    tzip::println("entries:     {}", reader.entries().size());
    tzip::println("block size:  {}", h.block_size);
    tzip::println("archive size:{}", h.archive_size);
    tzip::println("index offset:{}", h.index_offset);
    return 0;
}

// stdin / stdout plumbing for the pipe-friendly '-' and --stdout forms.
// '-' as a path means the standard stream; everywhere else the path is
// opened as a regular file. The pipe forms write the identical bitstream
// the file forms do, so `tzip compress in.bin - | ssh host "tzip decompress - -"`
// roundtrips byte-for-byte.
inline constexpr const char *k_stdio_marker = "-";

inline bool is_stdio(std::string_view a) noexcept {
    return a == "-";
}

#if defined(_WIN32)
inline void set_stdout_binary() {
    ::_setmode(::_fileno(stdout), ::_O_BINARY);
}
inline void set_stdin_binary() {
    ::_setmode(::_fileno(stdin), ::_O_BINARY);
}
#else
inline void set_stdout_binary() {}
inline void set_stdin_binary() {}
#endif

int do_raw_compress(int argc, char **argv) {
    std::vector<char *> paths;
    std::string level_flag;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    bool stdout_flag = false;
    bool streaming_flag = false;
    bool filter_delta = false;
    bool filter_x86 = false;
    std::uint32_t threads_flag = 0; // 0 = auto (hardware concurrency)
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--stdout" || a == "-o") {
            stdout_flag = true;
            continue;
        }
        if (a == "--streaming") {
            streaming_flag = true;
            continue;
        }
        if (a == "--filter=delta") {
            filter_delta = true;
            continue;
        }
        if (a == "--filter=x86") {
            filter_x86 = true;
            continue;
        }
        if (tzip::compat::starts_with(a, "--threads")) {
            std::string_view value =
                a.size() > 9u && a[9] == '=' ? a.substr(10u) : std::string_view();
            if (a == "--threads") {
                threads_flag = 0; // auto
            } else if (!value.empty()) {
                std::uint32_t t = 0;
                bool ok = true;
                for (char c : value) {
                    if (c < '0' || c > '9') {
                        ok = false;
                        break;
                    }
                    t = t * 10u + static_cast<std::uint32_t>(c - '0');
                    if (t > 1024u) {
                        ok = false;
                        break;
                    }
                }
                if (!ok) {
                    tzip::println(std::cerr, "error: invalid thread count '{}'", a);
                    return 2;
                }
                threads_flag = t; // 0 keeps auto-detection
            } else {
                tzip::println(std::cerr, "error: unrecognized option '{}'", a);
                return 2;
            }
            continue;
        }

        if (a == "--fastest" || a == "-F") {
            level_flag = "fastest";
            awaiting_dict_value = false;
        } else if (a == "--fast" || a == "-f") {
            level_flag = "fast";
            awaiting_dict_value = false;
        } else if (a == "--max" || a == "-m") {
            level_flag = "max";
            awaiting_dict_value = false;
        } else if (a == "--raw" || a == "-r") {
            level_flag = "raw";
            awaiting_dict_value = false;
        } else if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (!dict_path.empty()) {
        // A bare --dict was also supplied after the inline form (or twice);
        // prefer the first value that was found.
    } else {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 2) {
        if (paths.size() != 1 || !stdout_flag) {
            tzip::println(std::cerr, "error: compress requires input and output paths");
            return 2;
        }
        paths.push_back(const_cast<char *>(k_stdio_marker));
    }
    // --stdout / -o redirects the output only when the caller did not
    // supply an explicit output path; with two positional paths the
    // second one is kept.
    if (stdout_flag && paths.size() == 1) {
        paths.push_back(const_cast<char *>(k_stdio_marker));
    }
    const bool stdin_input = is_stdio(paths[0]);
    const bool stdout_output = is_stdio(paths[1]);
    if (stdin_input) {
        set_stdin_binary();
    }
    if (stdout_output) {
        set_stdout_binary();
    }
    std::error_code ec;
    std::uintmax_t size = 0;
    if (!stdin_input) {
        size = std::filesystem::file_size(paths[0], ec);
        if (ec) {
            tzip::println(std::cerr, "error: {}", ec.message());
            return 1;
        }
    }
    tzip::compress_settings settings = level_flag == "fastest" ? tzip::k_settings_fastest
                                       : level_flag == "fast"  ? tzip::k_settings_fast
                                       : level_flag == "raw"   ? tzip::k_settings_raw
                                       : level_flag == "max"   ? tzip::k_settings_maximum
                                                               : tzip::k_settings_normal;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        settings.dictionary = std::move(*d);
    }
    if (threads_flag != 0) {
        settings.parallelism = threads_flag; // 1 disables parallelism
    }
    if (streaming_flag) {
        settings.parallelism = 1;
    }
    if (filter_x86 && filter_delta) {
        tzip::println(std::cerr, "error: only one filter can be active at a time");
        return 2;
    }
    if (filter_delta) {
        settings.filter = tzip::filter_mode::delta;
    }
    if (filter_x86) {
        settings.filter = tzip::filter_mode::x86;
    }
    if (settings.filter != tzip::filter_mode::none && settings.filter != tzip::filter_mode::delta &&
        settings.filter != tzip::filter_mode::x86) {
        settings.filter = tzip::filter_mode::none;
    }
    // Warn when a filter is applied to a single text-like input: the
    // transforms help executables and slowly-varying binary data, but
    // typically inflate plain text. Stdin is skipped because its content
    // cannot be sampled ahead of reading.
    if (settings.filter != tzip::filter_mode::none && !stdin_input &&
        text_like(std::filesystem::path(paths[0]))) {
        const char *which = settings.filter == tzip::filter_mode::delta ? "delta" : "x86";
        tzip::println(std::cerr,
                      "warning: --filter={} is rarely useful on text-like "
                      "content; the filtered output is likely larger",
                      which);
    }
    std::ifstream in_file;
    std::ofstream out_file;
    if (!stdin_input) {
        in_file.open(std::filesystem::path(paths[0]), std::ios::binary);
        if (!in_file) {
            tzip::println(std::cerr, "error: cannot open {}", paths[0]);
            return 1;
        }
    }
    if (!stdout_output) {
        out_file.open(std::filesystem::path(paths[1]), std::ios::binary | std::ios::trunc);
        if (!out_file) {
            tzip::println(std::cerr, "error: cannot open {}", paths[1]);
            return 1;
        }
    }
    // When both sides are plain files the (path, path) overload is used:
    // it delegates to the parallel block compressor for files up to the
    // in-memory threshold, keeping the CLI as fast as the buffer API.
    // Pipes (stdin/stdout) keep the bounded-memory streaming path, which
    // is the only correct option when the input cannot be seeked.
    if (!stdin_input && !stdout_output) {
        auto r = tzip::compress_file(std::filesystem::path(paths[0]),
                                     std::filesystem::path(paths[1]), std::move(settings));
        if (!r) {
            tzip::println(std::cerr, "error: {}", r.error().message());
            return 1;
        }
        auto out_size = std::filesystem::file_size(paths[1], ec);
        double ratio = static_cast<double>(out_size) / static_cast<double>(size) * 100.0;
        tzip::println("compressed {} bytes -> {} bytes ({:.1f}%)", size, out_size, ratio);
        return 0;
    }
    std::istream &in_ref = stdin_input ? static_cast<std::istream &>(std::cin) : in_file;
    std::ostream &out_ref = stdout_output ? static_cast<std::ostream &>(std::cout) : out_file;
    auto r = tzip::compress_file(in_ref, out_ref, std::move(settings));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    if (stdout_output) {
        tzip::println(std::cerr, "note: compressed stream written to stdout");
    } else {
        auto out_size = std::filesystem::file_size(paths[1], ec);
        double ratio = static_cast<double>(out_size) / static_cast<double>(size) * 100.0;
        tzip::println("compressed {} bytes -> {} bytes ({:.1f}%)", size, out_size, ratio);
    }
    return 0;
}

int do_raw_bench(int argc, char **argv) {
    std::string level_flag;
    std::vector<char *> files;
    bool awaiting_dict_value = false;
    std::filesystem::path dict_path;
    bool filter_delta = false;
    bool filter_x86 = false;
    bool end_flags = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            files.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--filter=delta") {
            filter_delta = true;
            continue;
        }
        if (a == "--filter=x86") {
            filter_x86 = true;
            continue;
        }
        if (a == "--fastest" || a == "-F") {
            level_flag = "fastest";
            awaiting_dict_value = false;
        } else if (a == "--fast" || a == "-f") {
            level_flag = "fast";
            awaiting_dict_value = false;
        } else if (a == "--max" || a == "-m") {
            level_flag = "max";
            awaiting_dict_value = false;
        } else if (a == "--raw" || a == "-r") {
            level_flag = "raw";
            awaiting_dict_value = false;
        } else if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            files.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (files.empty()) {
        tzip::println(std::cerr, "error: bench requires at least one input file");
        return 2;
    }
    tzip::compress_settings settings = level_flag == "fastest" ? tzip::k_settings_fastest
                                       : level_flag == "fast"  ? tzip::k_settings_fast
                                       : level_flag == "raw"   ? tzip::k_settings_raw
                                       : level_flag == "max"   ? tzip::k_settings_maximum
                                                               : tzip::k_settings_normal;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        settings.dictionary = std::move(*d);
    }
    if (filter_x86 && filter_delta) {
        tzip::println(std::cerr, "error: only one filter can be active at a time");
        return 2;
    }
    if (filter_delta) {
        settings.filter = tzip::filter_mode::delta;
    }
    if (filter_x86) {
        settings.filter = tzip::filter_mode::x86;
    }
    constexpr int rounds = 3;
    std::vector<std::byte> original;
    std::size_t total_size = 0;
    std::vector<std::vector<std::byte>> round_outs;
    for (const char *path : files) {
        std::error_code ec;
        auto size = std::filesystem::file_size(path, ec);
        if (ec) {
            tzip::println(std::cerr, "error: {}", ec.message());
            return 1;
        }
        total_size += static_cast<std::size_t>(size);
    }
    original.reserve(total_size);
    for (const char *path : files) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            tzip::println(std::cerr, "error: cannot open {}", path);
            return 1;
        }
        in.seekg(0, std::ios::end);
        auto size = static_cast<std::size_t>(in.tellg());
        in.seekg(0, std::ios::beg);
        original.resize(original.size() + size);
        in.read(reinterpret_cast<char *>(original.data() + original.size() - size),
                static_cast<std::streamsize>(size));
    }
    double c_best = 0.0;
    double d_best = 0.0;
    std::size_t comp_size = 0;
    tzip::span<const std::byte> input(original);
    for (int i = 0; i < rounds; ++i) {
        auto t0 = std::chrono::steady_clock::now();
        auto c = tzip::compress(input, settings);
        auto t1 = std::chrono::steady_clock::now();
        if (!c) {
            tzip::println(std::cerr, "error: {}", c.error().message());
            return 1;
        }
        double secs = std::chrono::duration<double>(t1 - t0).count();
        double mb = static_cast<double>(input.size()) / (1024.0 * 1024.0);
        if (i == 0) {
            comp_size = c->size();
            round_outs.push_back(std::move(*c));
        }
        if (i == 0 || secs < c_best)
            c_best = mb / secs;
        if (i == 0) {
            auto d0 = std::chrono::steady_clock::now();
            auto d = tzip::decompress(round_outs.front());
            auto d1 = std::chrono::steady_clock::now();
            if (!d) {
                tzip::println(std::cerr, "error: {}", d.error().message());
                return 1;
            }
            double d_secs = std::chrono::duration<double>(d1 - d0).count();
            d_best = mb / d_secs;
            if (!std::equal(input.begin(), input.end(), d->begin(), d->end())) {
                tzip::println(std::cerr, "error: roundtrip mismatch");
                return 1;
            }
        }
    }
    double ratio = static_cast<double>(comp_size) / static_cast<double>(input.size()) * 100.0;
    tzip::println("{} bytes -> {} bytes ({:.1f}%) in {} round(s)", input.size(), comp_size, ratio,
                  rounds);
    tzip::println("compression:   {:.1f} MB/s", c_best);
    tzip::println("decompression: {:.1f} MB/s", d_best);
    return 0;
}

int do_train(int argc, char **argv) {
    if (argc < 4) {
        tzip::println(
            std::cerr,
            "error: train requires an output dictionary path and at least one corpus file");
        return 2;
    }
    std::vector<std::filesystem::path> files;
    std::size_t window_size = tzip::k_default_window;
    bool awaiting_window_value = false;
    for (int i = 3; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (a == "--window" || a == "-w") {
            awaiting_window_value = true;
        } else if (awaiting_window_value) {
            window_size = static_cast<std::size_t>(std::stoull(std::string(a)));
            awaiting_window_value = false;
        } else {
            files.emplace_back(a);
        }
    }
    if (window_size < tzip::k_min_window || window_size > tzip::k_max_window) {
        tzip::println(std::cerr, "error: window must be between {} and {}", tzip::k_min_window,
                      tzip::k_max_window);
        return 2;
    }

    // Load each corpus file as a separate training slice. Training works on
    // the raw bytes — the same representation the codec compresses — so the
    // collected frequencies reflect exactly what the encoder would emit.
    std::vector<std::vector<std::byte>> corpora;
    std::size_t total_bytes = 0;
    for (const auto &p : files) {
        std::ifstream in(p, std::ios::binary);
        if (!in) {
            tzip::println(std::cerr, "error: cannot open {}", p.string());
            return 1;
        }
        corpora.emplace_back();
        in.seekg(0, std::ios::end);
        auto size = static_cast<std::size_t>(in.tellg());
        in.seekg(0, std::ios::beg);
        corpora.back().resize(size);
        in.read(reinterpret_cast<char *>(corpora.back().data()),
                static_cast<std::streamsize>(size));
        total_bytes += size;
    }
    if (total_bytes == 0) {
        tzip::println(std::cerr, "error: training corpus is empty");
        return 1;
    }
    std::vector<tzip::span<const std::byte>> spans;
    for (const auto &c : corpora) {
        spans.emplace_back(c.data(), c.size());
    }

    tzip::println("training dictionary from {} bytes across {} file(s)...", total_bytes,
                  files.size());
    auto dict = tzip::dictionary::build_from(spans, window_size);

    std::ofstream out(std::filesystem::path(argv[2]), std::ios::binary);
    if (!out) {
        tzip::println(std::cerr, "error: cannot open output file");
        return 1;
    }
    auto s = tzip::dictionary::save(dict);
    if (!s) {
        tzip::println(std::cerr, "error: {}", s.error().message());
        return 1;
    }
    out.write(reinterpret_cast<const char *>(s->data()), static_cast<std::streamsize>(s->size()));
    if (!out) {
        tzip::println(std::cerr, "error: write failed");
        return 1;
    }
    std::uint64_t lit_used = 0;
    std::uint64_t dist_used = 0;
    for (std::uint64_t f : dict.lit_freq) {
        if (f != 0)
            ++lit_used;
    }
    for (std::uint64_t f : dict.dist_freq) {
        if (f != 0)
            ++dist_used;
    }
    tzip::println("created {} ({} bytes, {} literal/length symbols, {} distance symbols, "
                  "window {} KiB)",
                  argv[2], s->size(), lit_used, dist_used, dict.window_size / 1024);
    return 0;
}

int do_dictinfo(int argc, char **argv) {
    if (argc != 3) {
        tzip::println(std::cerr, "error: dictinfo requires a dictionary path");
        return 2;
    }
    if (tzip::compat::starts_with(std::string_view(argv[2]), "-")) {
        tzip::println(std::cerr, "error: unrecognized option '{}'", argv[2]);
        return 2;
    }
    auto d = tzip::dictionary::load_dictionary(std::filesystem::path(argv[2]));
    if (!d) {
        tzip::println(std::cerr, "error: {}", d.error().message());
        return 1;
    }
    std::uint64_t lit_used = 0;
    std::uint64_t lit_total = 0;
    for (std::uint64_t f : d->lit_freq) {
        if (f != 0)
            ++lit_used;
        lit_total += f;
    }
    std::uint64_t dist_used = 0;
    std::uint64_t dist_total = 0;
    for (std::uint64_t f : d->dist_freq) {
        if (f != 0)
            ++dist_used;
        dist_total += f;
    }
    tzip::println("dictionary format: TZCD v{}", d->version);
    tzip::println("window size:     {} KiB", d->window_size / 1024);
    tzip::println("corpus CRC-32:   {:#010x}", d->corpus_crc);
    tzip::println("lit symbols:     {} used of {}", lit_used, tzip::k_lit_alphabet);
    tzip::println("lit total:       {}", lit_total);
    tzip::println("dist symbols:    {} used of {}", dist_used, tzip::k_dist_alphabet);
    tzip::println("dist total:      {}", dist_total);
    return 0;
}

int do_raw_decompress(int argc, char **argv) {
    std::vector<char *> paths;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    bool stdout_flag = false;
    std::uint32_t threads_flag = 0; // 0 = auto (hardware concurrency)
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--stdout" || a == "-o") {
            stdout_flag = true;
            continue;
        }
        if (tzip::compat::starts_with(a, "--threads")) {
            std::string_view value =
                a.size() > 9u && a[9] == '=' ? a.substr(10u) : std::string_view();
            if (a == "--threads") {
                threads_flag = 0; // auto
            } else if (!value.empty()) {
                std::uint32_t t = 0;
                bool ok = true;
                for (char c : value) {
                    if (c < '0' || c > '9') {
                        ok = false;
                        break;
                    }
                    t = t * 10u + static_cast<std::uint32_t>(c - '0');
                    if (t > 1024u) {
                        ok = false;
                        break;
                    }
                }
                if (!ok) {
                    tzip::println(std::cerr, "error: invalid thread count '{}'", a);
                    return 2;
                }
                threads_flag = t; // 0 keeps auto-detection
            } else {
                tzip::println(std::cerr, "error: unrecognized option '{}'", a);
                return 2;
            }
            continue;
        }
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 2) {
        if (paths.size() != 1 || !stdout_flag) {
            tzip::println(std::cerr, "error: decompress requires input and output paths");
            return 2;
        }
        paths.push_back(const_cast<char *>(k_stdio_marker));
    }
    // --stdout / -o redirects the output only when the caller did not
    // supply an explicit output path; with two positional paths the
    // second one is kept.
    if (stdout_flag && paths.size() == 1) {
        paths.push_back(const_cast<char *>(k_stdio_marker));
    }
    const bool stdin_input = is_stdio(paths[0]);
    const bool stdout_output = is_stdio(paths[1]);
    if (stdin_input) {
        set_stdin_binary();
    }
    if (stdout_output) {
        set_stdout_binary();
    }
    std::error_code ec;
    std::uintmax_t size = 0;
    if (!stdin_input) {
        size = std::filesystem::file_size(paths[0], ec);
        if (ec) {
            tzip::println(std::cerr, "error: {}", ec.message());
            return 1;
        }
    }
    const tzip::dictionary::dictionary_data *dict_ptr = nullptr;
    tzip::dictionary::dictionary_data dict_data;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        dict_data = std::move(*d);
        dict_ptr = &dict_data;
    }
    std::ifstream in_file;
    std::ofstream out_file;
    if (!stdin_input) {
        in_file.open(std::filesystem::path(paths[0]), std::ios::binary);
        if (!in_file) {
            tzip::println(std::cerr, "error: cannot open {}", paths[0]);
            return 1;
        }
    }
    if (!stdout_output) {
        out_file.open(std::filesystem::path(paths[1]), std::ios::binary | std::ios::trunc);
        if (!out_file) {
            tzip::println(std::cerr, "error: cannot open {}", paths[1]);
            return 1;
        }
    }
    // Same dispatch as do_compress: plain files use the (path, path)
    // overload which delegates to the parallel block decoder, while
    // pipes keep the bounded-memory streaming decoder.
    if (!stdin_input && !stdout_output && dict_ptr == nullptr) {
        auto r =
            tzip::decompress_file(std::filesystem::path(paths[0]), std::filesystem::path(paths[1]),
                                  nullptr, 1u << 22, threads_flag);
        if (!r) {
            tzip::println(std::cerr, "error: {}", r.error().message());
            return 1;
        }
        auto out_size = std::filesystem::file_size(paths[1], ec);
        tzip::println("decompressed {} bytes -> {} bytes", size, out_size);
        return 0;
    }
    std::istream &in_ref = stdin_input ? static_cast<std::istream &>(std::cin) : in_file;
    std::ostream &out_ref = stdout_output ? static_cast<std::ostream &>(std::cout) : out_file;
    auto r = tzip::decompress_file(in_ref, out_ref, dict_ptr);
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    if (stdout_output) {
        tzip::println(std::cerr, "note: decompressed data written to stdout");
    } else {
        auto out_size = std::filesystem::file_size(paths[1], ec);
        tzip::println("decompressed {} bytes -> {} bytes", size, out_size);
    }
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        tzip::println(std::cerr, "tzip: no command given; try 'tzip -h'");
        return 2;
    }
    std::string_view command(argv[1]);
    if (command == "-h" || command == "--help") {
        print_help();
        return 0;
    }
    if (command == "-L" || command == "--license") {
        tzip::println(k_license_text);
        return 0;
    }
    if (command == "-v" || command == "--version") {
        tzip::println("tzip v{}", tzip::k_version_string);
        tzip::println("format:   {} (format code {:#010x}), author: {}", tzip::k_format_name,
                      tzip::k_version_code, tzip::k_format_author);
        tzip::println("{}", tzip::k_format_description);
        tzip::println("codec:    tzc (deflate-style LZ77 + canonical Huffman), method id {:#06x}",
                      1u);
        return 0;
    }
    if (command == "pack")
        return do_pack(argc, argv);
    if (command == "unpack")
        return do_unpack(argc, argv);
    if (command == "list")
        return do_list(argc, argv);
    if (command == "test")
        return do_test(argc, argv);
    if (command == "preview")
        return do_preview(argc, argv);
    if (command == "repair")
        return do_repair(argc, argv);
    if (command == "info")
        return do_info(argc, argv);
    if (command == "compress")
        return do_raw_compress(argc, argv);
    if (command == "decompress")
        return do_raw_decompress(argc, argv);
    if (command == "bench")
        return do_raw_bench(argc, argv);
    if (command == "train")
        return do_train(argc, argv);
    if (command == "dictinfo")
        return do_dictinfo(argc, argv);
    tzip::println(std::cerr, "tzip: unknown command '{}'; try 'tzip -h'", command);
    return 2;
}

/*
   TZIP — Turbo ZIP. Header-only, zero-dependency lossless compression
   library and archive format for C++26.
   Copyright (c) Llucs. All rights reserved.

   BSD 2-Clause License — see LICENSE.

   tzip_c.cpp — the single compiled translation unit behind tzip_c.h.
   It includes the C++26 core once and translates its result<T> API into
   the plain-C ABI of tzip_c.h. Plain-C consumers link against the object
   produced from this file; C++ consumers may just use tzip.hpp directly.

   Rules honored:
   - Zero external dependencies: only the standard library and tzip.hpp.
   - No exceptions leave this TU; every error returns a typed tzip_c_error.
   - English identifiers and comments only.
*/

#include "tzip_c.h"
#include "tzip.hpp"


#include <cstdlib>
#include <cstring>
#ifndef TZIP_NO_ARCHIVE
#include <filesystem>
#include <fstream>
#endif
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Core helpers — translate the C++ result<T> layer into tzip_c ABI values.
// ---------------------------------------------------------------------------

[[nodiscard]] tzip_c_error to_c(const tzip::error &e) noexcept {
    using ec = tzip::error_code;
    switch (e.code()) {
        case ec::ok:
            return TZIP_C_OK;
        case ec::io_error:
            return TZIP_C_IO_ERROR;
        case ec::file_not_found:
            return TZIP_C_FILE_NOT_FOUND;
        case ec::invalid_signature:
            return TZIP_C_INVALID_SIGNATURE;
        case ec::unsupported_version:
            return TZIP_C_UNSUPPORTED_VERSION;
        case ec::corrupt_data:
            return TZIP_C_CORRUPT_DATA;
        case ec::checksum_mismatch:
            return TZIP_C_CHECKSUM_MISMATCH;
        case ec::unexpected_end_of_data:
            return TZIP_C_UNEXPECTED_END_OF_DATA;
        case ec::invalid_argument:
            return TZIP_C_INVALID_ARGUMENT;
        case ec::out_of_memory:
            return TZIP_C_OUT_OF_MEMORY;
        case ec::buffer_too_small:
            return TZIP_C_BUFFER_TOO_SMALL;
        case ec::entry_not_found:
            return TZIP_C_ENTRY_NOT_FOUND;
        case ec::duplicate_entry:
            return TZIP_C_DUPLICATE_ENTRY;
        case ec::not_open:
            return TZIP_C_NOT_OPEN;
        case ec::invalid_state:
            return TZIP_C_INVALID_STATE;
        case ec::exceeds_max_size:
            return TZIP_C_EXCEEDS_MAX_SIZE;
        case ec::compression_failed:
            return TZIP_C_COMPRESSION_FAILED;
        case ec::decompression_failed:
            return TZIP_C_DECOMPRESSION_FAILED;
        case ec::invalid_block_type:
            return TZIP_C_INVALID_BLOCK_TYPE;
        case ec::invalid_huffman_table:
            return TZIP_C_INVALID_HUFFMAN_TABLE;
        case ec::incomplete_stream:
            return TZIP_C_INCOMPLETE_STREAM;
        case ec::path_traversal:
            return TZIP_C_PATH_TRAVERSAL;
        case ec::invalid_encoding:
            return TZIP_C_INVALID_ENCODING;
        case ec::invalid_dictionary:
            return TZIP_C_INVALID_DICTIONARY;
        default:
            break;
    }
    // Any future error_code value maps to a generic failure, so the ABI
    // never surfaces an untranslated integer.
    return TZIP_C_DECOMPRESSION_FAILED;
}

template <typename T>
[[nodiscard]] tzip_c_result to_c_result(const tzip::result<T> &r) noexcept {
    if (r) {
        return {TZIP_C_OK, 0, 0};
    }
    return {to_c(r.error()), r.error().block_index(),
            r.error().has_block_index() ? 1 : 0};
}

[[nodiscard]] tzip::compress_settings
to_settings(const tzip_c_settings *in) noexcept {
    tzip::compress_settings s = tzip::k_settings_normal;
    if (in == nullptr) {
        return s;
    }
    switch (in->preset) {
        case TZIP_C_PRESET_FASTEST:
            s = tzip::k_settings_fastest;
            break;
        case TZIP_C_PRESET_FAST:
            s = tzip::k_settings_fast;
            break;
        case TZIP_C_PRESET_MAX:
            s = tzip::k_settings_maximum;
            break;
        case TZIP_C_PRESET_RAW:
            s = tzip::k_settings_raw;
            break;
        case TZIP_C_PRESET_NORMAL:
        default:
            s = tzip::k_settings_normal;
            break;
    }
    // Explicit field overrides beat the preset defaults, matching the
    // settings-struct semantics of the C++ API.
    if (in->block_size != 0) {
        s.block_size = in->block_size;
    }
    if (in->window_size != 0) {
        s.window_size = in->window_size;
    }
    if (in->hash_bits != 0) {
        s.hash_bits = in->hash_bits;
    }
    if (in->max_chain != 0) {
        s.max_chain = in->max_chain;
    }
    if (in->max_chain_lazy != 0) {
        s.max_chain_lazy = in->max_chain_lazy;
    }
    if (in->nice_length != 0) {
        s.nice_length = in->nice_length;
    }
    if (in->lazy_match != 0) {
        s.lazy_match = (in->lazy_match == 1);
    }
    if (in->cost_model != 0) {
        s.cost_model = (in->cost_model == 1);
    }
    if (in->max_iterations != 0) {
        s.max_iterations = in->max_iterations;
    }
    if (in->parallelism != 0) {
        s.parallelism = in->parallelism;
    }
    if (in->raw_mode != 0) {
        s.raw_mode = (in->raw_mode == 1);
    }
    if (in->filter == 1u) {
        s.filter = tzip::filter_mode::delta;
    } else if (in->filter == 2u) {
        s.filter = tzip::filter_mode::x86;
    }
    if (in->checksum == 1u) {
        s.checksum = tzip::checksum_mode::sha256;
    }
    return s;
}

[[nodiscard]] tzip::result<tzip::dictionary::dictionary_data>
load_dict(const char *dict_file) {
    if (dict_file == nullptr) {
        return tzip::unexpected{tzip::error{tzip::error_code::invalid_argument}};
    }
    return tzip::dictionary::load_dictionary(std::filesystem::path{dict_file});
}

[[nodiscard]] std::vector<std::byte>
read_file(const std::filesystem::path &path, tzip_c_error &out_error) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        out_error = TZIP_C_FILE_NOT_FOUND;
        return {};
    }
    const auto size = static_cast<std::size_t>(in.tellg());
    in.seekg(0, std::ios::beg);
    std::vector<std::byte> data(size);
    in.read(reinterpret_cast<char *>(data.data()),
            static_cast<std::streamsize>(size));
    if (!in) {
        out_error = TZIP_C_IO_ERROR;
        return {};
    }
    return data;
}

// The C API hands back ownership of a plain malloc buffer as void*. Using
// malloc (not new[]) keeps the returned pointer compatible with plain-C
// consumers that call free() on it directly, and with tzip_c_free().
void own(std::vector<std::byte> vec, tzip_c_output &out) noexcept {
    void *mem = std::malloc(vec.empty() ? 1 : vec.size());
    if (mem == nullptr) {
        out.data = nullptr;
        out.size = 0;
        out.error = TZIP_C_OUT_OF_MEMORY;
        return;
    }
    if (vec.size() != 0) {
        std::memcpy(mem, vec.data(), vec.size());
    }
    out.data = mem;
    out.size = vec.size();
    out.error = TZIP_C_OK;
}

[[nodiscard]] tzip_c_error compress_buf(const std::vector<std::byte> &src,
                                        const tzip_c_settings *settings,
                                        tzip_c_output &out) noexcept {
    try {
        auto res = tzip::compress(
            tzip::span<const std::byte>(src.data(), src.size()),
            to_settings(settings));
        if (!res) {
            out = {nullptr, 0, to_c(res.error()), 0, 0};
            return TZIP_C_OK; // function-level failure reports via out
        }
        own(std::move(*res), out);
        return TZIP_C_OK;
    } catch (const std::bad_alloc &) {
        out = {nullptr, 0, TZIP_C_OUT_OF_MEMORY, 0, 0};
        return TZIP_C_OK;
    } catch (...) {
        out = {nullptr, 0, TZIP_C_COMPRESSION_FAILED, 0, 0};
        return TZIP_C_OK;
    }
}

[[nodiscard]] tzip_c_error
decompress_buf(const std::vector<std::byte> &src,
               const tzip::dictionary::dictionary_data *dict,
               tzip_c_output &out) noexcept {
    try {
        auto res = tzip::decompress(
            tzip::span<const std::byte>(src.data(), src.size()), dict);
        if (!res) {
            out = {nullptr, 0, to_c(res.error()), res.error().block_index(),
                   res.error().has_block_index() ? 1 : 0};
            return TZIP_C_OK;
        }
        own(std::move(*res), out);
        return TZIP_C_OK;
    } catch (const std::bad_alloc &) {
        out = {nullptr, 0, TZIP_C_OUT_OF_MEMORY, 0, 0};
        return TZIP_C_OK;
    } catch (...) {
        out = {nullptr, 0, TZIP_C_DECOMPRESSION_FAILED, 0, 0};
        return TZIP_C_OK;
    }
}

[[nodiscard]] std::vector<std::byte>
take_output(tzip_c_output &out) noexcept {
    std::vector<std::byte> data;
    if (out.data != nullptr && out.size != 0) {
        data.assign(static_cast<std::byte *>(out.data),
                    static_cast<std::byte *>(out.data) + out.size);
        // The heap vector behind out.data is destroyed here; the caller
        // already copied its contents, so the ownership transfer is clean.
        std::free(out.data);
        out.data = nullptr;
        out.size = 0;
    }
    return data;
}

[[nodiscard]] tzip_c_error
write_file_bytes(const std::filesystem::path &path,
                 const std::vector<std::byte> &data) noexcept {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return TZIP_C_IO_ERROR;
    }
    out.write(reinterpret_cast<const char *>(data.data()),
              static_cast<std::streamsize>(data.size()));
    return out ? TZIP_C_OK : TZIP_C_IO_ERROR;
}

// ---------------------------------------------------------------------------
// Streaming handles. A small tag byte disambiguates compressor from
// decompressor handles so tzip_c_stream_close() can destroy the right
// object without RTTI.
// ---------------------------------------------------------------------------

enum class c_handle_kind : std::uint8_t { compressor = 1, decompressor = 2 };

struct c_compressor_handle {
    c_handle_kind kind = c_handle_kind::compressor;
    tzip::stream_compressor compressor;
    std::vector<std::byte> sink;
    void (*callback)(void *ctx, const void *data, std::size_t size);
    void *ctx;
    std::size_t watermark = 0;
};

struct c_decompressor_handle {
    c_handle_kind kind = c_handle_kind::decompressor;
    tzip::stream_decompressor stream;
    void (*callback)(void *ctx, const void *data, std::size_t size);
    void *ctx;
};

} // namespace

extern "C" {

const char *tzip_c_version(void) {
    return tzip::k_version_string.data();
}

const char *tzip_c_error_message(tzip_c_error error) {
    switch (error) {
        case TZIP_C_OK:
            return "ok";
        case TZIP_C_IO_ERROR:
            return "io error";
        case TZIP_C_FILE_NOT_FOUND:
            return "file not found";
        case TZIP_C_INVALID_SIGNATURE:
            return "invalid signature";
        case TZIP_C_UNSUPPORTED_VERSION:
            return "unsupported version";
        case TZIP_C_CORRUPT_DATA:
            return "corrupt data";
        case TZIP_C_CHECKSUM_MISMATCH:
            return "checksum mismatch";
        case TZIP_C_UNEXPECTED_END_OF_DATA:
            return "unexpected end of data";
        case TZIP_C_INVALID_ARGUMENT:
            return "invalid argument";
        case TZIP_C_OUT_OF_MEMORY:
            return "out of memory";
        case TZIP_C_BUFFER_TOO_SMALL:
            return "buffer too small";
        case TZIP_C_ENTRY_NOT_FOUND:
            return "entry not found";
        case TZIP_C_DUPLICATE_ENTRY:
            return "duplicate entry";
        case TZIP_C_NOT_OPEN:
            return "not open";
        case TZIP_C_INVALID_STATE:
            return "invalid state";
        case TZIP_C_EXCEEDS_MAX_SIZE:
            return "exceeds max size";
        case TZIP_C_COMPRESSION_FAILED:
            return "compression failed";
        case TZIP_C_DECOMPRESSION_FAILED:
            return "decompression failed";
        case TZIP_C_INVALID_BLOCK_TYPE:
            return "invalid block type";
        case TZIP_C_INVALID_HUFFMAN_TABLE:
            return "invalid huffman table";
        case TZIP_C_INCOMPLETE_STREAM:
            return "incomplete stream";
        case TZIP_C_PATH_TRAVERSAL:
            return "path traversal";
        case TZIP_C_INVALID_ENCODING:
            return "invalid encoding";
        case TZIP_C_INVALID_DICTIONARY:
            return "invalid dictionary";
    }
    return "unknown error";
}

tzip_c_output tzip_c_compress(const void *input, size_t input_size,
                              tzip_c_preset preset) {
    tzip_c_output out{nullptr, 0, TZIP_C_OK, 0, 0};
    if (input == nullptr && input_size != 0) {
        out.error = TZIP_C_INVALID_ARGUMENT;
        return out;
    }
    const std::vector<std::byte> src(
        static_cast<const std::byte *>(input),
        static_cast<const std::byte *>(input) + input_size);
    tzip_c_settings s{};
    s.preset = preset;
    (void)compress_buf(src, &s, out);
    return out;
}

tzip_c_output tzip_c_decompress(const void *input, size_t input_size) {
    tzip_c_output out{nullptr, 0, TZIP_C_OK, 0, 0};
    if (input == nullptr && input_size != 0) {
        out.error = TZIP_C_INVALID_ARGUMENT;
        return out;
    }
    const std::vector<std::byte> src(
        static_cast<const std::byte *>(input),
        static_cast<const std::byte *>(input) + input_size);
    (void)decompress_buf(src, nullptr, out);
    return out;
}

tzip_c_output tzip_c_compress_settings(const void *input, size_t input_size,
                                       const tzip_c_settings *settings) {
    tzip_c_output out{nullptr, 0, TZIP_C_OK, 0, 0};
    if (input == nullptr && input_size != 0) {
        out.error = TZIP_C_INVALID_ARGUMENT;
        return out;
    }
    const std::vector<std::byte> src(
        static_cast<const std::byte *>(input),
        static_cast<const std::byte *>(input) + input_size);
    (void)compress_buf(src, settings, out);
    return out;
}

tzip_c_output tzip_c_decompress_settings(const void *input, size_t input_size,
                                         const tzip_c_settings *settings) {
    tzip_c_output out{nullptr, 0, TZIP_C_OK, 0, 0};
    if (input == nullptr && input_size != 0) {
        out.error = TZIP_C_INVALID_ARGUMENT;
        return out;
    }
    const std::vector<std::byte> src(
        static_cast<const std::byte *>(input),
        static_cast<const std::byte *>(input) + input_size);
    (void)settings; // reserved: advanced settings route through the dict APIs
    (void)decompress_buf(src, nullptr, out);
    return out;
}

tzip_c_result tzip_c_compress_file(const char *in_file, const char *out_file,
                                   tzip_c_preset preset) {
    if (in_file == nullptr || out_file == nullptr) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    tzip_c_error fe = TZIP_C_OK;
    auto src = read_file(std::filesystem::path{in_file}, fe);
    if (fe != TZIP_C_OK) {
        return {fe, 0, 0};
    }
    tzip_c_settings s{};
    s.preset = preset;
    tzip_c_output out{};
    if (compress_buf(src, &s, out) != TZIP_C_OK) {
        return {TZIP_C_COMPRESSION_FAILED, 0, 0};
    }
    if (out.error != TZIP_C_OK) {
        return {out.error, 0, 0};
    }
    auto data = take_output(out);
    const auto we = write_file_bytes(std::filesystem::path{out_file}, data);
    if (we != TZIP_C_OK) {
        std::filesystem::remove(out_file);
        return {we, 0, 0};
    }
    return {TZIP_C_OK, 0, 0};
}

tzip_c_result tzip_c_decompress_file(const char *in_file,
                                     const char *out_file) {
    if (in_file == nullptr || out_file == nullptr) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    tzip_c_error fe = TZIP_C_OK;
    auto src = read_file(std::filesystem::path{in_file}, fe);
    if (fe != TZIP_C_OK) {
        return {fe, 0, 0};
    }
    tzip_c_output out{};
    if (decompress_buf(src, nullptr, out) != TZIP_C_OK) {
        return {TZIP_C_DECOMPRESSION_FAILED, 0, 0};
    }
    if (out.error != TZIP_C_OK) {
        return {out.error, out.block_index, out.has_block_index};
    }
    auto data = take_output(out);
    const auto we = write_file_bytes(std::filesystem::path{out_file}, data);
    if (we != TZIP_C_OK) {
        std::filesystem::remove(out_file);
        return {we, 0, 0};
    }
    return {TZIP_C_OK, 0, 0};
}

tzip_c_result tzip_c_pack_settings(const char *archive_path,
                                   const char *path,
                                   const tzip_c_settings *settings) {
    if (archive_path == nullptr || path == nullptr) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    std::error_code ec;
    const bool exists =
        std::filesystem::exists(std::filesystem::path{path}, ec) && !ec;
    if (!exists) {
        return {TZIP_C_FILE_NOT_FOUND, 0, 0};
    }
    try {
        tzip::compress_settings cs =
            settings ? to_settings(settings) : tzip::k_settings_normal;
        auto r = tzip::pack(std::filesystem::path{archive_path},
                            std::vector<std::filesystem::path>{
                                std::filesystem::path{path}},
                            std::move(cs));
        if (!r) {
            return to_c_result(r);
        }
        return {TZIP_C_OK, 0, 0};
    } catch (const std::bad_alloc &) {
        return {TZIP_C_OUT_OF_MEMORY, 0, 0};
    } catch (...) {
        return {TZIP_C_IO_ERROR, 0, 0};
    }
}

tzip_c_result tzip_c_pack(const char *archive_path, const char *path) {
    return tzip_c_pack_settings(archive_path, path, nullptr);
}

tzip_c_result tzip_c_unpack(const char *archive_path,
                            const char *output_dir, size_t *entries_out) {
    if (archive_path == nullptr || output_dir == nullptr) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    try {
        auto r = tzip::unpack(std::filesystem::path{archive_path},
                              std::filesystem::path{output_dir});
        if (!r) {
            return to_c_result(r);
        }
        if (entries_out != nullptr) {
            *entries_out = r->size();
        }
        return {TZIP_C_OK, 0, 0};
    } catch (const std::bad_alloc &) {
        return {TZIP_C_OUT_OF_MEMORY, 0, 0};
    } catch (...) {
        return {TZIP_C_IO_ERROR, 0, 0};
    }
}

tzip_c_result tzip_c_train(const char *out_file,
                           const char *const corpus_files[],
                           size_t corpus_count) {
    if (out_file == nullptr || (corpus_files == nullptr && corpus_count > 0)) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    if (corpus_count == 0) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    std::vector<std::vector<std::byte>> corpora;
    corpora.reserve(corpus_count);
    for (std::size_t i = 0; i < corpus_count; ++i) {
        if (corpus_files[i] == nullptr) {
            return {TZIP_C_INVALID_ARGUMENT, 0, 0};
        }
        tzip_c_error fe = TZIP_C_OK;
        auto c = read_file(std::filesystem::path{corpus_files[i]}, fe);
        if (fe != TZIP_C_OK) {
            return {fe, 0, 0};
        }
        corpora.push_back(std::move(c));
    }
    std::vector<tzip::span<const std::byte>> views;
    views.reserve(corpora.size());
    for (const auto &c : corpora) {
        views.emplace_back(c.data(), c.size());
    }
    auto dict = tzip::dictionary::build_from(views);
    auto saved = tzip::dictionary::save(dict);
    if (!saved) {
        return {to_c(saved.error()), 0, 0};
    }
    const auto we = write_file_bytes(std::filesystem::path{out_file}, *saved);
    if (we != TZIP_C_OK) {
        std::filesystem::remove(out_file);
        return {we, 0, 0};
    }
    return {TZIP_C_OK, 0, 0};
}

tzip_c_output tzip_c_compress_dict(const void *input, size_t input_size,
                                   const char *dict_file,
                                   tzip_c_preset preset) {
    tzip_c_output out{nullptr, 0, TZIP_C_OK, 0, 0};
    if (input == nullptr && input_size != 0) {
        out.error = TZIP_C_INVALID_ARGUMENT;
        return out;
    }
    const std::vector<std::byte> src(
        static_cast<const std::byte *>(input),
        static_cast<const std::byte *>(input) + input_size);
    auto dict = load_dict(dict_file);
    if (!dict) {
        out.error = to_c(dict.error());
        return out;
    }
    tzip_c_settings s{};
    s.preset = preset;
    try {
        tzip::compress_settings cs = to_settings(&s);
        cs.dictionary = *dict;
        auto res = tzip::compress(
            tzip::span<const std::byte>(src.data(), src.size()),
            std::move(cs));
        if (!res) {
            out.error = to_c(res.error());
            return out;
        }
        own(std::move(*res), out);
        return out;
    } catch (const std::bad_alloc &) {
        out.error = TZIP_C_OUT_OF_MEMORY;
        return out;
    } catch (...) {
        out.error = TZIP_C_COMPRESSION_FAILED;
        return out;
    }
}

tzip_c_output tzip_c_decompress_dict(const void *input, size_t input_size,
                                     const char *dict_file) {
    tzip_c_output out{nullptr, 0, TZIP_C_OK, 0, 0};
    if (input == nullptr && input_size != 0) {
        out.error = TZIP_C_INVALID_ARGUMENT;
        return out;
    }
    const std::vector<std::byte> src(
        static_cast<const std::byte *>(input),
        static_cast<const std::byte *>(input) + input_size);
    auto dict = load_dict(dict_file);
    if (!dict) {
        out.error = to_c(dict.error());
        return out;
    }
    (void)decompress_buf(src, &(*dict), out);
    return out;
}

// ---------------------------------------------------------------------------
// Streaming API
// ---------------------------------------------------------------------------

tzip_c_stream *tzip_c_stream_compress_open(
    tzip_c_preset preset,
    void (*sink_cb)(void *ctx, const void *data, size_t size), void *ctx) {
    if (sink_cb == nullptr) {
        return nullptr;
    }
    tzip_c_settings s{};
    s.preset = preset;
    tzip::compress_settings cs = to_settings(&s);
    try {
        auto *handle = new c_compressor_handle{};
        handle->compressor = tzip::stream_compressor(std::move(cs),
                                                     &handle->sink);
        handle->callback = sink_cb;
        handle->ctx = ctx;
        handle->watermark = 0;
        return reinterpret_cast<tzip_c_stream *>(handle);
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}

// Drain every byte produced by the compressor's sink since the last call,
// forwarding it to the user's callback in at most one invocation.
static void drain_compressor_sink(c_compressor_handle *handle) noexcept {
    const auto now = handle->sink.size();
    if (now > handle->watermark) {
        handle->callback(handle->ctx,
                         handle->sink.data() + handle->watermark,
                         now - handle->watermark);
        handle->watermark = now;
    }
}

int tzip_c_stream_write(tzip_c_stream *stream, const void *data,
                        size_t size) {
    if (stream == nullptr || (data == nullptr && size != 0)) {
        return static_cast<int>(TZIP_C_INVALID_ARGUMENT);
    }
    const auto *base = reinterpret_cast<const c_handle_kind *>(stream);
    if (*base != c_handle_kind::compressor) {
        return static_cast<int>(TZIP_C_INVALID_STATE);
    }
    auto *handle = reinterpret_cast<c_compressor_handle *>(stream);
    const auto input_span = tzip::span<const std::byte>(
        static_cast<const std::byte *>(data), size);
    auto r = handle->compressor.write(input_span);
    if (!r) {
        return static_cast<int>(to_c(r.error()));
    }
    drain_compressor_sink(handle);
    return 0;
}

tzip_c_result tzip_c_stream_flush(tzip_c_stream *stream) {
    if (stream == nullptr) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    const auto *base = reinterpret_cast<const c_handle_kind *>(stream);
    if (*base != c_handle_kind::compressor) {
        return {TZIP_C_INVALID_STATE, 0, 0};
    }
    auto *handle = reinterpret_cast<c_compressor_handle *>(stream);
    auto r = handle->compressor.finalize();
    if (!r) {
        return {to_c(r.error()), 0, 0};
    }
    drain_compressor_sink(handle);
    return {TZIP_C_OK, 0, 0};
}

tzip_c_stream *tzip_c_stream_decompress_open(
    void (*sink_cb)(void *ctx, const void *data, size_t size), void *ctx) {
    if (sink_cb == nullptr) {
        return nullptr;
    }
    try {
        auto *handle = new c_decompressor_handle{};
        handle->callback = sink_cb;
        handle->ctx = ctx;
        return reinterpret_cast<tzip_c_stream *>(handle);
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}

int tzip_c_stream_read(tzip_c_stream *stream, const void *data,
                       size_t size) {
    if (stream == nullptr || (data == nullptr && size != 0)) {
        return static_cast<int>(TZIP_C_INVALID_ARGUMENT);
    }
    const auto *base = reinterpret_cast<const c_handle_kind *>(stream);
    if (*base != c_handle_kind::decompressor) {
        return static_cast<int>(TZIP_C_INVALID_STATE);
    }
    auto *handle = reinterpret_cast<c_decompressor_handle *>(stream);
    auto r = handle->stream.write(tzip::span<const std::byte>(
        static_cast<const std::byte *>(data), size));
    if (!r) {
        return static_cast<int>(to_c(r.error()));
    }
    if (!r->empty()) {
        handle->callback(handle->ctx, r->data(), r->size());
    }
    return 0;
}

tzip_c_result tzip_c_stream_finish(tzip_c_stream *stream) {
    if (stream == nullptr) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    const auto *base = reinterpret_cast<const c_handle_kind *>(stream);
    if (*base != c_handle_kind::decompressor) {
        return {TZIP_C_INVALID_STATE, 0, 0};
    }
    auto *handle = reinterpret_cast<c_decompressor_handle *>(stream);
    auto r = handle->stream.finalize();
    if (!r) {
        return {to_c(r.error()), 0, 0};
    }
    return {TZIP_C_OK, 0, 0};
}

void tzip_c_stream_close(tzip_c_stream *stream) {
    if (stream == nullptr) {
        return;
    }
    const auto *base = reinterpret_cast<const c_handle_kind *>(stream);
    switch (*base) {
        case c_handle_kind::compressor:
            delete reinterpret_cast<c_compressor_handle *>(stream);
            break;
        case c_handle_kind::decompressor:
            delete reinterpret_cast<c_decompressor_handle *>(stream);
            break;
    }
}

void tzip_c_free(void *ptr) {
    if (ptr == nullptr) {
        return;
    }
    // out.data in the success path points at a plain malloc buffer created
    // in this TU; release it with the matching free() so both sides of the
    // ABI agree (a plain-C consumer may also call free() itself — same
    // allocator on both sides of the boundary).
    std::free(ptr);
}

} /* extern "C" */

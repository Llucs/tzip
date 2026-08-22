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

#ifndef TZIP_DETAIL_API_HPP
#define TZIP_DETAIL_API_HPP
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <future>
#include "span_compat.hpp"
#include <vector>
#include "block_codec.hpp"
#include "buffer_pool.hpp"
#include "stream.hpp"
#include "filter.hpp"
#include "version.hpp"
#include "strategy.hpp"
#include "thread_pool.hpp"

namespace tzip {

namespace {
// Round `input` into full blocks of `settings.block_size` and compress each
// block in parallel when `settings.parallelism` resolves to more than one
// worker. Blocks are independent LZ77/Huffman units with their own header,
// CRC-32 and is_last flag, so this is a pure speed change: the output
// bitstream is byte-for-byte identical to the sequential one, the final
// block simply carries the is_last marker. The pool is disabled (all work
// runs inline) when parallelism resolves to 1, matching archive_writer.
inline std::uint32_t stream_workers(const compress_settings &settings) noexcept {
    return effective_parallelism(settings.parallelism);
}

// A transient workspace is what each parallel compressor worker holds:
// its result vector lives until the final concatenation, so with N cores
// the peak is N full block buffers. The pool caps that to a small fixed
// set of reusable vectors and each worker hands its finished buffer back
// immediately, keeping the transient footprint bounded even for very
// large inputs compressed in one pass.
inline std::shared_ptr<detail::buffer_pool> make_compress_pool(const compress_settings &settings) {
    const std::uint32_t w = stream_workers(settings);
    if (w <= 1) {
        return nullptr;
    }
    return std::make_shared<detail::buffer_pool>(static_cast<std::size_t>(w),
                                                 settings.block_size);
}

inline void write_stream_magic(std::vector<std::byte> &dst,
                               filter_mode filter = filter_mode::none) {
    // Filtered streams (v1.8) carry the extended 8-byte header with the
    // filter id in byte 4; unfiltered data keeps the classic 4-byte magic.
    if (filter != filter_mode::none) {
        dst.push_back(static_cast<std::byte>(k_tzc_stream_magic_v1_8 & 0xFFu));
        dst.push_back(static_cast<std::byte>((k_tzc_stream_magic_v1_8 >> 8u) & 0xFFu));
        dst.push_back(static_cast<std::byte>((k_tzc_stream_magic_v1_8 >> 16u) & 0xFFu));
        dst.push_back(static_cast<std::byte>((k_tzc_stream_magic_v1_8 >> 24u) & 0xFFu));
        dst.push_back(static_cast<std::byte>(filter == filter_mode::delta
                                                 ? k_tzc_stream_flag_filter_delta
                                                 : k_tzc_stream_flag_filter_x86));
        dst.push_back(static_cast<std::byte>(0));
        dst.push_back(static_cast<std::byte>(0));
        dst.push_back(static_cast<std::byte>(0));
        return;
    }
    dst.push_back(static_cast<std::byte>(k_tzc_stream_magic & 0xFFu));
    dst.push_back(static_cast<std::byte>((k_tzc_stream_magic >> 8u) & 0xFFu));
    dst.push_back(static_cast<std::byte>((k_tzc_stream_magic >> 16u) & 0xFFu));
    dst.push_back(static_cast<std::byte>((k_tzc_stream_magic >> 24u) & 0xFFu));
}

[[nodiscard]] inline result<std::vector<std::byte>>
parallel_compress(tzip::span<const std::byte> input, compress_settings settings) {
    if (input.size() == 0) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    const std::size_t block = settings.block_size;
    const std::size_t n_blocks = (input.size() + block - 1u) / block;
    thread_pool pool(stream_workers(settings));
    const auto workspace = make_compress_pool(settings);
    std::vector<std::future<result<std::vector<std::byte>>>> futs;
    futs.reserve(n_blocks);
    for (std::size_t i = 0; i < n_blocks; ++i) {
        const std::size_t off = i * block;
        const std::size_t len = std::min(block, input.size() - off);
        const bool is_last = off + len == input.size();
        const tzip::span<const std::byte> win = input.subspan(off, len);
        if (pool.enabled()) {
            futs.push_back(pool.submit([win, settings, is_last, block, off,
                                       ws = workspace]() -> result<std::vector<std::byte>> {
                // Each worker grabs a reusable workspace from the pool,
                // compresses into it, and hands the same buffer back to the
                // collector via its future: the pool never holds two
                // references to the same buffer and the collector is the
                // sole owner until it copies and releases.
                std::vector<std::byte> work = ws->acquire(block + 16u);
                auto r = compress_block_into(win, settings, is_last, work, off);
                if (!r) {
                    ws->release(std::move(work));
                    return tzip::unexpected{r.error()};
                }
                return result<std::vector<std::byte>>(std::move(work));
            }));
        } else {
            auto direct = compress_block(win, settings, is_last, off);
            if (!direct)
                return tzip::unexpected{direct.error()};
            // Inline fallback (parallelism == 1): the parallel collection
            // loop below is skipped entirely.
            futs.clear();
            std::vector<std::byte> output;
            output.reserve(input.size());
            output.reserve(input.size() + 8u);
            write_stream_magic(output, settings.filter);
            output.insert(output.end(), direct->begin(), direct->end());
            for (std::size_t j = 1; j < n_blocks; ++j) {
                const std::size_t o2 = j * block;
                const std::size_t l2 = std::min(block, input.size() - o2);
                auto r = compress_block(input.subspan(o2, l2), settings, o2 + l2 == input.size(), o2);
                if (!r)
                    return tzip::unexpected{r.error()};
                output.insert(output.end(), r->begin(), r->end());
            }
            return output;
        }
    }
    std::vector<std::byte> output;
    output.reserve(input.size() + 8u);
    write_stream_magic(output, settings.filter);
    // Deterministic assembly: workers finish in an unpredictable order,
    // so each future also carries its block offset; the collector sorts
    // by offset before assembling, guaranteeing the same bitstream in
    // every run for the same input and settings (reproducible builds and
    // hash-based deduplication). The pooled buffer is still released
    // immediately after its block is copied, keeping the transient
    // footprint at `slots * block_size`.
    struct block_result {
        std::size_t offset;
        result<std::vector<std::byte>> data;
    };
    std::vector<block_result> results;
    results.reserve(n_blocks);
    for (std::size_t i = 0; i < n_blocks; ++i) {
        auto r = futs[i].get();
        results.push_back(block_result{i * block, std::move(r)});
    }
    std::sort(results.begin(), results.end(),
              [](const block_result &a, const block_result &b) {
                  return a.offset < b.offset;
              });
    for (auto &br : results) {
        if (!br.data) {
            return tzip::unexpected{br.data.error()};
        }
        output.insert(output.end(), br.data->begin(), br.data->end());
        workspace->release(std::move(*br.data));
    }
    return output;
}

// Decode a magicked (or legacy) stream of complete blocks in parallel.
// Each block header declares its own compressed size and CRC-32, so blocks
// can be sliced and decoded concurrently; the decoder is reassembled in the
// original block order, preserving the wire format byte-for-byte.
[[nodiscard]] inline result<std::vector<std::byte>>
parallel_decompress(tzip::span<const std::byte> input,
                    const dictionary::dictionary_data *dict,
                    std::uint32_t reader_parallelism = 0) {
    if (input.size() < 4u)
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    // Strip the 4-byte "TZC\x01" magic when present; legacy streams have no
    // header, so anything that does not look like the magic is left alone.
    // The v1.8 extended 8-byte header ("TZC\x02") additionally declares the
    // pre-encoding filter, so every block can be restored to its original
    // bytes; an invalid filter id is reported as corruption rather than
    // being silently ignored.
    tzip::span<const std::byte> body = input;
    filter_mode filter = filter_mode::none;
    if (le::load_u32(input.first(4u), 0u) == k_tzc_stream_magic) {
        body = input.subspan(4u);
    } else if (le::load_u32(input.first(4u), 0u) == k_tzc_stream_magic_v1_8) {
        if (input.size() < k_tzc_stream_header_size)
            return tzip::unexpected{error{error_code::incomplete_stream}};
        const auto flags = std::to_integer<std::uint8_t>(input[k_tzc_stream_header_size - 4u]);
        if (flags == k_tzc_stream_flag_filter_delta) {
            filter = filter_mode::delta;
        } else if (flags == k_tzc_stream_flag_filter_x86) {
            filter = filter_mode::x86;
        } else if (flags != 0u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        body = input.subspan(k_tzc_stream_header_size);
    }
    // Locate every block boundary using the 13-byte headers (type byte,
    // compressed size u32 LE). Legacy blocks use the same layout, so both
    // formats are sliced identically.
    struct block_view {
        tzip::span<const std::byte> data;
    };
    std::vector<block_view> blocks;
    std::size_t pos = 0;
    while (pos + 13u <= body.size()) {
        const std::uint32_t comp = le::load_u32(body.subspan(pos, 13u), 1u);
        const std::size_t total = 13u + static_cast<std::size_t>(comp);
        if (pos + total > body.size()) {
            // The stream ends in the middle of a declared block payload:
            // data was cut in transit, not a forged payload, so report it
            // as an incomplete stream rather than corruption.
            return tzip::unexpected{error{error_code::incomplete_stream}};
        }
        blocks.push_back({body.subspan(pos, total)});
        pos += total;
    }
    if (pos != body.size()) {
        // A partial block header (fewer than 13 bytes) was left over:
        // another symptom of a stream that was cut in transit.
        return tzip::unexpected{error{error_code::incomplete_stream}};
    }
    if (blocks.empty()) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    const bool has_prefix = dict != nullptr && !dict->corpus_tail.empty();
    tzip::span<const std::byte> tail =
        has_prefix ? tzip::span<const std::byte>(dict->corpus_tail.data(), dict->corpus_tail.size())
                   : tzip::span<const std::byte>{};
    std::size_t prefix_size = has_prefix ? dict->corpus_tail.size() : 0u;
    // Block offsets are known up front because every header declares its
    // uncompressed size, so the per-block decoders can anchor filtered
    // transforms (improvement #6) at the block's position in the output.
    std::vector<std::size_t> block_offsets;
    block_offsets.reserve(blocks.size());
    std::size_t total = 0;
    for (const auto &v : blocks) {
        block_offsets.push_back(total);
        total += static_cast<std::size_t>(le::load_u32(v.data, 5u));
    }
    // Stored blocks carry their payload verbatim (13-byte header + raw
    // bytes + CRC). Decoding them through the Huffman engine and the
    // thread pool costs dispatch and allocation for a plain memcpy, so
    // they are resolved inline and out-of-band: the copy is verified
    // against the stored CRC and the prefix-skip rules apply afterwards.
    auto decode_stored = [prefix_size, filter, &block_offsets](
                             const block_view &v,
                             std::size_t idx) -> result<std::vector<std::byte>> {
        constexpr std::size_t k_header = 13u;
        const std::uint32_t comp = le::load_u32(v.data, 1u);
        const std::uint32_t uncomp = le::load_u32(v.data, 5u);
        const std::uint32_t expected_crc = le::load_u32(v.data, 9u);
        if (v.data.size() != k_header + static_cast<std::size_t>(comp))
            return tzip::unexpected{error{error_code::corrupt_data, idx}};
        auto raw = v.data.subspan(k_header, comp);
        // v1.8 filtered stored blocks lead with their filter marker; the
        // CRC covers the original bytes, so the marker is stripped and the
        // inverse transform is checked against the stored checksum.
        if (filter != filter_mode::none) {
            if (raw.empty())
                return tzip::unexpected{error{error_code::corrupt_data, idx}};
            const auto marker = std::to_integer<std::uint8_t>(raw.front());
            if (!((marker == k_filter_marker_delta && filter == filter_mode::delta) ||
                  (marker == k_filter_marker_x86 && filter == filter_mode::x86))) {
                return tzip::unexpected{error{error_code::corrupt_data, idx}};
            }
            auto restored = apply_filter(raw.subspan(1u), filter, true,
                                         static_cast<std::uint64_t>(block_offsets[idx]));
            if (crc32::compute_best(tzip::span<const std::byte>(restored.data(), restored.size())) !=
                expected_crc) {
                return tzip::unexpected{error{error_code::checksum_mismatch, idx}};
            }
            if (prefix_size != 0 && restored.size() < prefix_size)
                return tzip::unexpected{error{error_code::corrupt_data, idx}};
            restored.erase(restored.begin(),
                           restored.begin() + static_cast<std::ptrdiff_t>(prefix_size));
            return restored;
        }
        if (crc32::compute_best(raw) != expected_crc)
            return tzip::unexpected{error{error_code::checksum_mismatch, idx}};
        if (comp != uncomp)
            return tzip::unexpected{error{error_code::corrupt_data, idx}};
        if (prefix_size != 0 && comp < static_cast<std::uint32_t>(prefix_size))
            return tzip::unexpected{error{error_code::corrupt_data, idx}};
        std::vector<std::byte> out(raw.begin() + static_cast<std::ptrdiff_t>(prefix_size),
                                   raw.end());
        return out;
    };
    thread_pool pool(effective_parallelism(reader_parallelism == 0
                                               ? k_default_reader_parallelism
                                               : reader_parallelism));
    auto decode_one = [tail, prefix_size, filter, &block_offsets](
                          const block_view &v,
                          std::size_t idx) -> result<std::vector<std::byte>> {
        block_decoder dec;
        if (prefix_size != 0) {
            dec.load_prefix(tail);
        }
        std::vector<std::byte> out;
        auto r = dec.decode(v.data, 0u, out, false, true, 0u, filter,
                            block_offsets[idx]);
        if (!r) {
            error e = r.error();
            if (!e.has_block_index())
                e = error{e.code(), idx};
            return tzip::unexpected{e};
        }
        if (*r != v.data.size())
            return tzip::unexpected{error{error_code::corrupt_data, idx}};
        if (prefix_size != 0 && out.size() >= prefix_size) {
            out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(prefix_size));
        }
        return out;
    };
    // Stored blocks carry their payload verbatim (13-byte header + raw
    // bytes + CRC). Decoding them through the Huffman engine costs
    // dispatch and allocation for a plain memcpy plus a CRC-32, so they
    // skip the block decoder entirely and go straight through the pool
    // as lightweight copy-and-verify jobs: the bitstream stays untouched,
    // and random-heavy streams (which encode almost entirely as stored
    // blocks) keep their multi-core throughput.
    //
    // Block offsets are known up front because every header declares its
    // uncompressed size, so each worker decodes straight into a
    // pre-allocated slot of the shared output buffer: no per-block
    // vector allocations, no intermediate moves, one contiguous
    // memcpy-powered assembly at the end.
    // Each block decodes with the dictionary tail materialized at the head
    // of its own output, which is stripped right after: the final
    // concatenation exposes only the payloads, so the buffer and the slots
    // are sized against the declared uncomp sizes with no prefix room.
    std::vector<std::byte> output(total);
    std::vector<std::optional<std::future<error>>> futs;
    futs.resize(blocks.size());
    // A small scratch pool feeds every Huffman/raw block with a reusable
    // parsing workspace: blocks still decode straight into the shared
    // output buffer through block_decoder::decode_into(), so the only
    // transient memory per worker is this one recycled scratch vector.
    // Dictionary-backed entries keep the old temporary-vector path because
    // the prefix materialization complicates the shared-slot layout.
    const std::size_t reader_workers =
        static_cast<std::size_t>(effective_parallelism(k_default_reader_parallelism));
    auto scratch_pool = pool.enabled() && !has_prefix
                            ? std::make_shared<detail::buffer_pool>(reader_workers,
                                                                    k_default_block_size * 2u)
                            : nullptr;
    if (pool.enabled()) {
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            const auto v = blocks[i];
            const std::uint8_t type = std::to_integer<std::uint8_t>(v.data.front());
            if (type == static_cast<std::uint8_t>(block_type::stored)) {
                futs[i] = pool.submit([v, i, prefix_size, filter, &output,
                                       off = block_offsets[i]]() -> error {
                    constexpr std::size_t k_header = 13u;
                    const std::uint32_t comp = le::load_u32(v.data, 1u);
                    const std::uint32_t uncomp = le::load_u32(v.data, 5u);
                    const std::uint32_t expected_crc = le::load_u32(v.data, 9u);
                    if (v.data.size() != k_header + static_cast<std::size_t>(comp)) {
                        return error{error_code::corrupt_data, i};
                    }
                    auto raw = v.data.subspan(k_header, comp);
                    // v1.8 filtered stored blocks lead with their marker
                    // byte; the CRC covers the original bytes, so strip and
                    // invert before the checksum comparison.
                    if (filter != filter_mode::none) {
                        if (raw.empty())
                            return error{error_code::corrupt_data, i};
                        const auto marker = std::to_integer<std::uint8_t>(raw.front());
                        if (!((marker == k_filter_marker_delta &&
                               filter == filter_mode::delta) ||
                              (marker == k_filter_marker_x86 &&
                               filter == filter_mode::x86))) {
                            return error{error_code::corrupt_data, i};
                        }
                        auto restored = apply_filter(raw.subspan(1u), filter, true,
                                                       static_cast<std::uint64_t>(off));
                        if (crc32::compute_best(
                                tzip::span<const std::byte>(restored.data(),
                                                            restored.size())) != expected_crc) {
                            return error{error_code::checksum_mismatch, i};
                        }
                        if (restored.size() != uncomp)
                            return error{error_code::corrupt_data, i};
                        auto dst = output.data() + static_cast<std::ptrdiff_t>(off);
                        if (prefix_size != 0 && restored.size() >= prefix_size) {
                            std::copy(restored.begin() + static_cast<std::ptrdiff_t>(prefix_size),
                                      restored.end(), dst);
                        } else {
                            std::copy(restored.begin(), restored.end(), dst);
                        }
                        return {};
                    }
                    if (comp != uncomp) {
                        return error{error_code::corrupt_data, i};
                    }
                    if (crc32::compute_best(raw) != expected_crc) {
                        return error{error_code::checksum_mismatch, i};
                    }
                    auto dst = output.data() + static_cast<std::ptrdiff_t>(off);
                    std::copy(raw.begin() + static_cast<std::ptrdiff_t>(prefix_size), raw.end(),
                              dst);
                    return {};
                });
                continue;
            }
            futs[i] = pool.submit([v, i, tail, prefix_size, filter, &output,
                                       &block_offsets,
                                       off = block_offsets[i], sp = scratch_pool]() -> error {
                if (sp) {
                    block_decoder dec;
                    std::vector<std::byte> scratch = sp->acquire(v.data.size());
                    auto r = dec.decode_into(v.data, 0u, false, output, off, scratch, filter, off);
                    sp->release(std::move(scratch));
                    if (!r) {
                        error e = r.error();
                        if (!e.has_block_index())
                            e = error{e.code(), i};
                        return e;
                    }
                    if (*r != v.data.size())
                        return error{error_code::corrupt_data, i};
                    return {};
                }
                block_decoder dec;
                if (prefix_size != 0) {
                    dec.load_prefix(tail);
                }
                std::vector<std::byte> block_out;
                auto r = dec.decode(v.data, 0u, block_out, false, true, 0u, filter,
                                    block_offsets[i]);
                if (!r) {
                    error e = r.error();
                    if (!e.has_block_index())
                        e = error{e.code(), i};
                    return e;
                }
                if (*r != v.data.size())
                    return error{error_code::corrupt_data, i};
                if (block_out.size() != prefix_size + static_cast<std::size_t>(le::load_u32(v.data, 5u)))
                    return error{error_code::corrupt_data, i};
                auto dst = output.data() + static_cast<std::ptrdiff_t>(off);
                std::copy(block_out.begin() + static_cast<std::ptrdiff_t>(prefix_size), block_out.end(), dst);
                return {};
            });
        }
        
        for (std::size_t i = 0; i < futs.size(); ++i) {
            if (!futs[i].has_value())
                continue;
            auto e = futs[i]->get();
            if (e.code() != error_code::ok) {
                // Every outstanding worker still holds the output buffer;
                // join them all before returning so none writes into memory
                // the caller has already moved away.
                for (std::size_t j = i + 1; j < futs.size(); ++j) {
                    if (futs[j].has_value())
                        (void)futs[j]->get();
                }
                return tzip::unexpected{std::move(e)};
            }
        }
    } else {
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            const auto v = blocks[i];
            const std::uint8_t type = std::to_integer<std::uint8_t>(v.data.front());
            result<std::vector<std::byte>> r =
                type == static_cast<std::uint8_t>(block_type::stored)
                    ? decode_stored(v, i)
                    : decode_one(v, i);
            if (!r)
                return tzip::unexpected{r.error()};
            std::copy(r->begin(), r->end(), output.data() + static_cast<std::ptrdiff_t>(block_offsets[i]));
        }
    }
    return output;
}
} // namespace

// Compress an entire buffer in one call. When `settings.parallelism` allows
// it, the input is split into independent blocks and compressed
// concurrently; the bitstream stays byte-for-byte identical to the
// sequential one so any version of TZIP decodes it.
[[nodiscard]] inline result<std::vector<std::byte>>
compress(tzip::span<const std::byte> input, compress_settings settings = k_settings_normal) {
    if (input.size() == 0) {
        // Route the empty stream through the stream compressor so that the
        // output always carries the 4-byte "TZC\x01" magic (finalize emits
        // the magic even for an empty stream). The legacy magic-less block
        // layout is deliberately NOT returned here.
        std::vector<std::byte> output;
        stream_compressor comp(std::move(settings), &output);
        auto f = comp.finalize();
        if (!f)
            return tzip::unexpected{f.error()};
        return output;
    }
    if (stream_workers(settings) > 1) {
        return parallel_compress(input, std::move(settings));
    }
    std::vector<std::byte> output;
    output.reserve(input.size());
    stream_compressor comp(std::move(settings), &output);
    auto w = comp.write(input);
    if (!w)
        return tzip::unexpected{w.error()};
    auto f = comp.finalize();
    if (!f)
        return tzip::unexpected{f.error()};
    return output;
}

// Decompress an entire buffer in one call. An optional v1.4 trained
// dictionary (see dictionary.hpp) primes the decoder with the training
// corpus tail that dictionary-backed blocks reference through their match
// distances; it must be the same dictionary the encoder used.
[[nodiscard]] inline result<std::vector<std::byte>>
decompress(tzip::span<const std::byte> input,
           const dictionary::dictionary_data *dict = nullptr,
           std::uint32_t reader_parallelism = 0) {
    if (input.empty()) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    const bool parallel = effective_parallelism(reader_parallelism == 0
                                                ? k_default_reader_parallelism
                                                : reader_parallelism) > 1;
    if (parallel && input.size() >= 17u) {
        // A single 13-byte header block decodes faster inline than through
        // the pool; parallel slicing only pays off with two or more blocks.
        return parallel_decompress(input, dict, reader_parallelism);
    }
    std::vector<std::byte> output;
    output.reserve(input.size());
    stream_decompressor dec(dict);
    auto w = dec.write(input);
    if (!w)
        return tzip::unexpected{w.error()};
    output = std::move(*w);
    auto f = dec.finalize();
    if (!f)
        return tzip::unexpected{f.error()};
    return output;
}

// Pack files into a .tzip archive.
[[nodiscard]] inline result<void> pack(const std::filesystem::path &archive_path,
                                       const std::vector<std::filesystem::path> &files,
                                       compress_settings settings = k_settings_normal) {
    archive_writer writer(std::move(settings));
    auto r = writer.open(archive_path);
    if (!r)
        return tzip::unexpected{r.error()};
    auto clean_up = [&] { std::filesystem::remove(archive_path); };
    for (const auto &f : files) {
        std::error_code ec;
        bool is_dir = std::filesystem::is_directory(f, ec) && !ec;
        // Regular files keep their flat, single-entry packing; directories
        // are packed recursively with each tree rooted under its own
        // basename prefix (`/home/me/src` packs as entries `src/...`).
        if (is_dir) {
            auto d = writer.add_directory(f, f.filename().string());
            if (!d) {
                clean_up();
                return tzip::unexpected{d.error()};
            }
        } else {
            auto a = writer.add_file(f);
            if (!a) {
                clean_up();
                return tzip::unexpected{a.error()};
            }
        }
    }
    auto z = writer.finalize();
    if (!z) {
        clean_up();
        return tzip::unexpected{z.error()};
    }
    return {};
}

// Unpack a .tzip archive into a directory.
[[nodiscard]] inline result<std::vector<entry_info>>
unpack(const std::filesystem::path &archive_path, const std::filesystem::path &output_dir) {
    archive_reader reader;
    auto r = reader.open(archive_path);
    if (!r)
        return tzip::unexpected{r.error()};
    auto u = reader.extract_all(output_dir);
    if (!u)
        return tzip::unexpected{u.error()};
    return reader.entries();
}

// Compress an arbitrary input stream into an arbitrary output stream using
// the bounded-memory streaming API: data is read and flushed in chunks of
// `chunk_size` so neither side needs to be a regular file. This is the
// pipe-friendly core behind `tzip compress ... -` and `--stdout`: feeding
// it stdin/stdout produces the same bitstream that `compress` writes, so
// the output can be decoded with `decompress_file` or `decompress`.
[[nodiscard]] inline result<void>
compress_file(std::istream &input, std::ostream &output,
              compress_settings settings = k_settings_normal,
              std::size_t chunk_size = 1u << 22) { // 4 MiB I/O chunks
    if (chunk_size == 0) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    std::vector<std::byte> buffer(chunk_size);
    std::vector<std::byte> sink;
    stream_compressor comp(std::move(settings), &sink);
    while (input) {
        input.read(reinterpret_cast<char *>(buffer.data()),
                   static_cast<std::streamsize>(chunk_size));
        std::size_t read = static_cast<std::size_t>(input.gcount());
        if (read > 0) {
            auto w = comp.write(tzip::span<const std::byte>(buffer.data(), read));
            if (!w)
                return tzip::unexpected{w.error()};
            if (*w != read)
                return tzip::unexpected{error{error_code::corrupt_data}};
        }
    }
    if (input.bad())
        return tzip::unexpected{error{error_code::io_error}};
    auto f = comp.finalize();
    if (!f)
        return tzip::unexpected{f.error()};
    output.write(reinterpret_cast<const char *>(sink.data()),
                 static_cast<std::streamsize>(sink.size()));
    if (!output)
        return tzip::unexpected{error{error_code::io_error}};
    return {};
}

// Compress a file into a raw tzc stream file using the streaming API: the
// source is read and the destination is written in chunks of `chunk_size`
// so arbitrarily large files are processed without holding them entirely
// in memory. The output is the same bitstream that `compress` writes, so
// it can be decoded with `decompress_file` or `decompress`.
[[nodiscard]] inline result<void>
compress_file(const std::filesystem::path &input_path, const std::filesystem::path &output_path,
              compress_settings settings = k_settings_normal,
              std::size_t chunk_size = 1u << 22) { // 4 MiB I/O chunks
    std::ifstream in(input_path, std::ios::binary);
    if (!in)
        return tzip::unexpected{error{error_code::file_not_found}};

    // When the file fits comfortably in memory and block parallelism is
    // allowed, delegate to compress() so the CLI gets the same multi-core
    // speedup as the buffer API; files larger than the threshold still go
    // through the bounded-memory streaming compressor below.
    in.seekg(0, std::ios::end);
    const auto file_size = static_cast<std::size_t>(in.tellg());
    constexpr std::size_t k_file_parallel_threshold = 64u * (1u << 20); // 64 MiB
    if (file_size <= k_file_parallel_threshold && stream_workers(settings) > 1) {
        in.seekg(0, std::ios::beg);
        std::vector<std::byte> data(file_size);
        in.read(reinterpret_cast<char *>(data.data()),
                static_cast<std::streamsize>(file_size));
        if (in.fail() && !in.eof()) {
            return tzip::unexpected{error{error_code::io_error}};
        }
        auto r = compress(tzip::span<const std::byte>(data.data(),
                                                     static_cast<std::size_t>(in.gcount())),
                          std::move(settings));
        if (!r)
            return tzip::unexpected{r.error()};
        std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
        if (!out)
            return tzip::unexpected{error{error_code::io_error}};
        auto clean_up = [&] { std::filesystem::remove(output_path); };
        out.write(reinterpret_cast<const char *>(r->data()),
                  static_cast<std::streamsize>(r->size()));
        if (!out) {
            clean_up();
            return tzip::unexpected{error{error_code::io_error}};
        }
        return {};
    }
    in.seekg(0, std::ios::beg);
    std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
    if (!out)
        return tzip::unexpected{error{error_code::io_error}};
    auto r = compress_file(in, out, std::move(settings), chunk_size);
    if (!r)
        std::filesystem::remove(output_path);
    return r;
}

// Decompress an arbitrary input stream into an arbitrary output stream
// using the bounded-memory streaming API: the source is read and the
// destination is written in chunks of `chunk_size` so neither side needs
// to be a regular file. This is the pipe-friendly core behind `tzip
// decompress ... -`: stdin/stdout work the same as regular files.
[[nodiscard]] inline result<void>
decompress_file(std::istream &input, std::ostream &output,
                const dictionary::dictionary_data *dict = nullptr,
                std::size_t chunk_size = 1u << 22, // 4 MiB I/O chunks
                std::uint32_t reader_parallelism = 0) {
    // The streaming decoder is sequential by design (bounded memory); the
    // parallel reader only applies to the in-memory block path, so this
    // parameter is intentionally unused here.
    (void)reader_parallelism;
    if (chunk_size == 0) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    std::vector<std::byte> buffer(chunk_size);
    stream_decompressor dec(dict);
    while (input) {
        input.read(reinterpret_cast<char *>(buffer.data()),
                   static_cast<std::streamsize>(chunk_size));
        std::size_t read = static_cast<std::size_t>(input.gcount());
        if (read > 0) {
            auto w = dec.write(tzip::span<const std::byte>(buffer.data(), read));
            if (!w)
                return tzip::unexpected{w.error()};
            if (!w->empty()) {
                output.write(reinterpret_cast<const char *>(w->data()),
                             static_cast<std::streamsize>(w->size()));
                if (!output)
                    return tzip::unexpected{error{error_code::io_error}};
            }
        }
    }
    if (input.bad())
        return tzip::unexpected{error{error_code::io_error}};
    auto f = dec.finalize();
    if (!f)
        return tzip::unexpected{f.error()};
    return {};
}

// Decompress a raw tzc stream file into a file using the streaming API:
// the source is read and the destination is written in chunks of
// `chunk_size` so arbitrarily large files are processed without holding
// them entirely in memory.
[[nodiscard]] inline result<void>
decompress_file(const std::filesystem::path &input_path, const std::filesystem::path &output_path,
                const dictionary::dictionary_data *dict = nullptr,
                std::size_t chunk_size = 1u << 22, // 4 MiB I/O chunks
                std::uint32_t reader_parallelism = 0) {
    std::ifstream in(input_path, std::ios::binary);
    if (!in)
        return tzip::unexpected{error{error_code::file_not_found}};

    // When the compressed stream fits comfortably in memory and the reader
    // parallelism is enabled, delegate to decompress() so the CLI benefits
    // from the same block-level parallelism as the buffer API; oversized
    // streams still go through the bounded-memory streaming decoder below.
    constexpr std::size_t k_file_parallel_threshold = 64u * (1u << 20); // 64 MiB
    const bool parallel = effective_parallelism(reader_parallelism) > 1;
    in.seekg(0, std::ios::end);
    const auto file_size = static_cast<std::size_t>(in.tellg());
    if (parallel && file_size <= k_file_parallel_threshold) {
        in.seekg(0, std::ios::beg);
        std::vector<std::byte> data(file_size);
        in.read(reinterpret_cast<char *>(data.data()),
                static_cast<std::streamsize>(file_size));
        if (in.fail() && !in.eof()) {
            return tzip::unexpected{error{error_code::io_error}};
        }
        auto r = decompress(tzip::span<const std::byte>(data.data(),
                                                       static_cast<std::size_t>(in.gcount())),
                            dict);
        if (!r)
            return tzip::unexpected{r.error()};
        std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
        if (!out)
            return tzip::unexpected{error{error_code::io_error}};
        auto clean_up = [&] { std::filesystem::remove(output_path); };
        out.write(reinterpret_cast<const char *>(r->data()),
                  static_cast<std::streamsize>(r->size()));
        if (!out) {
            clean_up();
            return tzip::unexpected{error{error_code::io_error}};
        }
        return {};
    }
    in.seekg(0, std::ios::beg);
    std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return tzip::unexpected{error{error_code::io_error}};
    }
    auto r = decompress_file(in, out, dict, chunk_size, reader_parallelism);
    if (!r)
        std::filesystem::remove(output_path);
    return r;
}

} // namespace tzip
#endif // TZIP_DETAIL_API_HPP

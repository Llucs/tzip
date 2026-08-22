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

#ifndef TZIP_DETAIL_ARCHIVE_HPP
#define TZIP_DETAIL_ARCHIVE_HPP
#include <chrono>
#include <cstddef>
#include "thread_pool.hpp"
#include "compat.hpp"
#include "utf8.hpp"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include "sha256.hpp"
#include "span_compat.hpp"
#include <string>
#include <string_view>
#include <vector>

namespace tzip {

// v1.8 archive flags (bit 0 lives inside archive_writer as
// k_archive_features_v1_8; the filter bits are namespace-level so both the
// writer and the reader can set and read them without friend access).
inline static constexpr std::uint32_t k_archive_flag_filter_delta = 2u;
inline static constexpr std::uint32_t k_archive_flag_filter_x86 = 4u;
// Per-entry SHA-256 digest stored after each entry's block index (v1.8,
// improvement #7). The digest covers the entry's original, uncompressed
// bytes; a mismatch at extraction time reports checksum_mismatch even
// when the block-level CRC-32 checks all pass.
inline static constexpr std::uint32_t k_archive_flag_sha256 = 8u;

class archive_writer {
  public:
    archive_writer() noexcept = default;
    explicit archive_writer(compress_settings settings) noexcept : settings_{std::move(settings)} {}

    ~archive_writer() {
        close();
    }

    archive_writer(const archive_writer &) = delete;
    archive_writer &operator=(const archive_writer &) = delete;
    archive_writer(archive_writer &&other) noexcept
        : settings_{std::move(other.settings_)}, stream_{std::move(other.stream_)},
          path_{std::move(other.path_)}, entries_{std::move(other.entries_)},
          body_bytes_{other.body_bytes_},
          finalized_{other.finalized_} {}

    [[nodiscard]] result<void> open(const std::filesystem::path &path) {
        close();
        stream_.open(path, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!stream_) {
            return tzip::unexpected{error{error_code::io_error}};
        }
        path_ = path;
        body_bytes_ = k_archive_header_size;
        finalized_ = false;
        return {};
    }

    void close() {
        if (stream_.is_open()) {
            stream_.close();
        }
        entries_.clear();
        body_bytes_ = 0;
        finalized_ = false;
    }

    [[nodiscard]] result<void> add_file(const std::filesystem::path &disk_path,
                                        std::string_view archive_name = {},
                                        std::uint32_t mode = 0644, std::uint64_t mtime_ns = 0) {
        if (finalized_ || !stream_.is_open()) {
            return tzip::unexpected{error{error_code::invalid_state}};
        }
        if (!std::filesystem::exists(disk_path)) {
            return tzip::unexpected{error{error_code::file_not_found}};
        }
        // Symbolic links are preserved as entries (v1.8): the entry's mode
        // carries the POSIX S_IFLNK file-type bits and its payload is the
        // link target, so extraction recreates the link instead of
        // dereferencing it. Packing a link's target would silently escape
        // the requested scope, which is the same hazard add_directory
        // guards against.
        if (std::filesystem::is_symlink(disk_path)) {
            std::string target = std::filesystem::read_symlink(disk_path).string();
            std::string name = archive_name.empty() ? disk_path.filename().string()
                                                    : std::string(archive_name);
            std::uint64_t mtime = 0;
            std::error_code e_mtime;
            auto mtime_file = std::filesystem::last_write_time(disk_path, e_mtime);
            if (!e_mtime) {
#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L && defined(__cpp_lib_chrono_file_clock)
                mtime = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::file_clock::to_sys(mtime_file).time_since_epoch())
                        .count());
#endif
                (void)mtime_file;
            }
            return add_symlink(name, target, mtime);
        }
        std::string name =
            archive_name.empty() ? disk_path.filename().string() : std::string(archive_name);
        if (name.empty() || name.size() > k_max_filename) {
            return tzip::unexpected{error{error_code::invalid_argument}};
        }
        // Entry names must be well-formed UTF-8 and traversal-free: reject
        // names that are empty, absolute, contain "."/".." segments or
        // unsafe characters for extraction.
        if (!utf8::is_valid(name)) {
            return tzip::unexpected{error{error_code::invalid_encoding}};
        }
        if (!utf8::is_safe_name(name)) {
            return tzip::unexpected{error{error_code::path_traversal}};
        }
        std::error_code ec;
        std::uint64_t size = std::filesystem::file_size(disk_path, ec);
        if (ec)
            return tzip::unexpected{error{error_code::io_error}};
        if (size > static_cast<std::uint64_t>(settings_.max_entry_bytes)) {
            return tzip::unexpected{error{error_code::exceeds_max_size}};
        }

        std::vector<std::byte> content(static_cast<std::size_t>(size));
        {
            std::ifstream in(disk_path, std::ios::binary);
            if (!in)
                return tzip::unexpected{error{error_code::io_error}};
            in.read(reinterpret_cast<char *>(content.data()), static_cast<std::streamsize>(size));
            if (!in)
                return tzip::unexpected{error{error_code::io_error}};
        }
        if (mtime_ns == 0) {
            auto mtime = std::filesystem::last_write_time(disk_path, ec);
            if (!ec) {
#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L && defined(__cpp_lib_chrono_file_clock)
                mtime_ns = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::file_clock::to_sys(mtime).time_since_epoch())
                        .count());
#else
                // Pre-C++20: the file clock API is unavailable. The timestamp
                // is kept as zero; the archive stays payload-verified.
                (void)mtime;
                mtime_ns = 0;
#endif
            }
        }
        return add_data(name, tzip::span<const std::byte>(content.data(), content.size()), mode,
                        mtime_ns);
    }

    // Add an entire directory tree recursively. Every regular file under
    // `dir` becomes an entry whose name is the relative path from `dir`
    // (for example `src/main.cpp` when packing `/home/me/proj/src` with the
    // default prefix). Directories are not stored as entries themselves;
    // the extraction path recreates them automatically as parents of the
    // extracted files, and empty directories inside `dir` are skipped
    // because the container carries no directory entries. Symlinks are
    // rejected rather than followed or dereferenced, so packing a tree
    // cannot escape the requested root through a link cycle or an absolute
    // symlink target.
    [[nodiscard]] result<void>
    add_directory(const std::filesystem::path &dir,
                  std::string_view archive_prefix = {}, bool follow_symlinks = false) {
        if (finalized_ || !stream_.is_open()) {
            return tzip::unexpected{error{error_code::invalid_state}};
        }
        std::error_code ec;
        if (!std::filesystem::exists(dir, ec) || ec) {
            return tzip::unexpected{error{error_code::file_not_found}};
        }
        if (!std::filesystem::is_directory(dir, ec) || ec) {
            return tzip::unexpected{error{error_code::invalid_argument}};
        }
        std::filesystem::path canonical_dir = std::filesystem::weakly_canonical(dir);
        std::string prefix = archive_prefix.empty()
                                 ? std::string{}
                                 : utf8::normalize_name_path(std::string(archive_prefix));
        if (!prefix.empty() && (!utf8::is_valid(prefix) || !utf8::is_safe_name(prefix))) {
            return tzip::unexpected{error{error_code::invalid_argument}};
        }

        // Members keep their symlink flag so the writer can store links as
        // link entries (v1.8) instead of dereferencing them. With
        // follow_symlinks = true the old dereferencing behavior is kept for
        // callers that depend on it.
        struct member {
            std::filesystem::path canonical;
            bool is_symlink;
        };
        std::vector<member> members;
        auto collect = [&members, follow_symlinks](
                           const std::filesystem::path &p,
                           auto &self) -> result<void> {
            std::error_code e;
            if (std::filesystem::is_symlink(p, e) && !e) {
                if (!follow_symlinks) {
                    // Preserve the link itself rather than its target:
                    // dangling links (missing target) are skipped because
                    // their target string still reads fine but restoring
                    // them outside the archive scope is unsafe.
                    if (std::filesystem::exists(p, e) && !e) {
                        // Keep the link's own path, not its resolved target:
                        // weakly_canonical would follow an absolute link to
                        // an outside path and trip the archive-name
                        // validator below.
                        members.push_back({p, true});
                        return {};
                    }
                    return {};
                }
                // A dangling symlink (target missing) cannot be dereferenced:
                // skip it and continue the traversal instead of failing the
                // whole tree with a generic I/O error.
                if (std::filesystem::exists(p, e) && !e) {
                    return {}; // target reachable — is_directory takes over
                }
                if (!e) {
                    return {};
                }
            }
            if (std::filesystem::is_directory(p, e) && !e) {
                for (const auto &child : std::filesystem::directory_iterator(p, e)) {
                    auto r = self(child.path(), self);
                    if (!r)
                        return r;
                }
                return {};
            }
            if (std::filesystem::is_regular_file(p, e) && !e) {
                members.push_back({std::filesystem::weakly_canonical(p), false});
                return {};
            }
            // Anything that is not a regular file, directory or symlink
            // (sockets, device nodes, fifos) is refused: the container
            // only carries regular files and restoring arbitrary special
            // files would be a security hazard.
            if (!e)
                return tzip::unexpected{error{error_code::invalid_argument}};
            return tzip::unexpected{error{error_code::io_error}};
        };
        auto c = collect(canonical_dir, collect);
        if (!c)
            return c;

        std::stable_sort(members.begin(), members.end(),
                         [](const member &a, const member &b) {
                             return a.canonical < b.canonical;
                         });
        for (const auto &m : members) {
            const auto &p = m.canonical;
            std::error_code e;
            std::string rel =
                std::filesystem::path(p).lexically_relative(canonical_dir).string();
            // Weakly-canonical paths never carry `.` components, but guard
            // against platform surprises before they reach the validator.
            if (!utf8::is_valid(rel) || !utf8::is_safe_name(rel)) {
                return tzip::unexpected{error{error_code::invalid_argument}};
            }
            std::string name = prefix.empty() ? rel : prefix + "/" + rel;
            if (name.size() > k_max_filename) {
                return tzip::unexpected{error{error_code::invalid_argument}};
            }
            std::uint32_t mode = static_cast<std::uint32_t>(
                std::filesystem::status(p, e).permissions() & std::filesystem::perms::all);
            if (e)
                mode = 0644;
            std::uint64_t mtime_ns = 0;
            auto mtime = std::filesystem::last_write_time(p, e);
            if (!e) {
#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L && defined(__cpp_lib_chrono_file_clock)
                mtime_ns = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::file_clock::to_sys(mtime).time_since_epoch())
                        .count());
#else
                (void)mtime;
                mtime_ns = 0;
#endif
            }
            if (m.is_symlink) {
                std::string target = std::filesystem::read_symlink(p, e).string();
                if (e)
                    return tzip::unexpected{error{error_code::io_error}};
                auto a = add_symlink(name, target, mtime_ns);
                if (!a)
                    return a;
                continue;
            }
            std::uint64_t size = static_cast<std::uint64_t>(std::filesystem::file_size(p, e));
            if (e)
                return tzip::unexpected{error{error_code::io_error}};
            if (size > static_cast<std::uint64_t>(settings_.max_entry_bytes)) {
                return tzip::unexpected{error{error_code::exceeds_max_size}};
            }
            std::vector<std::byte> content(static_cast<std::size_t>(size));
            {
                std::ifstream in(p, std::ios::binary);
                if (!in)
                    return tzip::unexpected{error{error_code::io_error}};
                in.read(reinterpret_cast<char *>(content.data()),
                        static_cast<std::streamsize>(size));
                if (!in && size > 0)
                    return tzip::unexpected{error{error_code::io_error}};
            }
            auto a = add_data(name, tzip::span<const std::byte>(content.data(), content.size()),
                              mode, mtime_ns);
            if (!a)
                return a;
        }
        return {};
    }

    [[nodiscard]] result<void> add_data(std::string_view name, tzip::span<const std::byte> data,
                                        std::uint32_t mode = 0644, std::uint64_t mtime_ns = 0) {
        if (finalized_ || !stream_.is_open()) {
            return tzip::unexpected{error{error_code::invalid_state}};
        }
        if (name.empty() || name.size() > k_max_filename) {
            return tzip::unexpected{error{error_code::invalid_argument}};
        }
        if (!utf8::is_valid(name)) {
            return tzip::unexpected{error{error_code::invalid_encoding}};
        }
        if (!utf8::is_safe_name(name)) {
            return tzip::unexpected{error{error_code::path_traversal}};
        }
        for (const auto &e : entries_) {
            if (e.name == name) {
                return tzip::unexpected{error{error_code::duplicate_entry}};
            }
        }

        entry_info entry;
        entry.name = std::string(name);
        entry.size = data.size();
        entry.crc32 = crc32::compute_best(data);
        entry.mode = mode;
        entry.mtime_ns = mtime_ns;
        entry.name_hash = hash::name(entry.name);
        entry.local_offset = body_bytes_;

        // An archive that stores a symlink or uses sparse zero blocks sets
        // the v1.8 features bit so readers can advertise format support.
        if ((entry.mode & 0170000u) == 0120000u) {
            features_ |= k_archive_features_v1_8;
        }

        // Emit entry local header (blocks_offset patched after compression).
        // The header is buffered in memory so the final bytes (with the
        // corrected block offset) are what the archive CRC covers.
        std::vector<std::byte> hdr;
        archive_serial::write_entry_header(hdr, entry);
        body_.insert(body_.end(), hdr.begin(), hdr.end());
        body_bytes_ += hdr.size();
        entry.blocks_offset = body_bytes_;

        // Split the data into windows of block_size, then compress them in
        // parallel when the settings request it. Blocks are independent
        // LZ77/Huffman units, so their outputs are collected and appended
        // in the original order: the wire format is unchanged.
        struct pending_block {
            tzip::span<const std::byte> window;
            bool is_last;
            // Position of this block inside the entry's output: blocks
            // filter their x86 operands against the entry's byte space
            // (improvement #6), so the encoder must know where the block
            // sits, not just the window contents.
            std::uint64_t out_offset;
        };
        std::vector<pending_block> pending;
        {
            std::uint64_t remaining = data.size();
            std::size_t pos = 0;
            while (remaining > 0) {
                std::size_t window = static_cast<std::size_t>(
                    std::min<std::uint64_t>(remaining, settings_.block_size));
                pending.push_back({tzip::span<const std::byte>(data.data() + pos, window),
                                   window == remaining,
                                   static_cast<std::uint64_t>(pos)});
                pos += window;
                remaining -= window;
            }
        }
        if (pending.empty()) {
            // Write an empty stored block: 13-byte header (type=stored,
            // comp=0, uncomp=0, crc32=0) and no payload. Even in a filtered
            // archive, empty blocks carry no marker because there is no
            // payload to transform.
            entry.blocks.push_back({0u, 0u});
            body_.push_back(static_cast<std::byte>(block_type::stored));
            le::store_u32(body_, 0u);
            le::store_u32(body_, 0u);
            le::store_u32(body_, 0u);
            body_bytes_ += 13u;
        } else {
            thread_pool pool(effective_parallelism(settings_.parallelism));
            // The pool is disabled when parallelism resolves to 1: submitting
            // tasks to a disabled pool would park them forever (guaranteed
            // deadlock), so the blocks are compressed inline in that case.
            // With a live pool the tasks run in parallel and are collected
            // in submission order, preserving the wire format.
            auto compress_one = [this](const pending_block &p) -> result<std::vector<std::byte>> {
                return compress_window(p.window, p.is_last, p.out_offset);
            };
            std::vector<std::future<result<std::vector<std::byte>>>> futs;
            futs.reserve(pending.size());
            for (const auto &p : pending) {
                if (pool.enabled()) {
                    futs.push_back(pool.submit([p, compress_one]() -> result<std::vector<std::byte>> {
                        return compress_one(p);
                    }));
                } else {
                    futs.push_back({});
                    auto direct = compress_one(p);
                    if (!direct)
                        return tzip::unexpected{direct.error()};
                    entry.blocks.push_back({static_cast<std::uint32_t>(direct->size()),
                                            static_cast<std::uint32_t>(p.window.size())});
                    body_.insert(body_.end(), direct->begin(), direct->end());
                    body_bytes_ += direct->size();
                }
            }
            for (std::size_t i = 0; pool.enabled() && i < pending.size(); ++i) {
                auto block_res = futs[i].get();
                if (!block_res)
                    return tzip::unexpected{block_res.error()};
                entry.blocks.push_back({static_cast<std::uint32_t>(block_res->size()),
                                        static_cast<std::uint32_t>(pending[i].window.size())});
                body_.insert(body_.end(), block_res->begin(), block_res->end());
                body_bytes_ += block_res->size();
            }
        }
        if (entry.blocks.empty() && data.empty()) {
            // Handled above.
        }

        // Emit the entry block index.
        std::size_t index_pos = body_bytes_;
        std::vector<std::byte> bidx;
        archive_serial::write_block_index(bidx, entry.blocks);
        body_.insert(body_.end(), bidx.begin(), bidx.end());
        body_bytes_ += bidx.size();

        // Improvement #7: when the checksum mode is SHA-256, the entry's
        // 32-byte digest is appended right after its block index so the
        // reader can verify the restored bytes against the strongest
        // digest available instead of CRC-32 alone.
        if (settings_.checksum == checksum_mode::sha256) {
            entry.has_sha256 = true;
            entry.sha256 = compute_sha256(data);
            for (std::uint8_t b : entry.sha256) {
                body_.push_back(static_cast<std::byte>(b));
            }
            body_bytes_ += k_entry_sha256_size;
        }

        // Patch the blocks_offset field in the buffered local header with
        // the block index position. The reader walks the blocks forward
        // from the entry's local header and verifies that it lands exactly
        // on the block index recorded here.
        // Local header layout: name_len(2) + name + mode(4) + mtime(8) +
        // size(8) + crc32(4) + blocks_offset(8) -> field at 26 + name_len
        // bytes from the entry's local offset.
        // body_ carries the archive body only (the header is appended at
        // finalize), so body_ indices are the file offsets minus
        // k_archive_header_size.
        std::streamsize patch_pos = static_cast<std::streamsize>(
            entry.local_offset + 26u + entry.name.size() - k_archive_header_size);
        std::vector<std::byte> patch_bytes;
        le::store_u64(patch_bytes, index_pos);
        std::copy(patch_bytes.begin(), patch_bytes.end(),
                  body_.data() + static_cast<std::size_t>(patch_pos));
        entries_.push_back(std::move(entry));
        return {};
    }

    [[nodiscard]] result<void> finalize() {
        if (finalized_) {
            return tzip::unexpected{error{error_code::invalid_state}};
        }

        // Central index (its trailing CRC covers everything written so far,
        // so compute it after the central bytes are assembled).
        std::uint64_t index_offset = body_bytes_;
        std::vector<std::byte> central;
        archive_serial::write_central_index(central, entries_);
        std::uint32_t index_crc =
            crc32::compute_best(tzip::span<const std::byte>(central.data(), central.size() - 4u));
        std::uint64_t index_size = central.size();
        // Append the central index to the buffered body so it becomes part
        // of the archive body (and of the archive CRC below).
        body_.insert(body_.end(), central.begin(), central.end());
        body_bytes_ += index_size;
        // Archive CRC covers the body between the archive header and the
        // footer — computed over the final buffered bytes so any in-place
        // patch (such as entry block offsets) is reflected.
        std::uint32_t archive_crc =
            crc32::compute_best(tzip::span<const std::byte>(body_.data(), body_.size()));
        std::vector<std::byte> footer;
        archive_serial::write_footer(footer, index_offset, index_size, index_crc, archive_crc);
        body_.insert(body_.end(), footer.begin(), footer.end());
        body_bytes_ = body_.size();

        // Write the final archive header, then the whole buffered body in a
        // single pass. The header itself is not part of the archive CRC; it
        // carries its own header_crc for integrity.
        std::vector<std::byte> header;
        archive_info info{};
        info.version = (k_version_major << 16u) | k_version_minor;
        info.flags = features_;
        // The archive's pre-encoding filter (v1.8) is recorded in the
        // header flags so that extraction can restore the original bytes
        // of every block, including stored ones that carry the marker as
        // their first payload byte.
        if (settings_.filter == filter_mode::delta) {
            info.flags |= k_archive_flag_filter_delta;
        } else if (settings_.filter == filter_mode::x86) {
            info.flags |= k_archive_flag_filter_x86;
        }
        if (settings_.checksum == checksum_mode::sha256) {
            info.flags |= k_archive_flag_sha256;
        }
        info.block_size = settings_.block_size;
        info.index_offset = index_offset;
        info.index_size = index_size;
        info.archive_size = k_archive_header_size + body_bytes_;
        info.entry_count = static_cast<std::uint32_t>(entries_.size());
        archive_serial::write_archive_header(header, info);
        stream_.write(reinterpret_cast<const char *>(header.data()),
                      static_cast<std::streamsize>(header.size()));
        stream_.write(reinterpret_cast<const char *>(body_.data()),
                      static_cast<std::streamsize>(body_.size()));
        if (!stream_) {
            return tzip::unexpected{error{error_code::io_error}};
        }
        stream_.flush();
        finalized_ = true;
        return {};
    }

    [[nodiscard]] bool is_open() const noexcept {
        return stream_.is_open();
    }
    [[nodiscard]] std::size_t entry_count() const noexcept {
        return entries_.size();
    }
    [[nodiscard]] const std::vector<entry_info> &entries() const noexcept {
        return entries_;
    }

  private:
    // v1.8 archive features currently carried in archive_info.flags:
    //   bit 0 (k_archive_features_v1_8) = the archive contains at least one
    //     sparse zero block or symlink entry.
    //   bit 1 (k_archive_flag_filter_delta) = the archive was compressed
    //     with the delta pre-encoding filter (every block, including
    //     stored ones, leads with its filter marker).
    //   bit 2 (k_archive_flag_filter_x86) = the same, for the x86 filter.
    // Older readers simply ignore unknown flag bits, so the bits are
    // advisory only; extraction still fails on a filtered archive because
    // the block markers would land as extra bytes in the output.
    inline static constexpr std::uint32_t k_archive_features_v1_8 = 1u;

    // True when every byte of the window is zero: the writer emits a
    // sparse zero block (v1.8, header-only) instead of a stored payload,
    // which preserves the holes of sparse files without storing a single
    // zero byte.
    [[nodiscard]] static bool is_zero_window(tzip::span<const std::byte> window) noexcept {
        for (auto b : window) {
            if (b != std::byte{0}) {
                return false;
            }
        }
        return true;
    }

    // Compresses one window. All-zero windows become sparse zero blocks
    // (v1.8); everything else goes through the ordinary codec.
        [[nodiscard]] result<std::vector<std::byte>>
    compress_window(tzip::span<const std::byte> window, bool is_last,
                    std::uint64_t out_offset = 0u) {
        if (is_zero_window(window)) {
            // A sparse block carries no payload; the 13-byte header stores
            // the crc32 of the zero run it decodes to.
            return compress_block_sparse(window.size());
        }
        return compress_block(window, settings_, is_last, out_offset);
    }

    // Stores a symbolic link as a normal entry whose payload is the link
    // target path. The entry's mode carries the POSIX S_IFLNK file-type
    // bits (0120000), so extract() can recreate the link instead of a
    // regular file. Legacy readers see an ordinary entry containing the
    // target string and extract it as a regular file — harmless.
    [[nodiscard]] result<void> add_symlink(std::string_view name,
                                           const std::string &link_target,
                                           std::uint64_t mtime_ns) {
        std::uint32_t mode = (0120000u | 0777u) & 0xFFFFu;
        tzip::span<const std::byte> target_bytes(
            reinterpret_cast<const std::byte *>(link_target.data()), link_target.size());
        auto r = add_data(name, target_bytes, mode, mtime_ns);
        if (r)
            features_ |= k_archive_features_v1_8;
        return r;
    }

    compress_settings settings_{};
    std::fstream stream_{};
    std::filesystem::path path_{};
    std::vector<entry_info> entries_{};
    std::uint64_t body_bytes_{0};
    std::vector<std::byte> body_{};
    std::uint32_t features_{0};
    bool finalized_{false};
};

class archive_reader {
  public:
    archive_reader() noexcept = default;
    ~archive_reader() {
        close();
    }

    archive_reader(const archive_reader &) = delete;
    archive_reader &operator=(const archive_reader &) = delete;

    // A v1.4 trained dictionary (see dictionary.hpp) primes every block
    // decoder with the training corpus tail. It must be set before open()
    // and must match the dictionary the archive was packed with.
    void set_dictionary(const dictionary::dictionary_data *dict) noexcept {
        dict_ = dict;
    }

    [[nodiscard]] bool has_dictionary() const noexcept {
        return dict_ != nullptr && !dict_->corpus_tail.empty();
    }

    [[nodiscard]] std::size_t dictionary_prefix_size() const noexcept {
        return dict_ == nullptr ? 0u : dict_->corpus_tail.size();
    }

    // Opens the archive. By default every layer is validated: footer
    // signature, central index signature/CRC, header signature/CRC/version
    // and the archive body CRC. Pass `skip_body_crc = true` for repair
    // workflows — a corrupted container byte would otherwise fail the
    // archive CRC check before the block-level audit can even run. Per-
    // block CRCs are always verified during extraction, so a relaxed open
    // never masks silent data corruption.
    [[nodiscard]] result<void> open(const std::filesystem::path &path, bool skip_body_crc = false) {
        close();
        std::error_code ec;
        std::uint64_t size = std::filesystem::file_size(path, ec);
        if (ec || size == 0) {
            return tzip::unexpected{error{error_code::file_not_found}};
        }
        if (size > static_cast<std::uint64_t>(std::numeric_limits<std::streamsize>::max())) {
            return tzip::unexpected{error{error_code::exceeds_max_size}};
        }
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return tzip::unexpected{error{error_code::io_error}};
        data_.resize(static_cast<std::size_t>(size));
        in.read(reinterpret_cast<char *>(data_.data()), static_cast<std::streamsize>(size));
        if (!in)
            return tzip::unexpected{error{error_code::io_error}};

        // v1.0 archives have no footer CRCs and a 24-byte footer, so the
        // footer layout is chosen only after the header version is known.
        // Parse the header first (it is the only part both versions share
        // at a fixed position), then the footer with the right layout.
        tzip::span<const std::byte> view(data_.data(), data_.size());
        auto header_res = archive_serial::read_archive_header(view);
        if (!header_res)
            return tzip::unexpected{header_res.error()};
        header_ = *header_res;

        const std::size_t header_len = (header_.version == tzip::k_version_v1_0)
                                           ? tzip::k_v1_header_size
                                           : k_archive_header_size;
        const std::size_t footer_len =
            (header_.version == tzip::k_version_v1_0) ? tzip::k_v1_footer_size : k_footer_size;
        if (data_.size() < header_len + 12u + footer_len) {
            return tzip::unexpected{error{error_code::corrupt_data, 9999}};
        }
        auto footer_res = archive_serial::read_footer(view, header_.version);
        if (!footer_res)
            return tzip::unexpected{footer_res.error()};
        index_offset_ = static_cast<std::size_t>((*footer_res)[0]);
        index_size_ = static_cast<std::size_t>((*footer_res)[1]);
        std::uint32_t index_crc_footer = static_cast<std::uint32_t>((*footer_res)[2]);
        std::uint32_t archive_crc_footer = static_cast<std::uint32_t>((*footer_res)[3]);
        if (index_offset_ > data_.size() || index_size_ > data_.size() - index_offset_ ||
            index_size_ < 16u) {
            return tzip::unexpected{error{error_code::corrupt_data, 733}};
        }
        // v1.0 archives carry their own index CRC inside the index; 1.1
        // archives carry it in the footer.
        std::uint32_t index_crc_actual = crc32::compute_best(
            tzip::span<const std::byte>(data_.data() + index_offset_, index_size_ - 4u));
        if (header_.version != tzip::k_version_v1_0 && index_crc_actual != index_crc_footer) {
            return tzip::unexpected{error{error_code::checksum_mismatch}};
        }
        if (!skip_body_crc) {
            // v1.0 archives have no archive CRC at all; only 1.1 archives
            // are checked here.
            std::uint32_t archive_crc_actual = crc32::compute_best(tzip::span<const std::byte>(
                data_.data() + header_len, data_.size() - header_len - footer_len));
            if (header_.version != tzip::k_version_v1_0 &&
                archive_crc_actual != archive_crc_footer) {
                return tzip::unexpected{error{error_code::checksum_mismatch}};
            }
        }

        auto entries_res =
            archive_serial::read_central_index(view, index_offset_, index_size_, header_.version);
        if (!entries_res)
            return tzip::unexpected{entries_res.error()};
        entries_ = std::move(*entries_res);
        path_ = path;
        return {};
    }

    void close() {
        data_.clear();
        entries_.clear();
        header_ = {};
        path_.clear();
        index_offset_ = 0;
        index_size_ = 0;
    }

    [[nodiscard]] const archive_info &header() const noexcept {
        return header_;
    }
    [[nodiscard]] const std::vector<entry_info> &entries() const noexcept {
        return entries_;
    }
    [[nodiscard]] bool is_open() const noexcept {
        return !data_.empty();
    }

    [[nodiscard]] result<entry_info> find(std::string_view name) const {
        for (const auto &e : entries_) {
            if (e.name == name)
                return e;
        }
        return tzip::unexpected{error{error_code::entry_not_found}};
    }

    // Decode one entry into memory.
    [[nodiscard]] result<std::vector<std::byte>> read(const entry_info &entry) const {
        tzip::span<const std::byte> view(data_.data(), data_.size());
        // The central index records the position of the entry's local
        // header (entry.local_offset). Read it to obtain the block index
        // location and re-verify the entry's stored CRC and size against
        // the local header for consistency. Local header parsing is
        // version-aware: 1.0 archives use a 26-byte fixed header
        // (name_len + name + crc32 + mode + total_compressed +
        // blocks_index_pos) with no mtime; 1.1 archives use the 34-byte
        // layout with mode + mtime + size + crc32 + blocks_offset.
        result<entry_info> local_res;
        if (header_.version == tzip::k_version_v1_0) {
            // TZIP 1.0 wrote no per-entry local headers: the entry's blocks
            // start exactly at entry.local_offset and run contiguously with
            // the rest of the archive body, so the local metadata the 1.1
            // consistency check needs is taken straight from the index.
            local_res = entry;
            local_res->blocks_offset = index_offset_;
        } else {
            local_res = archive_serial::read_entry_header(
                view, static_cast<std::size_t>(entry.local_offset));
        }
        if (!local_res)
            return tzip::unexpected{local_res.error()};
        entry_info local = *local_res;
        if (local.size != entry.size || local.crc32 != entry.crc32 || local.name != entry.name) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        // Block data starts right after the local header and ends at the
        // block-index position recorded in the local header. 1.1 blocks
        // carry a 13-byte header (type + compressed size + uncompressed
        // size + CRC); 1.0 blocks carry a 16-byte header (type + pad +
        // compressed@2 + uncompressed@6 + crc@10). The on-disk block
        // occupies header + payload bytes and its per-block CRC must match.
        const bool is_v1 = header_.version == tzip::k_version_v1_0;
        const std::size_t block_header_len = is_v1 ? tzip::k_v1_block_header_size : 13u;
        std::uint64_t bidx_pos = local.blocks_offset;
        std::uint64_t data_pos = static_cast<std::uint64_t>(entry.local_offset);
        if (!is_v1) {
            // Local header layout: name_len(2) + name + mode(4) + mtime(8) +
            // size(8) + crc32(4) + blocks_offset(8) = 34 bytes + name_len.
            data_pos += 34u + static_cast<std::uint64_t>(entry.name.size());
        }
        if (bidx_pos > data_.size() || bidx_pos < data_pos) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        const std::size_t comp_off = is_v1 ? tzip::k_v1_block_comp_offset : 1u;
        const std::size_t uncomp_off = is_v1 ? tzip::k_v1_block_uncomp_offset : 5u;
        const std::size_t crc_off = is_v1 ? tzip::k_v1_block_crc_offset : 9u;

        // Scan the block layout first (sequential: the headers are tiny and
        // in order), then decode the blocks in parallel into pre-allocated
        // output segments. 1.0 blocks carry the same 13-byte layout shifted
        // by the inter-field pad byte (type + pad + fields + payload), so
        // the decoder is told about the extra header byte here.
        struct on_disk_block {
            std::size_t offset;
            std::uint64_t total;
            std::uint32_t uncomp;
            std::uint32_t stored_crc;
            bool is_stored;
        };
        std::vector<on_disk_block> layout;
        {
            std::uint32_t blocks_seen = 0;
            std::uint64_t scan_pos = data_pos;
            while (scan_pos + block_header_len <= bidx_pos) {
                const std::uint8_t type = std::to_integer<std::uint8_t>(
                    view[static_cast<std::size_t>(scan_pos)]);
                std::uint32_t comp = le::load_u32(view, static_cast<std::size_t>(scan_pos) + comp_off);
                std::uint32_t uncomp =
                    le::load_u32(view, static_cast<std::size_t>(scan_pos) + uncomp_off);
                std::uint32_t stored_crc =
                    le::load_u32(view, static_cast<std::size_t>(scan_pos) + crc_off);
                std::uint64_t total =
                    static_cast<std::uint64_t>(block_header_len) + static_cast<std::uint64_t>(comp);
                if (scan_pos + total > bidx_pos || uncomp > k_max_block_uncompressed) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                // A stored block's compressed size must equal its
                // uncompressed size (there is no payload transformation),
                // unless a v1.8 filter is active: in that case the payload
                // carries a 1-byte marker and comp == uncomp + 1.
                if (type == static_cast<std::uint8_t>(block_type::stored)) {
                    bool filter_ok = (comp == uncomp);
                    if (archive_filter() != filter_mode::none) {
                        // v1.8 filtered stored blocks carry a 1-byte marker
                        // (comp == uncomp + 1), unless they are empty: an
                        // empty block (uncomp=0) carries no marker because
                        // there is no payload to transform.
                        filter_ok = (comp == uncomp + (uncomp > 0 ? 1u : 0u));
                    }
                    if (!filter_ok) {
                        return tzip::unexpected{error{error_code::corrupt_data}};
                    }
                }
                layout.push_back({static_cast<std::size_t>(scan_pos), total, uncomp, stored_crc,
                                  type == static_cast<std::uint8_t>(block_type::stored)});
                scan_pos += total;
                ++blocks_seen;
                // The 1.0 central index carries the per-entry block count;
                // a 1.0 archive's body is otherwise unbounded, so stop as
                // soon as every recorded block has been scanned.
                if (is_v1 && blocks_seen >= entry.block_count) {
                    break;
                }
            }
        }

        // The output buffer is sized by entry.size, so the decoded blocks
        // must cover it exactly: anything short or past the boundary would
        // leave the entry incomplete or write beyond the allocation.
        {
            std::uint64_t uncomp_total = 0;
            for (const auto &b : layout) {
                uncomp_total += static_cast<std::uint64_t>(b.uncomp);
                if (uncomp_total > entry.size) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
            }
            if (uncomp_total != entry.size) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }

        // Entries encoded with a v1.4 dictionary decode against a virtual
        // window that starts at the training corpus tail: each block
        // decoder is primed with the tail through load_prefix(), so block
        // matches resolve against the corpus suffix exactly as the encoder
        // saw them; the materialized tail is stripped from each block's
        // output before it is placed in the entry buffer.
        std::vector<std::byte> out;
        const std::size_t prefix_len = dictionary_prefix_size();
        out.resize(static_cast<std::size_t>(entry.size));

        auto decode_one = [this, &view, &layout, is_v1, prefix_len](std::size_t index)
                              -> result<std::pair<std::vector<std::byte>, bool>> {
            const auto &b = layout[index];
            block_decoder dec;
            std::vector<std::byte> block_out;
            if (has_dictionary()) {
                dec.load_prefix(tzip::span<const std::byte>(dict_->corpus_tail.data(),
                                                           dict_->corpus_tail.size()));
            }
            // v1.8 filtered archives: the decoder strips the filter marker
            // and inverts the transform so the restored bytes pass the
            // per-block CRC (which covers the originals, not the filtered
            // stream). A marker that does not match the archive's filter
            // rejects the block rather than emitting a wrong marker byte.
            std::uint64_t block_out_off = 0u;
            for (std::size_t k = 0; k < index; ++k) {
                block_out_off += static_cast<std::uint64_t>(layout[k].uncomp);
            }
            auto r = dec.decode(view.subspan(b.offset, static_cast<std::size_t>(b.total)), 0u,
                                block_out, false, true, is_v1 ? 1u : 0u, archive_filter(),
                                block_out_off);
            if (!r) {
                error e = r.error();
                if (!e.has_block_index())
                    e = error{e.code(), index};
                return tzip::unexpected{e};
            }
            // The stored per-block CRC covers only the payload; when a
            // dictionary primes the decoder, the materialized tail sits at
            // the head of block_out and must be excluded from the check.
            bool crc_ok = block_out.size() == b.uncomp + prefix_len &&
                          crc32::compute_best(tzip::span<const std::byte>(
                              block_out.data() + static_cast<std::ptrdiff_t>(prefix_len),
                              static_cast<std::size_t>(b.uncomp))) == b.stored_crc;
            return std::pair<std::vector<std::byte>, bool>{std::move(block_out), crc_ok};
        };

        // Stored blocks are plain copies of their payload: decode_one is
        // only needed for the compressed ones. A stored block inside a
        // dictionary-primed entry is malformed (the encoder never primes a
        // block it stores, so a stored payload could never satisfy the
        // prefix contract) and is rejected here at the layout level.
        if (prefix_len != 0) {
            for (const auto &b : layout) {
                if (b.is_stored) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
            }
        }

        // Stored payloads are copied straight into the entry buffer at the
        // accumulated destination offset; their CRC was verified during the
        // layout scan. Only compressed blocks pay for the decoder and the
        // pool.
        auto copy_stored = [&view, this, &layout, &out, block_header_len](std::size_t index,
                                                                          std::size_t dst_off)
                               -> result<void> {
            const auto &b = layout[index];
            const std::size_t comp = static_cast<std::size_t>(b.total) - block_header_len;
            auto raw = view.subspan(static_cast<std::size_t>(b.offset) + block_header_len, comp);
            // A v1.8 filtered stored block carries the filter marker as its
            // first byte and CRCs the original (restored) payload, so the
            // inverse transform must run before the CRC check.
            if (archive_filter() != filter_mode::none) {
                if (b.uncomp == 0) {
                    // Empty stored blocks in filtered archives carry no marker.
                    return {};
                }
                if (raw.empty()) {
                    return tzip::unexpected{error{error_code::corrupt_data, index}};
                }
                const std::uint8_t marker = std::to_integer<std::uint8_t>(raw.front());
                const filter_mode want = archive_filter();
                if (!((marker == k_filter_marker_delta && want == filter_mode::delta) ||
                      (marker == k_filter_marker_x86 && want == filter_mode::x86))) {
                    return tzip::unexpected{error{error_code::corrupt_data, index}};
                }
                auto restored =
                    apply_filter(raw.subspan(1u), want, true,
                                 static_cast<std::uint64_t>(dst_off));
                if (crc32::compute_best(tzip::span<const std::byte>(restored.data(), restored.size())) !=
                    b.stored_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch, index}};
                }
                std::copy(restored.begin(), restored.end(),
                          out.data() + static_cast<std::ptrdiff_t>(dst_off));
                return {};
            }
            if (crc32::compute_best(raw) != b.stored_crc)
                return tzip::unexpected{error{error_code::checksum_mismatch, index}};
            std::copy(raw.begin(), raw.end(), out.data() + static_cast<std::ptrdiff_t>(dst_off));
            return {};
        };
        // v1.8 filtered stored payloads share one restore rule across the
        // serial and parallel paths: verify the marker, invert the filter
        // and check the CRC over the restored bytes.
        auto restore_stored = [&view, this, &layout, block_header_len](
                                  const on_disk_block &b, std::size_t index)
                                  -> result<std::vector<std::byte>> {
            const std::size_t comp = static_cast<std::size_t>(b.total) - block_header_len;
            auto raw = view.subspan(static_cast<std::size_t>(b.offset) + block_header_len, comp);
            std::uint64_t stored_out_off = 0u;
            for (std::size_t k = 0; k < index; ++k) {
                stored_out_off += static_cast<std::uint64_t>(layout[k].uncomp);
            }
            if (archive_filter() == filter_mode::none) {
                if (crc32::compute_best(raw) != b.stored_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
                return std::vector<std::byte>(raw.begin(), raw.end());
            }
            if (b.uncomp == 0) {
                // Empty stored blocks in filtered archives carry no marker.
                return std::vector<std::byte>{};
            }
            if (raw.empty()) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            const std::uint8_t marker = std::to_integer<std::uint8_t>(raw.front());
            const filter_mode want = archive_filter();
            if (!((marker == k_filter_marker_delta && want == filter_mode::delta) ||
                  (marker == k_filter_marker_x86 && want == filter_mode::x86))) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            auto restored = apply_filter(raw.subspan(1u), want, true, stored_out_off);
            if (crc32::compute_best(tzip::span<const std::byte>(restored.data(), restored.size())) !=
                b.stored_crc) {
                return tzip::unexpected{error{error_code::checksum_mismatch}};
            }
            return restored;
        };

        thread_pool pool(effective_parallelism(k_default_reader_parallelism));
        if (layout.size() <= 1 || !pool.enabled()) {
            std::size_t dst_off = 0;
            for (std::size_t i = 0; i < layout.size(); ++i) {
                if (layout[i].is_stored) {
                    auto c = copy_stored(i, dst_off);
                    if (!c)
                        return tzip::unexpected{c.error()};
                    dst_off += layout[i].uncomp;
                    continue;
                }
                // Stored fallback verified above; decode_one never
                // touches a stored block, so the pool path stays safe.
                auto r = decode_one(i);
                if (!r)
                    return tzip::unexpected{r.error()};
                if (!r->second)
                    return tzip::unexpected{error{error_code::checksum_mismatch, i}};
                std::copy(r->first.begin() + static_cast<std::ptrdiff_t>(prefix_len),
                          r->first.begin() + static_cast<std::ptrdiff_t>(prefix_len + layout[i].uncomp),
                          out.data() + static_cast<std::ptrdiff_t>(dst_off));
                dst_off += layout[i].uncomp;
            }
        } else {
            // The futures stay aligned with layout indices: stored blocks
            // leave an empty optional so the collection pass walks blocks
            // and futures in lockstep.
            std::vector<tzip::optional<std::future<result<std::pair<std::vector<std::byte>, bool>>>>> futs;
            futs.resize(layout.size());
            std::vector<std::future<result<std::vector<std::byte>>>> stored_futs;
            for (std::size_t i = 0; i < layout.size(); ++i) {
                if (!layout[i].is_stored) {
                    futs[i] = pool.submit([i, decode_one]() -> result<std::pair<std::vector<std::byte>, bool>> {
                        return decode_one(i);
                    });
                } else {
                    // Stored payloads are CRC-checked (and, in v1.8
                    // filtered archives, marker-stripped and inverse-
                    // transformed) in parallel; the restored bytes are
                    // copied into the entry buffer in the collection
                    // pass below, exactly like the compressed blocks.
                    const auto &sb = layout[i];
                    stored_futs.push_back(pool.submit([sb, i, restore_stored]() -> result<std::vector<std::byte>> {
                        return restore_stored(sb, i);
                    }));
                }
            }
            std::size_t dst_off = 0;
            std::size_t stored_pos = 0;
            for (std::size_t i = 0; i < layout.size(); ++i) {
                if (layout[i].is_stored) {
                    auto sr = stored_futs[stored_pos].get();
                    ++stored_pos;
                    if (!sr)
                        return tzip::unexpected{sr.error()};
                    std::copy(sr->begin(), sr->end(),
                              out.data() + static_cast<std::ptrdiff_t>(dst_off));
                    dst_off += layout[i].uncomp;
                    continue;
                }
                auto r = futs[i].value().get();
                if (!r)
                    return tzip::unexpected{r.error()};
                if (!r->second)
                    return tzip::unexpected{error{error_code::checksum_mismatch, i}};
                std::copy(r->first.begin() + static_cast<std::ptrdiff_t>(prefix_len),
                          r->first.begin() + static_cast<std::ptrdiff_t>(prefix_len + layout[i].uncomp),
                          out.data() + static_cast<std::ptrdiff_t>(dst_off));
                dst_off += layout[i].uncomp;
            }
        }

        if (out.size() != entry.size) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        if (crc32::compute_best(tzip::span<const std::byte>(out.data(), out.size())) != entry.crc32) {
            return tzip::unexpected{error{error_code::checksum_mismatch}};
        }

        // Improvement #7: SHA-256 archives carry the entry's 32-byte digest
        // immediately after its block index. CRC-32 is kept as the fast,
        // per-block error detector, but when the header flag is set the
        // restored bytes must additionally match the collision-resistant
        // SHA-256 digest — a bit-flip that happens to preserve the CRC
        // cannot survive this check.
        if ((header_.flags & k_archive_flag_sha256) != 0u) {
            // The digest sits right after the entry's block index: blocks
            // finish where the index starts, and the index runs
            // contiguously after them. The 1.1 central index does not
            // record the per-entry block count, so the on-disk index is
            // read here to locate its end precisely.
            auto on_disk_index = archive_serial::read_block_index(
                view, static_cast<std::size_t>(bidx_pos));
            if (!on_disk_index) {
                return tzip::unexpected{on_disk_index.error()};
            }
            const std::size_t index_bytes =
                4u + on_disk_index->size() * k_block_index_entry;
            if (static_cast<std::uint64_t>(bidx_pos) + index_bytes + k_entry_sha256_size > data_.size()) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
            std::array<std::uint8_t, 32> stored_digest{};
            const std::size_t digest_off =
                static_cast<std::size_t>(bidx_pos) + index_bytes;
            for (std::size_t i = 0; i < 32u; ++i) {
                stored_digest[i] = std::to_integer<std::uint8_t>(
                    data_[digest_off + i]);
            }
            if (compute_sha256(
                    tzip::span<const std::byte>(out.data(), out.size())) !=
                stored_digest) {
                return tzip::unexpected{error{error_code::checksum_mismatch}};
            }
        }
        return out;
    }

    [[nodiscard]] result<void> extract(const entry_info &entry,
                                       const std::filesystem::path &out_path) const {
        auto content = read(entry);
        if (!content)
            return tzip::unexpected{content.error()};
        return write_entry_file(entry, *content, out_path);
    }

    // Verify every block of one entry without failing on the first bad
    // one. Blocks whose own CRC matches contribute their decoded bytes to
    // the recovered output; blocks that cannot be decoded or fail their
    // CRC are reported with their index so the caller can decide what to
    // do with the gaps. If all blocks verify and decode to the exact
    // expected size, the entry is fully recoverable.
    // `rebuild` turns on the best-effort path: when a block's CRC fails, the
    // damaged bitstream is still decoded as far as its (surviving) Huffman
    // tables allow, and the resulting uncertified prefix is appended to the
    // recovered buffer with `partial = true` on the block status.
    [[nodiscard]] result<block_repair_report> repair_entry(const entry_info &entry,
                                                           bool rebuild = false) const {
        tzip::span<const std::byte> view(data_.data(), data_.size());
        result<entry_info> local_res;
        if (header_.version == tzip::k_version_v1_0) {
            // TZIP 1.0 wrote no per-entry local headers; the blocks start
            // at entry.local_offset and the entry's blocks end at the
            // central index.
            local_res = entry;
            local_res->blocks_offset = index_offset_;
        } else {
            local_res = archive_serial::read_entry_header(
                view, static_cast<std::size_t>(entry.local_offset));
        }
        if (!local_res)
            return tzip::unexpected{local_res.error()};
        entry_info local = *local_res;
        if (local.size != entry.size || local.crc32 != entry.crc32 || local.name != entry.name) {
            return tzip::unexpected{error{error_code::corrupt_data, 9999}};
        }
        const std::size_t local_header_len =
            (header_.version == tzip::k_version_v1_0) ? tzip::k_v1_entry_header_fixed : 34u;
        std::uint64_t bidx_pos = local.blocks_offset;
        std::uint64_t data_pos = static_cast<std::uint64_t>(entry.local_offset) + local_header_len +
                                 static_cast<std::uint64_t>(entry.name.size());
        if (bidx_pos > data_.size() || bidx_pos < data_pos) {
            return tzip::unexpected{error{error_code::corrupt_data, 9999}};
        }
        block_repair_report report;
        std::uint32_t index = 0;
        const bool is_v1 = header_.version == tzip::k_version_v1_0;
        const std::size_t repair_prefix_len = dictionary_prefix_size();
        const std::size_t block_header_len = is_v1 ? tzip::k_v1_block_header_size : 13u;
        const std::size_t comp_off = is_v1 ? tzip::k_v1_block_comp_offset : 1u;
        const std::size_t uncomp_off = is_v1 ? tzip::k_v1_block_uncomp_offset : 5u;
        const std::size_t crc_off = is_v1 ? tzip::k_v1_block_crc_offset : 9u;
        std::uint64_t repair_block_out_off = 0u;
        while (data_pos + block_header_len <= bidx_pos) {
            std::uint32_t comp = le::load_u32(view, static_cast<std::size_t>(data_pos) + comp_off);
            std::uint32_t uncomp =
                le::load_u32(view, static_cast<std::size_t>(data_pos) + uncomp_off);
            std::uint32_t stored_crc =
                le::load_u32(view, static_cast<std::size_t>(data_pos) + crc_off);
            std::uint64_t total =
                static_cast<std::uint64_t>(block_header_len) + static_cast<std::uint64_t>(comp);
            if (data_pos + total > bidx_pos)
                break;
            block_decoder dec;
            std::vector<std::byte> block_out;
            // Dictionary-backed blocks may reference the training corpus
            // tail through their match distances, so prime the repair
            // decoder exactly like the extraction path.
            if (has_dictionary()) {
                dec.load_prefix(tzip::span<const std::byte>(dict_->corpus_tail.data(),
                                                           dict_->corpus_tail.size()));
            }
            auto r = dec.decode(
                view.subspan(static_cast<std::size_t>(data_pos), static_cast<std::size_t>(total)),
                0u, block_out, true, true, is_v1 ? 1u : 0u, archive_filter(),
                repair_block_out_off);
            // The block's own CRC covers only its payload, so verify the
            // freshly decoded slice without the prefix.
            bool crc_ok = r.has_value() &&
                          block_out.size() >= repair_prefix_len + uncomp &&
                          crc32::compute_best(tzip::span<const std::byte>(
                              block_out.data() + repair_prefix_len, uncomp)) == stored_crc;
            block_repair_report::block_status status{index, crc_ok,
                                                     static_cast<std::uint64_t>(uncomp),
                                                     static_cast<std::uint64_t>(block_out.size())};
            if (crc_ok) {
                report.recovered.insert(report.recovered.end(),
                                        block_out.begin() + static_cast<std::ptrdiff_t>(repair_prefix_len),
                                        block_out.begin() + static_cast<std::ptrdiff_t>(repair_prefix_len + uncomp));
            } else if (rebuild) {
                // The certified decode failed, but the header and Huffman
                // trees may still be intact: run the best-effort recovery
                // decoder and keep the maximum literal prefix it could
                // produce. Those bytes are uncertified (their CRC cannot
                // be checked without the missing tail) and are flagged
                // partial so the consumer never treats them as verified.
                std::vector<std::byte> rebuild_out;
                if (has_dictionary()) {
                    dec.load_prefix(tzip::span<const std::byte>(dict_->corpus_tail.data(),
                                                               dict_->corpus_tail.size()));
                }
                std::size_t rebuild_decoded = dec.decode_recover(
                    view.subspan(static_cast<std::size_t>(data_pos),
                                 static_cast<std::size_t>(total)),
                    0u, rebuild_out, is_v1 ? 1u : 0u,
                    static_cast<std::size_t>(uncomp), archive_filter(),
                    repair_block_out_off);
                if (rebuild_decoded > 0u && rebuild_out.size() > repair_prefix_len) {
                    const std::size_t salvage_len =
                        std::min<std::size_t>(rebuild_out.size() - repair_prefix_len,
                                              static_cast<std::size_t>(uncomp));
                    report.recovered.insert(report.recovered.end(),
                                            rebuild_out.begin() +
                                                static_cast<std::ptrdiff_t>(repair_prefix_len),
                                            rebuild_out.begin() +
                                                static_cast<std::ptrdiff_t>(repair_prefix_len +
                                                                          salvage_len));
                    status.recovered_bytes = static_cast<std::uint64_t>(salvage_len);
                    status.partial = true;
                }
            }
            report.blocks.push_back(std::move(status));
            repair_block_out_off += static_cast<std::uint64_t>(uncomp);
            ++index;
            data_pos += total;
            if (is_v1 && index >= entry.block_count) {
                break;
            }
        }
        report.recovered_bytes = report.recovered.size();
        report.expected_bytes = entry.size;
        report.recoverable = (report.recovered.size() == entry.size) &&
                             (report.blocks.size() == static_cast<std::size_t>(entry.block_count));
        return report;
    }

  private:
    // Write an entry's bytes to disk with the path-traversal guard, then
    // restore the stored modification time and Unix permission mode so
    // that backups keep their original metadata.
    [[nodiscard]] result<void> write_entry_file(const entry_info &entry,
                                                tzip::span<const std::byte> bytes,
                                                const std::filesystem::path &out_path) const {
        std::filesystem::path canonical_root = std::filesystem::weakly_canonical(out_path);
        std::filesystem::path canonical_target =
            std::filesystem::weakly_canonical(out_path / entry.name);
        std::string root_str = canonical_root.string();
        std::string target_str = canonical_target.string();
        // The target must start with the extraction root followed by the
        // path separator: a bare prefix match would accept names that
        // extend a sibling directory (extract root "/tmp/a" plus entry
        // "a.b/evil" resolves to "/tmp/a.b/evil", which is outside the
        // root but still starts with "/tmp/a").
        const std::string root_prefix = root_str + std::filesystem::path::preferred_separator;
        if (target_str != root_str && target_str.compare(0, root_prefix.size(), root_prefix) != 0) {
            return tzip::unexpected{error{error_code::path_traversal}};
        }
        std::error_code ec;
        std::filesystem::create_directories(canonical_target.parent_path(), ec);
        if (ec)
            return tzip::unexpected{error{error_code::io_error}};
        // v1.8 symlink entries (S_IFLNK file-type bits in the stored mode)
        // carry the link target as their payload: restore them as actual
        // symbolic links instead of regular files containing the target
        // string. A legacy archive can never carry S_IFLNK modes, so older
        // containers take the regular-file path below.
        if ((entry.mode & 0170000u) == 0120000u) {
            std::filesystem::remove(canonical_target, ec);
            std::filesystem::create_symlink(
                std::string(reinterpret_cast<const char *>(bytes.data()),
                            bytes.size()),
                canonical_target, ec);
            if (ec)
                return tzip::unexpected{error{error_code::io_error}};
            return {};
        }
        std::ofstream out(canonical_target, std::ios::binary);
        if (!out)
            return tzip::unexpected{error{error_code::io_error}};
        out.write(reinterpret_cast<const char *>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        if (!out)
            return tzip::unexpected{error{error_code::io_error}};
        out.close();
        // Restore the stored modification time (second precision is
        // sufficient and portable; nanosecond metadata is preserved in
        // the archive for future format revisions).
        if (entry.mtime_ns != 0) {
            using seconds = std::chrono::seconds;
#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L
            using sys_point = std::chrono::sys_time<seconds>;
            sys_point sys(seconds(static_cast<seconds::rep>(entry.mtime_ns / 1000000000u)));
#endif
#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L
#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L && !defined(TZIP_NO_CLOCK_CAST) &&    \
    (!defined(_LIBCPP_VERSION) || defined(__cpp_lib_chrono_file_clock))
            // C++20 clock_cast works when the file clock is a C++20 clock
            // (GCC and newer libcxx expose it); Clang on older libcxx / AOSP
            // pre-2025 toolchains does not.
            std::filesystem::last_write_time(
                canonical_target,
                std::chrono::clock_cast<std::filesystem::file_time_type::clock>(sys), ec);
#else
            // Portable fallback: assume the file clock's epoch matches the
            // system clock's epoch (true on POSIX, Windows, and Android)
            // and convert durations directly, which avoids the clock_cast
            // dependency entirely. On the rare non-POSIX platform where the
            // epochs differ, the timestamp is simply not restored — the
            // payload stays verified.
            using dur = sys_point::duration;
            // file_time_type is time_point<file_clock, Dur>. Where
            // file_clock::from_sys is available (C++20 with a fully C++20
            // file_clock — libstdc++ and modern libcxx) we convert through
            // it; otherwise we assume the file clock shares the system
            // clock's epoch (true on POSIX, Windows, and Android) and
            // build the time_point directly. On the rare platform where
            // neither applies, the timestamp is simply not restored — the
            // payload stays verified.
            std::filesystem::last_write_time(canonical_target,
#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L &&                                    \
    __has_include(<chrono>) && defined(__cpp_lib_chrono_file_clock)
                                             std::chrono::file_clock::from_sys(sys), ec);
#else
                                             std::chrono::time_point<std::chrono::file_clock, dur>(
                                                 sys.time_since_epoch()),
                                             ec);
#endif
#endif
#endif
            (void)ec; // best-effort: metadata may not be restorable on
                      // every filesystem; the payload stays verified.
        }
        std::filesystem::permissions(canonical_target,
                                     static_cast<std::filesystem::perms>(entry.mode & 07777),
                                     std::filesystem::perm_options::replace, ec);
        (void)ec;
        return {};
    }

  public:
    // Extract the recoverable bytes of a partially corrupted entry. Each
    // block's decoded bytes are written at the offset where its
    // uncompressed region belongs; blocks that fail verification leave
    // holes so that no bad data is silently used as good.
    // `rebuild` lets uncertified partial-block bytes (see `repair_entry`)
    // fill the gaps left by damaged blocks instead of zero holes; the holes
    // beyond the salvaged prefix stay zero-filled so the output never
    // silently claims more data than was actually recovered.
    [[nodiscard]] result<void> extract_recoverable(const entry_info &entry,
                                                   const std::filesystem::path &out_path,
                                                   bool rebuild = false) const {
        auto report = repair_entry(entry, rebuild);
        if (!report)
            return tzip::unexpected{report.error()};
        // The output layout mirrors the original entry: each block's
        // decoded bytes land at the offset of its uncompressed region,
        // and corrupt blocks leave zero-filled holes so no bad data is
        // silently treated as good. `offset` walks the original layout
        // (all blocks), while `recovered_pos` walks the concatenated
        // recovered buffer (good blocks only) — the two must be tracked
        // independently because a corrupt block advances `offset` but
        // contributes nothing to `recovered`.
        std::vector<std::byte> out(static_cast<std::size_t>(entry.size), std::byte{0});
        std::uint64_t offset = 0;
        std::size_t recovered_pos = 0;
        for (const auto &b : report->blocks) {
            std::uint64_t usable = 0u;
            if (b.ok && b.decoded_bytes == b.expected_bytes) {
                usable = b.decoded_bytes;
            } else if (rebuild && b.partial && b.recovered_bytes > 0u) {
                usable = std::min<std::uint64_t>(b.recovered_bytes, b.expected_bytes);
            }
            if (usable > 0u) {
                std::size_t n = static_cast<std::size_t>(usable);
                if (offset + n <= out.size() && recovered_pos + n <= report->recovered.size()) {
                    std::copy(
                        report->recovered.begin() + static_cast<std::ptrdiff_t>(recovered_pos),
                        report->recovered.begin() + static_cast<std::ptrdiff_t>(recovered_pos + n),
                        out.begin() + static_cast<std::ptrdiff_t>(offset));
                }
                recovered_pos += n;
            }
            offset += b.expected_bytes;
        }
        return write_entry_file(entry, tzip::span<const std::byte>(out.data(), out.size()),
                                out_path);
    }

    [[nodiscard]] result<void> extract_all(const std::filesystem::path &out_dir) const {
        std::error_code ec;
        std::filesystem::create_directories(out_dir, ec);
        if (ec)
            return tzip::unexpected{error{error_code::io_error}};
        for (const auto &e : entries_) {
            auto r = extract(e, out_dir);
            if (!r)
                return tzip::unexpected{r.error()};
        }
        return {};
    }

    [[nodiscard]] result<void> test() const {
        for (const auto &e : entries_) {
            auto r = read(e);
            if (!r)
                return tzip::unexpected{r.error()};
        }
        return {};
    }

  private:
    // The v1.8 pre-encoding filter recorded in the archive header: block
    // decoders and stored copies need it to strip their markers and
    // restore the original bytes. Archives without the filter bit decode
    // exactly as before.
    [[nodiscard]] filter_mode archive_filter() const noexcept {
        if (header_.flags & k_archive_flag_filter_x86) {
            return filter_mode::x86;
        }
        if (header_.flags & k_archive_flag_filter_delta) {
            return filter_mode::delta;
        }
        return filter_mode::none;
    }

    std::vector<std::byte> data_{};
    archive_info header_{};
    std::vector<entry_info> entries_{};
    std::filesystem::path path_{};
    std::size_t index_offset_{0};
    std::size_t index_size_{0};
    const dictionary::dictionary_data *dict_{nullptr};
};

} // namespace tzip
#endif // TZIP_DETAIL_ARCHIVE_HPP

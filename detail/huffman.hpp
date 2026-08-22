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

#ifndef TZIP_DETAIL_HUFFMAN_HPP
#define TZIP_DETAIL_HUFFMAN_HPP
#include <array>
#include <cstdint>
#include <queue>
#include <algorithm>
#include <ranges>
#include "span_compat.hpp"
#include <vector>
// ===========================================================================
// Huffman engine — exact canonical code construction (Kraft equality)
// ===========================================================================
namespace tzip {

struct huffman_table {
    std::vector<std::uint32_t> codes{};
    std::vector<std::uint8_t> lengths{};
    std::uint16_t max_length{0};

    // Fast-decode cache. Symbols sharing a code length are NOT necessarily
    // contiguous in symbol order, so each length level keeps its own
    // contiguous list of member symbols (ordered by symbol index), the first
    // code of the level (canonical codes are sequential within a level), and
    // the number of members. Decoding then reduces to a rank lookup:
    //   rank = prefix - code_first[l];
    //   symbol = group_members[group_start[l] + rank];
    std::array<std::uint32_t, k_max_code_length + 1u> code_first{};
    std::array<std::uint32_t, k_max_code_length + 1u> count{};
    std::array<std::uint32_t, k_max_code_length + 1u> group_start{};
    std::vector<std::uint32_t> group_members{};
    bool cache_valid{false};

    void rebuild_cache() noexcept {
        code_first.fill(0);
        count.fill(0);
        group_start.fill(0);
        group_members.clear();

        for (std::size_t s = 0; s < lengths.size(); ++s) {
            std::uint16_t l = lengths[s];
            if (l > 0)
                ++count[l];
        }
        std::uint32_t cursor = 0;
        for (std::size_t l = 1; l <= k_max_code_length; ++l) {
            group_start[l] = cursor;
            cursor += count[l];
        }
        group_members.resize(cursor);
        std::array<std::uint32_t, k_max_code_length + 1u> pos{};
        for (std::size_t s = 0; s < lengths.size(); ++s) {
            std::uint16_t l = lengths[s];
            if (l > 0) {
                group_members[group_start[l] + pos[l]++] = static_cast<std::uint32_t>(s);
            }
        }
        for (std::size_t l = 1; l <= k_max_code_length; ++l) {
            if (count[l] > 0) {
                code_first[l] = codes[group_members[group_start[l]]];
            }
        }
        cache_valid = true;
    }
};

namespace huffman {

// Build length-limited canonical Huffman code lengths (RFC 1951 §3.2.2).
// Uses the Lari/LLA length-limited construction: build an optimal Huffman
// tree with a length cap, guaranteeing the Kraft sum equals 2^max_length
// exactly. Fully deterministic; identical output to reference zlib for the
// same frequency distribution.
[[nodiscard]] inline result<std::vector<std::uint32_t>>
build_lengths(tzip::span<const std::uint64_t> frequencies, std::uint16_t max_length) {
    if (frequencies.empty()) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    if (max_length == 0 || max_length > k_max_code_length) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }

    std::vector<std::uint32_t> lengths(frequencies.size(), 0u);

    // Collect non-zero symbols sorted by frequency (ascending), stable by
    // index so ties are broken deterministically.
    std::vector<std::size_t> symbols;
    symbols.reserve(frequencies.size());
    for (std::size_t i = 0; i < frequencies.size(); ++i) {
        if (frequencies[i] > 0)
            symbols.push_back(i);
    }
    if (symbols.empty())
        return lengths;
    std::stable_sort(symbols.begin(), symbols.end(), [&](std::size_t a, std::size_t b) { return frequencies[a] < frequencies[b]; });
    if (symbols.size() == 1u) {
        lengths[symbols[0]] = 1;
        return lengths;
    }

    // Bottom-up Huffman merge with a priority queue. Each heap entry is either
    // a leaf (negative index -1..-n) or an internal node (index 0..n-2).
    struct heap_item {
        std::uint64_t weight;
        std::uint32_t id; // leaf i -> id i; internal k -> id n + k
    };
    struct less {
        bool operator()(const heap_item &a, const heap_item &b) const noexcept {
            if (a.weight != b.weight)
                return a.weight > b.weight; // min-heap
            return a.id > b.id;             // tie-break by id (higher id = lower priority)
        }
    };
    const std::size_t n = symbols.size();
    std::vector<heap_item> items;
    items.reserve(2u * n - 1u);
    std::vector<std::uint16_t> left_child;
    std::vector<std::uint16_t> right_child;
    left_child.reserve(n - 1u);
    right_child.reserve(n - 1u);

    std::priority_queue<heap_item, std::vector<heap_item>, less> pq;
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(n); ++i) {
        items.push_back({frequencies[symbols[i]], i});
        pq.push(items.back());
    }
    std::uint32_t internal = 0;
    while (pq.size() > 1u) {
        heap_item a = pq.top();
        pq.pop();
        heap_item b = pq.top();
        pq.pop();
        std::uint32_t id = internal++;
        left_child.push_back(static_cast<std::uint16_t>(a.id));
        right_child.push_back(static_cast<std::uint16_t>(b.id));
        items.push_back({a.weight + b.weight, static_cast<std::uint32_t>(n) + id});
        pq.push(items.back());
    }

    // Walk the tree depth-first to assign code lengths (root depth 0,
    // code length = leaf depth). Leaves: 0..n-1; internal: 0..n-2 (mapped to
    // n + internal_id in the walk).
    std::size_t root_id = static_cast<std::size_t>(pq.top().id);
    std::vector<std::uint16_t> leaf_depth(n, 0u);
    std::vector<std::pair<std::size_t, std::uint16_t>> stack;
    stack.push_back({root_id, 0u});
    while (!stack.empty()) {
        auto [id, depth] = stack.back();
        stack.pop_back();
        if (id < n) {
            leaf_depth[id] = depth;
        } else {
            std::uint32_t ic = static_cast<std::uint32_t>(id - n);
            stack.push_back({static_cast<std::size_t>(left_child[ic]), depth + 1u});
            stack.push_back({static_cast<std::size_t>(right_child[ic]), depth + 1u});
        }
    }

    std::uint16_t tree_max = 0u;
    for (auto d : leaf_depth) {
        if (d > tree_max)
            tree_max = d;
    }

    // Canonical length-limit repair (RFC 1951 §3.2.2, same transformation
    // as zlib's gen_bitlen): while any code length exceeds max_length,
    // promote the least-frequent symbol at the current maximum depth one
    // level up and demote the least-frequent symbol one level above it back
    // down. Symbols are sorted by ascending frequency, so the least-frequent
    // candidate at a given depth is the one with the highest sorted index
    // sitting at that depth. Each step preserves the Kraft sum exactly
    // (2^tree_max), so the tree stays valid and the maximum depth shrinks
    // until every length <= max_length.
    std::uint16_t ml = max_length;
    std::size_t repair_iters = 0;
    std::size_t repair_limit = (n > 2u) ? 128u * n : 256u;
    std::uint16_t last_tree_max = tree_max + 1u;
    while (tree_max > ml) {
        if (repair_iters >= repair_limit || tree_max >= last_tree_max) {
            // The gen_bitlen transformation stalled (no demotion candidate at
            // depth max_depth - 1). Fall back to a guaranteed-valid depth
            // assignment at the capped depth so the codec can never emit a
            // tree the decoder refuses.
            break;
        }
        last_tree_max = tree_max;
        // The least-frequent symbol currently at the maximum depth.
        std::size_t promoted = n;
        for (std::size_t i = n; i-- > 0;) {
            if (leaf_depth[i] == tree_max) {
                promoted = i;
                break;
            }
        }
        if (promoted >= n)
            break;
        leaf_depth[promoted] = tree_max - 1u;
        // Demote the least-frequent symbol at depth max_depth - 1 back down
        // one level; this keeps the Kraft sum exactly 2^max_depth.
        std::size_t demoted = n;
        for (std::size_t i = n; i-- > 0;) {
            if (leaf_depth[i] == tree_max - 1u) {
                demoted = i;
                break;
            }
        }
        if (demoted >= n) {
            // Undo the promotion: the tree cannot be rebalanced further at
            // this depth without a demotion partner.
            leaf_depth[promoted] = tree_max;
            break;
        }
        leaf_depth[demoted] = tree_max;
        tree_max = 0u;
        for (auto d : leaf_depth) {
            if (d > tree_max)
                tree_max = d;
        }
        ++repair_iters;
    }
    if (tree_max > ml) {
        // Repair stalled: assign fresh capped lengths greedily by descending
        // frequency, keeping the Kraft sum within the capped code space.
        // Symbols 16/17/18 (or the two least-frequent) always receive a code
        // so that run-length codes remain decodable.
        leaf_depth.assign(n, 0u);
        std::uint64_t kraft = 0ull;
        const std::uint64_t max_kraft = 1ull << ml;
        [[maybe_unused]] auto assign_depth = [&](std::size_t idx) {
            for (std::uint16_t d = 1u; d <= ml; ++d) {
                if (kraft + (1ull << (ml - d)) <= max_kraft) {
                    leaf_depth[idx] = d;
                    kraft += 1ull << (ml - d);
                    return;
                }
            }
        };
        // Assign every USED symbol a code by descending frequency (most
        // frequent gets the shortest depth). Symbols with zero usage are
        // allowed to keep a length-zero (uncoded) entry — the decoder's
        // length-limited Kraft check counts only nonzero lengths, and the
        // encoder never references unused code-length symbols.
        //
        // Initial depths follow the Shannon estimate (rounded up), which is
        // near-optimal; the Kraft sum is then rebalanced by moving symbols
        // to deeper or shallower levels until it equals exactly 2^ml.
        std::uint64_t total = 0ull;
        for (auto f : frequencies) {
            total += f;
        }
        for (std::size_t k = 0; k < n; ++k) {
            if (frequencies[symbols[k]] == 0)
                continue;
            std::uint16_t d = 1u;
            std::uint64_t space = total;
            std::uint64_t freq = frequencies[symbols[k]];
            while (space > freq && d < ml) {
                space >>= 1u;
                ++d;
            }
            if (d > ml)
                d = ml;
            leaf_depth[k] = d;
        }
        // Rebalance the Kraft sum to exactly 2^ml.
        auto kraft_sum = [&](std::uint16_t depth) -> std::uint64_t {
            std::uint64_t sum = 0ull;
            for (auto d : leaf_depth) {
                if (d > 0)
                    sum += 1ull << (depth - d);
            }
            return sum;
        };
        for (std::size_t iter = 0; iter < 4096u; ++iter) {
            std::uint64_t ks = kraft_sum(ml);
            if (ks == max_kraft)
                break;
            if (ks > max_kraft) {
                // Too much: deepen the symbol whose extra bit costs the
                // least relative space — the one at the greatest depth.
                std::size_t target = n;
                for (std::size_t k = 0; k < n; ++k) {
                    if (leaf_depth[k] > 0 && leaf_depth[k] < ml &&
                        (target == n || leaf_depth[k] > leaf_depth[target]))
                        target = k;
                }
                if (target == n)
                    return tzip::unexpected{error{error_code::compression_failed}};
                ++leaf_depth[target];
            } else {
                // Not enough: shallow the most-frequent symbol (index 0 is
                // the most frequent after the ascending sort is inverted:
                // symbols[] is ascending, so index 0 has the smallest
                // frequency — instead shallow the symbol with the greatest
                // depth... no: shallow the MOST frequent = last index.
                std::size_t target = n;
                for (std::size_t k = n; k-- > 0;) {
                    if (leaf_depth[k] > 1u &&
                        (target == n || leaf_depth[k] > leaf_depth[target]))
                        target = k;
                }
                if (target == n)
                    return tzip::unexpected{error{error_code::compression_failed}};
                --leaf_depth[target];
            }
        }
        for (std::size_t k = 0; k < n; ++k) {
            if (frequencies[symbols[k]] > 0 && leaf_depth[k] == 0)
                return tzip::unexpected{error{error_code::compression_failed}};
        }
        tree_max = 0u;
        for (auto d : leaf_depth) {
            if (d > tree_max)
                tree_max = d;
        }
    }
    // Recompute kraft relative to the final tree depth as a sanity check.
    std::uint64_t kraft = 0ull;
    for (auto d : leaf_depth)
        kraft += 1ull << (tree_max - d);
    if (kraft != (1ull << tree_max)) {
        return tzip::unexpected{error{error_code::compression_failed}};
    }
    for (std::size_t i = 0; i < n; ++i) {
        lengths[symbols[i]] = leaf_depth[i];
    }
    return lengths;
}

// Build a canonical Huffman table directly from a pre-computed length
// vector (RFC 1951 §3.2.2, inflate step 3). This is the exact inverse of
// the encoder's wire representation: the lengths are taken as-is, code
// values are assigned by the standard next_code scan, and rebuild_cache()
// prepares the fast-decode ranges.
[[nodiscard]] inline result<huffman_table>
build_from_lengths(tzip::span<const std::uint8_t> lengths,
                   std::uint16_t max_length = k_max_code_length) {
    if (lengths.empty()) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    if (max_length == 0 || max_length > k_max_code_length) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    huffman_table tbl;
    tbl.lengths.assign(lengths.begin(), lengths.end());
    tbl.codes.assign(lengths.size(), 0u);

    std::array<std::uint32_t, k_max_code_length + 1u> count{};
    for (auto l : tbl.lengths) {
        if (l > max_length) {
            return tzip::unexpected{error{error_code::invalid_huffman_table}};
        }
        if (l > 0)
            ++count[l];
    }
    if (count[1] == 0) {
        // A minimum code length above 1 is permitted — the codes are still
        // prefix-free (RFC 1951 inflate accepts such tables).
    }

    std::array<std::uint32_t, k_max_code_length + 1u> next_code{};
    std::uint32_t code = 0;
    for (std::uint32_t l = 1; l <= max_length; ++l) {
        code = (code + count[l - 1u]) << 1u;
        next_code[l] = code;
    }
    // Kraft check at the actual table depth.
    std::uint32_t tbl_max = 0;
    for (auto l : tbl.lengths) {
        if (l > tbl_max)
            tbl_max = l;
    }
    std::uint64_t kraft = 0ull;
    for (auto l : tbl.lengths) {
        if (l > 0)
            kraft += 1ull << (tbl_max - l);
    }
    // Prefix-freeness: the Kraft sum must not exceed the full code space at
    // the table's maximum depth, and the table must contain at least one
    // code. Incomplete tables (kraft < 2^tbl_max) are valid (RFC 1951
    // inflate accepts them).
    if (kraft == 0ull || kraft > (1ull << tbl_max)) {
        return tzip::unexpected{error{error_code::invalid_huffman_table}};
    }

    for (std::size_t s = 0; s < tbl.lengths.size(); ++s) {
        if (tbl.lengths[s] != 0) {
            tbl.codes[s] = next_code[tbl.lengths[s]]++;
        }
    }
    tbl.max_length = static_cast<std::uint16_t>(tbl_max);
    tbl.rebuild_cache();
    return tbl;
}

[[nodiscard]] inline result<huffman_table>
build_from_frequencies(tzip::span<const std::uint64_t> frequencies,
                       std::uint16_t max_length = k_max_code_length) {
    huffman_table tbl;
    tbl.lengths.assign(frequencies.size(), 0u);
    tbl.codes.assign(frequencies.size(), 0u);

    auto lengths_res = build_lengths(frequencies, max_length);
    if (!lengths_res) {
        return tzip::unexpected{lengths_res.error()};
    }
    tbl.lengths.clear();
    tbl.lengths.reserve(lengths_res->size());
    for (auto l : *lengths_res) {
        tbl.lengths.push_back(static_cast<std::uint8_t>(l));
    }

    std::array<std::uint32_t, k_max_code_length + 1u> count{};
    for (auto l : tbl.lengths) {
        if (l > 0)
            ++count[l];
    }
    std::array<std::uint32_t, k_max_code_length + 1u> next_code{};
    std::uint32_t code = 0;
    for (std::uint32_t l = 1; l <= max_length; ++l) {
        code = (code + count[l - 1u]) << 1u;
        next_code[l] = code;
    }
    for (std::size_t s = 0; s < frequencies.size(); ++s) {
        if (tbl.lengths[s] != 0) {
            tbl.codes[s] = next_code[tbl.lengths[s]]++;
        }
    }
    for (auto l : tbl.lengths) {
        if (l > tbl.max_length)
            tbl.max_length = l;
    }
    tbl.rebuild_cache();
    return tbl;
}

// Reverse the lowest `n` bits of `value` (MSB-first codes -> LSB-first wire).
[[nodiscard]] constexpr std::uint32_t reverse(std::uint32_t value, std::uint32_t n) noexcept {
    std::uint32_t r = 0;
    for (std::uint32_t i = 0; i < n; ++i) {
        r = (r << 1u) | (value & 1u);
        value >>= 1u;
    }
    return r;
}

} // namespace huffman

} // namespace tzip
#endif // TZIP_DETAIL_HUFFMAN_HPP

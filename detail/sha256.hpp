/*
 * TZIP -- Turbo ZIP
 *
 * header-only SHA-256 digest (improvement #7: optional stronger checksum)
 *
 * FIPS 180-4 reference implementation, zero external dependencies. The
 * output is the 32-byte digest of the supplied byte span. This file is
 * self-contained and can be included from any TZIP translation unit.
 *
 * Copyright (c) 2026 Llucs
 * SPDX-License-Identifier: BSD-2-Clause
 */
#ifndef TZIP_DETAIL_SHA256_HPP
#define TZIP_DETAIL_SHA256_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include "span_compat.hpp"

namespace tzip {
namespace sha256_detail {

inline constexpr std::uint32_t k_round_constants[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
    0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
    0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
    0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
    0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
    0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
    0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
    0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

inline constexpr std::uint32_t k_initial_state[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u,
                                                     0xa54ff53au, 0x510e527fu, 0x9b05688cu,
                                                     0x1f83d9abu, 0x5be0cd19u};

inline std::uint32_t rotr(std::uint32_t x, unsigned n) {
    return (x >> n) | (x << (32u - n));
}

inline void transform_block(std::array<std::uint32_t, 8> &h,
                            const std::uint8_t block[64]) {
    std::uint32_t w[64];
    for (std::size_t i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24u) |
               (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16u) |
               (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8u) |
               static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 = rotr(w[i - 15], 7u) ^ rotr(w[i - 15], 18u) ^ (w[i - 15] >> 3u);
        const std::uint32_t s1 = rotr(w[i - 2], 17u) ^ rotr(w[i - 2], 19u) ^ (w[i - 2] >> 10u);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = h[0];
    std::uint32_t b = h[1];
    std::uint32_t c = h[2];
    std::uint32_t d = h[3];
    std::uint32_t e = h[4];
    std::uint32_t f = h[5];
    std::uint32_t g = h[6];
    std::uint32_t hh = h[7];
    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t s1 = rotr(e, 6u) ^ rotr(e, 11u) ^ rotr(e, 25u);
        const std::uint32_t ch = (e & f) ^ (~e & g);
        const std::uint32_t t1 = hh + s1 + ch + k_round_constants[i] + w[i];
        const std::uint32_t s0 = rotr(a, 2u) ^ rotr(a, 13u) ^ rotr(a, 22u);
        const std::uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t t2 = s0 + mj;
        hh = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
    h[5] += f;
    h[6] += g;
    h[7] += hh;
}

} // namespace sha256_detail

// One-shot SHA-256 over an arbitrary byte span (improvement #7). The digest
// bytes are written big-endian, matching FIPS 180-4 and every other SHA-256
// implementation.
[[nodiscard]] inline std::array<std::uint8_t, 32>
compute_sha256(tzip::span<const std::byte> data) {
    std::array<std::uint32_t, 8> h = {{sha256_detail::k_initial_state[0],
                                       sha256_detail::k_initial_state[1],
                                       sha256_detail::k_initial_state[2],
                                       sha256_detail::k_initial_state[3],
                                       sha256_detail::k_initial_state[4],
                                       sha256_detail::k_initial_state[5],
                                       sha256_detail::k_initial_state[6],
                                       sha256_detail::k_initial_state[7]}};
    std::uint8_t block[64];
    const std::uint8_t *src = reinterpret_cast<const std::uint8_t *>(data.data());
    const std::size_t n = data.size();
    std::size_t pos = 0;
    for (; pos + 64u <= n; pos += 64u) {
        sha256_detail::transform_block(h, src + pos);
    }
    const std::size_t remaining = n - pos;
    for (std::size_t i = 0; i < remaining; ++i) {
        block[i] = src[pos + i];
    }
    block[remaining] = 0x80u;
    if (remaining >= 56u) {
        for (std::size_t i = remaining + 1; i < 64; ++i) {
            block[i] = 0;
        }
        sha256_detail::transform_block(h, block);
        for (std::size_t i = 0; i < 56; ++i) {
            block[i] = 0;
        }
    } else {
        for (std::size_t i = remaining + 1; i < 56; ++i) {
            block[i] = 0;
        }
    }
    // Big-endian 64-bit bit-length (FIPS 180-4): covers entries of any
    // size, not just those that fit in a 32-bit counter.
    const std::uint64_t bit_len = static_cast<std::uint64_t>(n) * 8u;
    block[56] = static_cast<std::uint8_t>((bit_len >> 56u) & 0xFFu);
    block[57] = static_cast<std::uint8_t>((bit_len >> 48u) & 0xFFu);
    block[58] = static_cast<std::uint8_t>((bit_len >> 40u) & 0xFFu);
    block[59] = static_cast<std::uint8_t>((bit_len >> 32u) & 0xFFu);
    block[60] = static_cast<std::uint8_t>((bit_len >> 24u) & 0xFFu);
    block[61] = static_cast<std::uint8_t>((bit_len >> 16u) & 0xFFu);
    block[62] = static_cast<std::uint8_t>((bit_len >> 8u) & 0xFFu);
    block[63] = static_cast<std::uint8_t>(bit_len & 0xFFu);
    sha256_detail::transform_block(h, block);
    std::array<std::uint8_t, 32> digest{};
    for (int i = 0; i < 8; ++i) {
        digest[static_cast<std::size_t>(i) * 4] = static_cast<std::uint8_t>((h[i] >> 24u) & 0xFFu);
        digest[static_cast<std::size_t>(i) * 4 + 1] = static_cast<std::uint8_t>((h[i] >> 16u) & 0xFFu);
        digest[static_cast<std::size_t>(i) * 4 + 2] = static_cast<std::uint8_t>((h[i] >> 8u) & 0xFFu);
        digest[static_cast<std::size_t>(i) * 4 + 3] = static_cast<std::uint8_t>(h[i] & 0xFFu);
    }
    return digest;
}

} // namespace tzip

#endif // TZIP_DETAIL_SHA256_HPP

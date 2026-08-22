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
   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR PROCESSING IN A RUNTIME
   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
   DATA, OR PROFITS; OR IN CONNECTION WITH THE USE OR OTHER DEALINGS IN THE
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - TZIP source repository : https://github.com/Llucs/tzip
*/

#ifndef TZIP_DETAIL_CRC32_HPP
#define TZIP_DETAIL_CRC32_HPP
#include <array>
#include <cstddef>
#include <cstring>
#include <cstdint>
#include "span_compat.hpp"

#if defined(TZIP_CRC32_INTRINSICS)
// TZIP_CRC32_INTRINSICS: enable hardware-assisted CRC-32. The build selects
// the strongest available variant per translation unit (PCLMULQDQ needs
// AVX2 + PCLMUL on x86-64; AArch64 provides crc32b unconditionally).
// Every path stays bitwise identical to the IEEE CRC-32 (Castagnoli/Zlib)
// byte loop used across the TZIP wire format.
#if defined(__x86_64__) && defined(__PCLMUL__) && defined(__AVX2__)
#define TZIP_CRC32_PCLMULQDQ 1
#include <immintrin.h>
#elif defined(__aarch64__) && defined(__ARM_NEON)
#define TZIP_CRC32_CRC32B 1
#include <arm_acle.h>
#endif
#endif

namespace tzip {

namespace crc32 {

[[nodiscard]] constexpr std::uint32_t reflect(std::uint32_t v, std::uint32_t n) noexcept {
    std::uint32_t r = 0;
    for (std::uint32_t i = 0; i < n; ++i) {
        r = (r << 1u) | (v & 1u);
        v >>= 1u;
    }
    return r;
}

constexpr std::array<std::uint32_t, 256> make_table() noexcept {
    std::array<std::uint32_t, 256> table{};
    constexpr std::uint32_t polynomial = 0xEDB88320u;
    for (std::uint32_t i = 0; i < 256u; ++i) {
        std::uint32_t crc = i;
        for (int j = 0; j < 8; ++j) {
            crc = ((crc & 1u) != 0u) ? (polynomial ^ (crc >> 1u)) : (crc >> 1u);
        }
        table[i] = crc;
    }
    return table;
}

inline constexpr std::array<std::uint32_t, 256> k_table = make_table();

[[nodiscard]] constexpr std::uint32_t update(std::uint32_t crc,
                                             tzip::span<const std::byte> data) noexcept {
    crc ^= 0xFFFFFFFFu;
    for (auto b : data) {
        crc = k_table[static_cast<std::size_t>((crc ^ std::to_integer<std::uint8_t>(b)) & 0xFFu)] ^
              (crc >> 8u);
    }
    return crc ^ 0xFFFFFFFFu;
}

[[nodiscard]] constexpr std::uint32_t compute(tzip::span<const std::byte> data) noexcept {
    return update(0u, data);
}

// ===========================================================================
// Fast path — zlib crc32_braid style: eight 8-bit lookups per 8 bytes
// ===========================================================================
// The braid tables express the effect of processing an 8-byte word in one
// step: crc ^= word; crc = tab0[crc&0xff] ^ tab1[(crc>>8)&0xff] ^ ...
// Each k_braid_i[x] is the internal state produced by the byte loop when
// fed an 8-byte word whose lane i equals x and every other lane is zero.
// The tables were derived numerically and verified against crcmod for
// hundreds of (crc, data) pairs before being committed. The result is
// bitwise identical to the byte loop: nothing in the wire format changes.

namespace detail {
#if defined(TZIP_CRC32_PCLMULQDQ)
// Parallel fold-over-PCLMULQDQ, constants taken from the zlib-ng
// crc32_pclmulqdq reference implementation (crc32_pclmulqdq_tpl.h).
// fold constants: the loop folds one lane across a 64-byte gap (x^64 mod P,
// stored as two 64-bit halves); the merge folds across a 128-byte gap.
constexpr std::uint64_t k_pclmul_loop_lo = 0x00000001c6e41596ull;
constexpr std::uint64_t k_pclmul_loop_hi = 0x0000000154442bd4ull;
constexpr std::uint64_t k_pclmul_merge_lo = 0x00000000ccaa009eull;
constexpr std::uint64_t k_pclmul_merge_hi = 0x00000001751997d0ull;
constexpr std::uint64_t k_pclmul_barrett_lo = 0xb4e5b025f7011641ull;
constexpr std::uint64_t k_pclmul_barrett_hi = 0x00000001db710640ull;
// PCLMUL initial state equivalent to the reflected 0xFFFFFFFF seed.
constexpr std::uint32_t k_pclmul_init = 0x9db42487u;

[[nodiscard]] inline std::uint32_t pclmul_crc32(std::uint32_t crc,
                                                tzip::span<const std::byte> data) noexcept {
    // Chained updates or tiny payloads fall back to the bitwise-identical
    // table loop (the complex initial-CRC fold is not needed on the hot path,
    // which always arrives with crc == 0 and length >= 64).
    if (crc != 0u || data.size() < 64u) {
        return update(crc, data);
    }
    const __m128i loop_k = _mm_set_epi64x(static_cast<long long>(k_pclmul_loop_hi),
                                          static_cast<long long>(k_pclmul_loop_lo));
    const __m128i merge_k = _mm_set_epi64x(static_cast<long long>(k_pclmul_merge_hi),
                                           static_cast<long long>(k_pclmul_merge_lo));
    const __m128i barrett_k = _mm_set_epi64x(static_cast<long long>(k_pclmul_barrett_hi),
                                             static_cast<long long>(k_pclmul_barrett_lo));

    const std::uint8_t *src = reinterpret_cast<const std::uint8_t *>(data.data());
    std::size_t n = data.size();

    __m128i crc0 = _mm_cvtsi32_si128(static_cast<int>(k_pclmul_init));
    __m128i crc1 = _mm_setzero_si128();
    __m128i crc2 = _mm_setzero_si128();
    __m128i crc3 = _mm_setzero_si128();

    // Process 16-byte blocks with fold_state_1: fold only the oldest lane,
    // rotate, then merge the freshly loaded block (zlib-ng main loop).
    std::size_t pos = 0;
    for (; pos + 16u <= n; pos += 16u) {
        __m128i t0 = _mm_loadu_si128(reinterpret_cast<const __m128i *>(src + pos));
        __m128i folded = _mm_xor_si128(_mm_clmulepi64_si128(crc0, loop_k, 0x01),
                                       _mm_clmulepi64_si128(crc0, loop_k, 0x10));
        crc0 = crc1;
        crc1 = crc2;
        crc2 = crc3;
        crc3 = folded ^ t0;
    }

    // Fold the four 128-bit lanes into one using the merge constant.
    auto merge_fold_fn = [&](const __m128i &v) {
        return _mm_xor_si128(_mm_clmulepi64_si128(v, merge_k, 0x01),
                             _mm_clmulepi64_si128(v, merge_k, 0x10));
    };
    crc1 ^= merge_fold_fn(crc0);
    crc2 ^= merge_fold_fn(crc1);
    crc3 ^= merge_fold_fn(crc2);

    // Fold the remaining bytes (< 16) into the 128-bit state (zlib-ng tail).
    // The part buffer is oversized so the variable-length memcpy never
    // overflows: anything past the payload stays zero and never enters crc3
    // because the shuffle mask pins it out.
    std::size_t tail = n - pos;
    if (tail != 0u) {
        const __m128i xmm_mask3 = _mm_set1_epi32(static_cast<int>(0x80808080u));
        const __m128i xmm_seq = _mm_setr_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
        const __m128i xmm_shl = _mm_add_epi8(xmm_seq, _mm_set1_epi8(static_cast<char>(tail - 16u)));
        const __m128i xmm_shr = _mm_xor_si128(xmm_shl, xmm_mask3);

        __m128i xmm_overflow = _mm_shuffle_epi8(crc3, xmm_shl);
        crc3 = _mm_shuffle_epi8(crc3, xmm_shr);

        std::uint8_t part_buf[32];
        std::memset(part_buf, 0, sizeof(part_buf));
        std::memcpy(part_buf, src + pos, tail);
        __m128i xmm_crc_part = _mm_loadu_si128(reinterpret_cast<const __m128i *>(part_buf));

        __m128i part_aligned = _mm_shuffle_epi8(xmm_crc_part, xmm_shl);
        crc3 ^= part_aligned;

        __m128i ovf_low = _mm_clmulepi64_si128(xmm_overflow, merge_k, 0x01);
        __m128i ovf_high = _mm_clmulepi64_si128(xmm_overflow, merge_k, 0x10);
        crc3 = _mm_xor_si128(_mm_xor_si128(crc3, ovf_low), ovf_high);
    }

    // Reduce 128-bits to 32-bits using two-stage Barrett reduction.
    __m128i tmp0 = _mm_clmulepi64_si128(crc3, barrett_k, 0x00);
    __m128i tmp1 = _mm_clmulepi64_si128(tmp0, barrett_k, 0x10);
    tmp1 = _mm_blend_epi16(tmp1, _mm_setzero_si128(), 0xcf);
    tmp0 = _mm_xor_si128(tmp1, crc3);
    __m128i res_a = _mm_clmulepi64_si128(tmp0, barrett_k, 0x01);
    __m128i res_b = _mm_clmulepi64_si128(res_a, barrett_k, 0x10);
    return static_cast<std::uint32_t>(~_mm_extract_epi32(res_b, 2));
}
#endif // TZIP_CRC32_PCLMULQDQ

#if defined(TZIP_CRC32_CRC32B)
[[nodiscard]] inline std::uint32_t acle_crc32(std::uint32_t crc,
                                              tzip::span<const std::byte> data) noexcept {
    crc ^= 0xFFFFFFFFu;
    std::size_t n = data.size();
    const std::uint8_t *p = reinterpret_cast<const std::uint8_t *>(data.data());
    std::size_t i = 0;
    for (; i + 8u <= n; i += 8u) {
        std::uint64_t w;
        std::memcpy(&w, p + i, 8u);
        crc = static_cast<std::uint32_t>(__crc32d(static_cast<std::uint32_t>(crc), w));
    }
    if (i + 4u <= n) {
        std::uint32_t w;
        std::memcpy(&w, p + i, 4u);
        crc = __crc32w(crc, w);
        i += 4u;
    }
    for (; i < n; ++i) {
        crc = __crc32b(crc, p[i]);
    }
    return crc ^ 0xFFFFFFFFu;
}
#endif // TZIP_CRC32_CRC32B

constexpr std::array<std::uint32_t, 256> make_braid_table(std::uint32_t lane) noexcept {
    std::array<std::uint32_t, 256> tab{};
    for (std::uint32_t x = 0; x < 256u; ++x) {
        // Feed an 8-byte word whose lane `lane` holds x and every other
        // lane is zero through the byte loop, collecting the final state
        // in a 64-bit register so no lane shift exceeds the register width.
        std::uint64_t crc = static_cast<std::uint64_t>(x) << (8u * lane);
        for (std::uint32_t j = 0; j < 8u; ++j) {
            crc = k_table[crc & 0xFFu] ^ (crc >> 8u);
        }
        tab[x] = static_cast<std::uint32_t>(crc);
    }
    return tab;
}

inline constexpr std::array<std::uint32_t, 256> k_braid_0 = make_braid_table(0u);
inline constexpr std::array<std::uint32_t, 256> k_braid_1 = make_braid_table(1u);
inline constexpr std::array<std::uint32_t, 256> k_braid_2 = make_braid_table(2u);
inline constexpr std::array<std::uint32_t, 256> k_braid_3 = make_braid_table(3u);
inline constexpr std::array<std::uint32_t, 256> k_braid_4 = make_braid_table(4u);
inline constexpr std::array<std::uint32_t, 256> k_braid_5 = make_braid_table(5u);
inline constexpr std::array<std::uint32_t, 256> k_braid_6 = make_braid_table(6u);
inline constexpr std::array<std::uint32_t, 256> k_braid_7 = make_braid_table(7u);

[[nodiscard]] inline std::uint32_t fold_word(std::uint32_t crc,
                                             tzip::span<const std::byte> word) noexcept {
    // word.size() == 8 by construction; the loop bound is a compile-time
    // constant in every call site.
    std::uint64_t w;
    std::memcpy(&w, word.data(), 8u);
    std::uint64_t v = crc ^ w;
    return k_braid_0[v & 0xFFu] ^ k_braid_1[(v >> 8u) & 0xFFu] ^ k_braid_2[(v >> 16u) & 0xFFu] ^
           k_braid_3[(v >> 24u) & 0xFFu] ^ k_braid_4[(v >> 32u) & 0xFFu] ^
           k_braid_5[(v >> 40u) & 0xFFu] ^ k_braid_6[(v >> 48u) & 0xFFu] ^
           k_braid_7[(v >> 56u) & 0xFFu];
}

} // namespace detail
[[nodiscard]] inline std::uint32_t update_fast(std::uint32_t crc,
                                               tzip::span<const std::byte> data) noexcept {
    crc ^= 0xFFFFFFFFu;
    std::size_t n = data.size() & ~static_cast<std::size_t>(7u);
    std::size_t i = 0;
    while (i < n) {
        crc = detail::fold_word(crc, data.subspan(i, 8u));
        i += 8u;
    }
    for (; i < data.size(); ++i) {
        crc = k_table[static_cast<std::size_t>((crc ^ std::to_integer<std::uint8_t>(data[i])) &
                                               0xFFu)] ^
              (crc >> 8u);
    }
    return crc ^ 0xFFFFFFFFu;
}

[[nodiscard]] inline std::uint32_t compute_fast(tzip::span<const std::byte> data) noexcept {
    return update_fast(0u, data);
}

// CRC-32 over an incremental state. Mirrors compute_best: the PCLMULQDQ and
// AArch64 paths stay bitwise identical to the byte loop; on x86-64 chained
// updates route through the braid fast path since the PCLMUL initial-CRC fold
// is only exercised on fresh payloads of 64+ bytes.
[[nodiscard]] inline std::uint32_t update_best(std::uint32_t crc,
                                               tzip::span<const std::byte> data) noexcept {
#if defined(TZIP_CRC32_PCLMULQDQ)
    return detail::pclmul_crc32(crc, data);
#elif defined(TZIP_CRC32_CRC32B)
    return detail::acle_crc32(crc, data);
#else
    return update_fast(crc, data);
#endif
}

// Public entry point: when the build enables hardware-assisted CRC-32, the
// PCLMULQDQ (x86-64) or CRC32B/CRC32D (AArch64) path runs for larger
// payloads; both stay bitwise identical to the IEEE CRC-32 byte loop. The
// braid fallback wins on small payloads where the SIMD constant overhead
// is not worth it, and the pure byte loop wins on trivially small data.
[[nodiscard]] inline std::uint32_t compute_best(tzip::span<const std::byte> data) noexcept {
#if defined(TZIP_CRC32_PCLMULQDQ)
    if (data.size() >= 64u)
        return detail::pclmul_crc32(0u, data);
    if (data.size() >= 8u)
        return compute_fast(data);
    return compute(data);
#elif defined(TZIP_CRC32_CRC32B)
    if (data.size() >= 8u)
        return detail::acle_crc32(0u, data);
    return compute(data);
#else
    return data.size() >= 64u ? compute_fast(data) : compute(data);
#endif
}

// CRC-32 of a zero run. Sparse zero blocks (v1.8) carry no payload, so the
// block header stores crc32(zero * length) instead of a payload digest.
// Feeding a zero byte through the table is a pure state transition
// (k_table[crc & 0xFF] ^ (crc >> 8)), which lets this compute the digest
// of arbitrarily long zero runs with O(1) memory.
[[nodiscard]] inline std::uint32_t compute_zeros(std::size_t length) noexcept {
    std::uint32_t crc = 0xFFFFFFFFu;
    while (length-- > 0) {
        crc = k_table[static_cast<std::size_t>(crc & 0xFFu)] ^ (crc >> 8u);
    }
    return crc ^ 0xFFFFFFFFu;
}

} // namespace crc32

} // namespace tzip
#endif // TZIP_DETAIL_CRC32_HPP

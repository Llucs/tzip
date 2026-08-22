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

#ifndef TZIP_DETAIL_COMPAT_CONSTANTS_HPP
#define TZIP_DETAIL_COMPAT_CONSTANTS_HPP
// Wire-format constants shared between archive_format.hpp (the 1.1
// serializer) and archive_compat.hpp (the 1.0 backward-compatibility
// reader). These values are part of the published wire format and must
// never change once archives exist on disk.
#include <cstddef>
#include <cstdint>
namespace tzip {
inline constexpr std::uint32_t k_version_v1_0 = 0x00010000u;
inline constexpr std::uint32_t k_version_v1_1 = 0x00010001u;

// Real TZIP 1.0 archive geometry (verified against the original 1.0 source):
//   header      32 B - sig(8)+version(4)+flags(4)+block_size(8)+index_offset(8)
//   entry data  blocks begin immediately after the header; there are NO per-entry
//               local headers - the central index is the only source of entry
//               metadata, and each entry's blocks follow the previous entry's
//               contiguously (the 1.0 reader restarts at the header for each
//               entry, which is why entries must be read in archive order).
//   blocks      16 B headers - type(1)+pad(1)+comp(4)@2+uncomp(4)@6+crc(4)@10;
//               per-block CRC was stored but never verified by the 1.0 reader.
//   index       sig(8)+count(4)+entries+idx_crc(4); entries are
//               name_len(2)+name+total_compressed(8)+total_uncompressed(8)+
//               block_count(4)+mtime_ns(8)+mode(4)+name_hash(8)+crc32(4)+size(8).
//   footer      24 B - sig(8)+index_offset(8)+index_size(8)+archive_size(8); no CRCs.
inline constexpr std::size_t k_v1_header_size = 32u;
inline constexpr std::size_t k_v1_footer_size =
    32u; // magic(8)+index_offset(8)+index_size(8)+archive_size(8); no CRCs.
inline constexpr std::size_t k_v1_block_header_size = 16u;
inline constexpr std::size_t k_v1_entry_header_fixed = 0u; // no local headers in 1.0
inline constexpr std::size_t k_v1_block_comp_offset = 2u;
inline constexpr std::size_t k_v1_block_uncomp_offset = 6u;
inline constexpr std::size_t k_v1_block_crc_offset = 10u;
} // namespace tzip
#endif // TZIP_DETAIL_COMPAT_CONSTANTS_HPP

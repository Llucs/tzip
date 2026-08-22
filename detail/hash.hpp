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

#ifndef TZIP_DETAIL_HASH_HPP
#define TZIP_DETAIL_HASH_HPP
#include <cstdint>
#include <string>
#include <string_view>

namespace tzip {

namespace hash {

[[nodiscard]] constexpr std::uint64_t name(std::string_view name) noexcept {
    std::uint64_t h = 5381u;
    for (char c : name) {
        h = ((h << 5u) + h) ^ static_cast<std::uint64_t>(static_cast<std::uint8_t>(c));
    }
    return h;
}

} // namespace hash

} // namespace tzip
#endif // TZIP_DETAIL_HASH_HPP

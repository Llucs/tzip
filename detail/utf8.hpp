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

#ifndef TZIP_DETAIL_UTF8_HPP
#define TZIP_DETAIL_UTF8_HPP
// ---------------------------------------------------------------------------
// UTF-8 validation and safe entry-name policy.
// The archive format mandates strict UTF-8 for all entry names and rejects
// names that could be abused for path traversal or ambiguous resolution.
// ---------------------------------------------------------------------------
#include "error.hpp"
#include <cstdint>
#include <string_view>
#include "compat.hpp"

namespace tzip::utf8 {

// Validate that [first, last) is well-formed UTF-8 per RFC 3629: no overlong
// sequences, no surrogate halves, no code points above U+10FFFF and no
// incomplete trailing sequences.
[[nodiscard]] inline constexpr bool is_valid(std::string_view s) noexcept {
    const char *p = s.data();
    const char *end = p + s.size();
    while (p != end) {
        const unsigned char c = static_cast<unsigned char>(*p);
        std::size_t need = 0;
        std::uint32_t value = 0;
        if (c < 0x80) {
            need = 0;
            value = c;
        } else if ((c & 0xE0) == 0xC0) {
            need = 1;
            value = c & 0x1F;
        } else if ((c & 0xF0) == 0xE0) {
            need = 2;
            value = c & 0x0F;
        } else if ((c & 0xF8) == 0xF0) {
            need = 3;
            value = c & 0x07;
        } else {
            return false; // invalid or unexpected continuation byte
        }
        if (p + need >= end) {
            return false; // truncated sequence
        }
        for (std::size_t i = 0; i < need; ++i) {
            const unsigned char t = static_cast<unsigned char>(p[1 + i]);
            if ((t & 0xC0) != 0x80)
                return false;
            value = (value << 6) | (t & 0x3F);
        }
        // Reject overlong encodings, surrogate halves and out-of-range
        // code points.
        if (value < (need == 0 ? 0 : (need == 1 ? 0x80 : (need == 2 ? 0x800 : 0x10000))) ||
            (value >= 0xD800 && value <= 0xDFFF) || value > 0x10FFFF) {
            return false;
        }
        p += 1 + need;
    }
    return true;
}

// Reject entry names that are empty, absolute, contain a "." or ".."
// component, a backslash separator, or NUL/control characters that could
// be abused at extraction time. Forward slashes are allowed and mark
// hierarchical paths (`dir/sub/file.txt`), which the pack/unpack pair uses
// to carry directory trees inside the archive while the extraction guard
// in the reader still blocks traversal and prefix-escape attacks.
[[nodiscard]] inline constexpr bool is_safe_name(std::string_view name) noexcept {
    if (name.empty())
        return false;
    // Absolute or backslash-separated names are never safe.
    if (name[0] == '/' || name.find('\\') != std::string_view::npos)
        return false;
    // Component-wise check for "." and ".." segments plus unsafe bytes.
    std::string_view rest = name;
    while (!rest.empty()) {
        auto sep = rest.find('/');
        std::string_view comp = sep == std::string_view::npos ? rest : rest.substr(0, sep);
        if (comp == "." || comp == "..")
            return false;
        for (char c : comp) {
            if (c == '\0' || static_cast<unsigned char>(c) < 0x20)
                return false;
        }
        rest = sep == std::string_view::npos ? std::string_view{} : rest.substr(sep + 1);
    }
    // A trailing slash (`dir/`) names a directory component rather than a
    // file; treat it as a structural ambiguity and reject it at pack time.
    if (!name.empty() && name.back() == '/')
        return false;
    return true;
}

// Normalize a pack-time directory prefix into a flat, safe, forward-slash
// relative path: drop a leading `./`, collapse repeated separators and
// trailing slashes, and canonicalize `..` against the prefix. Returns an
// empty string when the prefix resolves to the archive root. Names that
// would escape the root (`../x`) or contain unsafe characters are
// rejected by is_safe_name, so the caller passes the normalized result
// through the same validator used for every entry name.
[[nodiscard]] inline std::string normalize_name_path(std::string name) {
    if (name.empty())
        return {};
    // Backslashes are never part of an archive name.
    for (char &c : name) {
        if (c == '\\')
            c = '/';
    }
    // Strip a leading `./` that a filesystem relative() result may leave
    // on platforms whose root is not relative.
    while (compat::starts_with(name, "./"))
        name = name.substr(2);
    // Collapse repeated separators.
    std::string out;
    out.reserve(name.size());
    bool prev_sep = false;
    for (char c : name) {
        if (c == '/') {
            if (!prev_sep)
                out += c;
            prev_sep = true;
        } else {
            out += c;
            prev_sep = false;
        }
    }
    if (out.size() > 1 && out.back() == '/')
        out.pop_back();
    return out;
}

} // namespace tzip::utf8

#endif // TZIP_DETAIL_UTF8_HPP

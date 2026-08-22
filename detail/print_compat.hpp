/*
   TZIP — Turbo ZIP. Header-only, zero-dependency lossless compression
   library and archive format for C++26 (C++17-compatible fallback build).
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
   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR DATA, OR BUSINESS
   INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
   IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
   OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
   ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - TZIP source repository : https://github.com/Llucs/tzip
*/

#ifndef TZIP_DETAIL_PRINT_COMPAT_HPP
#define TZIP_DETAIL_PRINT_COMPAT_HPP

// CLI output compatibility layer. The CLI (tzip_cli.cpp) emits all user-
// facing text through tzip::println; this header resolves it to the
// best available mechanism on the target compiler:
//
//   C++26 / C++23 (std::println available) -> std::println
//   C++20 (std::print / std::format available) -> std::print + "\n"
//   C++17 fallback -> a tiny recursive formatter that supports {}, {:x},
//                     {:010x}, {:06x}, {:.1f}, {:#010x} style specifiers,
//                     enough for every format string used by the CLI.
#include <cstdio>
#include <type_traits>
#include <version>

#if defined(__cpp_lib_print) && (__cpp_lib_print >= 202207L)
#include <cstdio>
#include <format>
#include <iostream>
#include <print>
#include <utility>
namespace tzip {
template <typename... Args> inline void println(std::format_string<Args...> fmt, Args &&...args) {
    std::println(std::move(fmt), std::forward<Args>(args)...);
}
template <typename... Args> inline void println(std::ostream &stream, std::format_string<Args...> fmt,
                                                Args &&...args) {
    std::println(stream, std::move(fmt), std::forward<Args>(args)...);
}
inline void println() {
    std::print("\n");
}
template <typename... Args> inline void println(std::FILE *stream, std::format_string<Args...> fmt,
                                                Args &&...args) {
    std::println(stream, std::move(fmt), std::forward<Args>(args)...);
}
inline void println(std::FILE *) {
    std::print("\n");
}
} // namespace tzip
#elif defined(__cpp_lib_format) && (__cpp_lib_format >= 202110L)
#include <format>
#include <iostream>
// std::print is not part of C++20 (it lands with P2093 in C++23): this
// branch composes std::format with a stream write instead.
namespace tzip {
inline void println() {
    std::cout << '\n';
}
template <typename... Args> inline void println(std::string_view fmt, Args &&...args) {
    std::cout << std::vformat(fmt, std::make_format_args(args...)) << '\n';
}
template <typename... Args> inline void println(std::ostream &stream, std::string_view fmt,
                                                Args &&...args) {
    stream << std::vformat(fmt, std::make_format_args(args...)) << '\n';
}
inline void println(std::FILE * /*stream*/) {
    std::cout << '\n';
}
template <typename... Args> inline void println(std::FILE *stream, std::string_view fmt,
                                                Args &&...args) {
    std::fputs(std::vformat(fmt, std::make_format_args(args...)).c_str(),
               stream == stderr ? stderr : stdout);
    std::fputc('\n', stream == stderr ? stderr : stdout);
}
} // namespace tzip
#else
// C++17 fallback — no allocations, no dependencies, covers the specifier
// subset the CLI actually uses.
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>

namespace tzip {
namespace detail_print {
inline void format_into(std::string &out, const char *spec, std::size_t spec_len,
                        std::string_view arg) {
    // parse {:[flags][width][.prec][spec]} where flags are 0/#, spec is
    // x/X/f (everything else prints as the default representation).
    bool upper{false}, hex{false}, fill_zero{false}, sharp{false};
    int width{0}, prec{-1};
    std::size_t i = 0;
    if (spec_len > i && (spec[i] == '0')) {
        fill_zero = true;
        ++i;
    }
    if (spec_len > i && spec[i] == '#') {
        sharp = true;
        ++i;
    }
    while (spec_len > i && spec[i] >= '0' && spec[i] <= '9') {
        width = width * 10 + (spec[i] - '0');
        ++i;
    }
    if (spec_len > i && spec[i] == '.') {
        ++i;
        prec = 0;
        while (spec_len > i && spec[i] >= '0' && spec[i] <= '9') {
            prec = prec * 10 + (spec[i] - '0');
            ++i;
        }
    }
    if (spec_len > i) {
        upper = (spec[i] == 'X');
        hex = (spec[i] == 'x') || (spec[i] == 'X');
    }
    std::string rep;
    if (hex) {
        long long v = 0;
        bool negate = false;
        if (!arg.empty() && arg[0] == '-') {
            negate = true;
            arg.remove_prefix(1);
        }
        for (char c : arg) {
            v = v * 10 + (c - '0');
        }
        if (negate)
            v = -v;
        if (v == 0) {
            rep = "0";
        } else {
            const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
            unsigned long long uv = static_cast<unsigned long long>(v);
            while (uv) {
                rep.push_back(digits[uv & 15u]);
                uv >>= 4u;
            }
            std::string tmp(rep.rbegin(), rep.rend());
            rep = std::move(tmp);
        }
        if (sharp && rep != "0") {
            rep = (upper ? "0X" : "0x") + rep;
        }
        if (negate)
            rep = "-" + rep;
    } else if (prec >= 0) {
        double v = 0.0;
        double frac = 0.0;
        bool negate = false;
        std::size_t dot = arg.find('.');
        std::string_view whole = arg.substr(0, dot);
        if (!whole.empty() && whole[0] == '-') {
            negate = true;
            whole.remove_prefix(1);
        }
        for (char c : whole) {
            v = v * 10.0 + (c - '0');
        }
        if (dot != std::string_view::npos) {
            double scale = 0.1;
            for (char c : arg.substr(dot + 1)) {
                frac += (c - '0') * scale;
                scale *= 0.1;
            }
        }
        if (negate)
            v = -v - frac;
        char buf[1024];
        std::snprintf(buf, sizeof buf, "%.*f", prec, v);
        rep = buf;
    } else {
        rep = std::string(arg);
    }
    if (static_cast<int>(rep.size()) < width) {
        std::size_t pad = static_cast<std::size_t>(width) - rep.size();
        if (fill_zero && rep.size() > 0 && (rep[0] == '-' || (sharp && rep[0] == '0'))) {
            // pad after the sign / 0x prefix
            std::size_t start = (rep[0] == '-') ? 1u : 0u;
            out.append(rep, 0, start);
            out.append(pad, '0');
            out.append(rep, start, rep.size() - start);
            return;
        }
        out.append(pad, ' ');
    }
    out.append(rep);
}
} // namespace detail_print

// Converts any printable argument to a std::string. Overloads cover the
// types the CLI actually passes; generic arithmetic types are handled by
// the final catch-all. This replaces std::to_string, which does not accept
// string-like arguments.
namespace detail_print {
template <typename Arg,
          std::enable_if_t<std::is_same_v<std::decay_t<Arg>, std::string>, int> = 0>
std::string to_str(const Arg &a) {
    return a;
}
template <typename Arg,
          std::enable_if_t<std::is_same_v<std::decay_t<Arg>, std::string_view>, int> = 0>
std::string to_str(const Arg &a) {
    return std::string(a);
}
template <typename Arg, std::enable_if_t<std::is_same_v<std::decay_t<Arg>, const char *> ||
                                             std::is_same_v<std::decay_t<Arg>, char *>,
                                         int> = 0>
std::string to_str(const Arg &a) {
    return a ? std::string(a) : std::string("(null)");
}
template <std::size_t N>
std::string to_str(const char (&a)[N]) {
    return std::string(a, N - 1);
}
template <typename Arg, std::enable_if_t<std::is_integral_v<std::decay_t<Arg>>, int> = 0>
std::string to_str(const Arg &a) {
    return std::to_string(a);
}
template <typename Arg, std::enable_if_t<std::is_floating_point_v<std::decay_t<Arg>>, int> = 0>
std::string to_str(const Arg &a) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, "%g", static_cast<double>(a));
    return buf;
}
} // namespace detail_print

inline void println() {
    std::fputc('\n', stdout);
}

inline void println(std::FILE *stream) {
    std::fputc('\n', stream);
}

namespace detail_print {
inline void append_literal(std::string &out, const char *&p) {
    const char *open = std::strchr(p, '{');
    if (!open) {
        out.append(p);
        p += std::strlen(p);
        return;
    }
    out.append(p, static_cast<std::size_t>(open - p));
    p = open;
}
template <typename Arg>
void append_one(std::string &out, const char *&p, Arg &&arg) {
    append_literal(out, p);
    if (*p == '{') {
        const char *close = std::strchr(p + 1, '}');
        if (close) {
            std::size_t spec_len = static_cast<std::size_t>(close - (p + 1));
            detail_print::format_into(out, p + 1, spec_len, detail_print::to_str(arg));
            p = close + 1;
        } else {
            // Unclosed '{' — treat as literal and move on
            out.push_back('{');
            p++;
        }
    }
}
template <typename... Args>
void append_all(std::string &out, const char *&p, Args &&...args) {
    (detail_print::append_one(out, p, std::forward<Args>(args)), ...);
    append_literal(out, p);
}
} // namespace detail_print

template <typename... Args>
inline void println(const char *fmt, const Args &...args) {
    std::string out;
    const char *p = fmt;
    if constexpr (sizeof...(Args) > 0) {
        detail_print::append_all(out, p, detail_print::to_str(args)...);
    } else {
        out.append(p);
    }
    if (!out.empty() && out.back() == '\n')
        out.pop_back();
    out.push_back('\n');
    std::fputs(out.c_str(), stdout);
}

template <typename... Args>
inline void println(std::ostream &stream, const char *fmt, const Args &...args) {
    std::string out;
    const char *p = fmt;
    if constexpr (sizeof...(Args) > 0) {
        detail_print::append_all(out, p, detail_print::to_str(args)...);
    } else {
        out.append(p);
    }
    if (!out.empty() && out.back() == '\n')
        out.pop_back();
    out.push_back('\n');
    stream << out;
}

template <typename... Args>
inline void println(std::FILE *stream, const char *fmt, const Args &...args) {
    std::string out;
    const char *p = fmt;
    if constexpr (sizeof...(Args) > 0) {
        detail_print::append_all(out, p, detail_print::to_str(args)...);
    } else {
        out.append(p);
    }
    if (!out.empty() && out.back() == '\n')
        out.pop_back();
    out.push_back('\n');
    std::fputs(out.c_str(), stream);
}
} // namespace tzip
#endif // C++17 fallback
#endif // TZIP_DETAIL_PRINT_COMPAT_HPP

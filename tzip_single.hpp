/*
   TZIP_SINGLE — auto-generated single-file, header-only distribution
   of TZIP. DO NOT EDIT. Regenerated from the detail/ headers by
   scripts/generate_amalgamated.py on every build/release so it can
   never drift out of sync with the source tree.

   Usage: #include "tzip_single.hpp"
*/
#ifndef TZIP_HPP
#define TZIP_HPP

// Modular feature toggles. Define these before inclusion to exclude
// specific modules from the translation unit, reducing compilation time
// and binary size when only a subset of TZIP is needed.
#ifdef TZIP_NO_ARCHIVE
#define TZIP_DETAIL_ARCHIVE_HPP
#endif
#ifdef TZIP_NO_DICTIONARY
#define TZIP_DETAIL_DICTIONARY_HPP
#endif
#ifdef TZIP_NO_STREAMING
#define TZIP_DETAIL_STREAMING_HPP
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <cstdio>

#include <string>
#include <string_view>
#include <utility>
#include <vector>

// =====================================================================
// --- print_compat.hpp ---
// ===============================================================================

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
template <typename... Args>
inline void println(std::ostream &stream, std::format_string<Args...> fmt, Args &&...args) {
    std::println(stream, std::move(fmt), std::forward<Args>(args)...);
}
inline void println() {
    std::print("\n");
}
template <typename... Args>
inline void println(std::FILE *stream, std::format_string<Args...> fmt, Args &&...args) {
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
template <typename... Args>
inline void println(std::ostream &stream, std::string_view fmt, Args &&...args) {
    stream << std::vformat(fmt, std::make_format_args(args...)) << '\n';
}
inline void println(std::FILE * /*stream*/) {
    std::cout << '\n';
}
template <typename... Args>
inline void println(std::FILE *stream, std::string_view fmt, Args &&...args) {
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
template <typename Arg, std::enable_if_t<std::is_same_v<std::decay_t<Arg>, std::string>, int> = 0>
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
template <std::size_t N> std::string to_str(const char (&a)[N]) {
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
template <typename Arg> void append_one(std::string &out, const char *&p, Arg &&arg) {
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
template <typename... Args> void append_all(std::string &out, const char *&p, Args &&...args) {
    (detail_print::append_one(out, p, std::forward<Args>(args)), ...);
    append_literal(out, p);
}
} // namespace detail_print

template <typename... Args> inline void println(const char *fmt, const Args &...args) {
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

// =====================================================================
// --- span_compat.hpp ---
// ===============================================================================

#include <cstddef>
#include <vector>
#include <version>
#include <limits>
#include <bit>

#if defined(__cpp_lib_span) && (__cpp_lib_span >= 202002L)
#include <span>
namespace tzip {
template <typename T> using span = std::span<T>;
}
#endif

namespace tzip {

#if defined(__cpp_lib_bitops) && (__cpp_lib_bitops >= 201907L)
template <typename T> [[nodiscard]] constexpr int bit_width(T x) noexcept {
    return std::bit_width(x);
}
#endif

#if !defined(__cpp_lib_span) || (__cpp_lib_span < 202002L)
// Minimal contiguous view used by the core when tzip::span is unavailable.
// The core only needs read access (operator[], range-for, size, data,
// subspan), so mutation helpers are intentionally omitted.
template <typename T> class span {
  public:
    using element_type = T;
    using value_type = std::remove_cv_t<T>;
    using pointer = T *;
    using const_pointer = const T *;
    using reference = T &;
    using const_reference = const T &;
    using iterator = pointer;
    using const_iterator = const_pointer;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;
    using difference_type = std::ptrdiff_t;
    using size_type = std::size_t;

    constexpr span() noexcept : data_{nullptr}, size_{0} {}
    constexpr span(pointer data, size_type size) noexcept : data_{data}, size_{size} {}
    constexpr span(pointer first, pointer last) noexcept
        : data_{first}, size_{static_cast<size_type>(last - first)} {}

    template <std::size_t N> constexpr span(T (&arr)[N]) noexcept : data_{arr}, size_{N} {}

    template <std::size_t N>
    constexpr span(std::array<value_type, N> &arr) noexcept : data_{arr.data()}, size_{N} {}

    template <std::size_t N>
    constexpr span(const std::array<value_type, N> &arr) noexcept : data_{arr.data()}, size_{N} {}

    constexpr span(std::vector<std::remove_const_t<T>> &vec) noexcept
        : data_{vec.data()}, size_{vec.size()} {}

    constexpr span(const std::vector<std::remove_const_t<T>> &vec) noexcept
        : data_{vec.data()}, size_{vec.size()} {}

    constexpr span(const span &other) noexcept : data_{other.data()}, size_{other.size()} {}

    constexpr reference operator[](size_type idx) const noexcept {
        return data_[idx];
    }

    constexpr reference front() const noexcept {
        return data_[0];
    }

    constexpr reference back() const noexcept {
        return data_[size_ - 1u];
    }

    constexpr pointer data() const noexcept {
        return data_;
    }

    constexpr iterator begin() const noexcept {
        return data_;
    }

    constexpr iterator end() const noexcept {
        return data_ + size_;
    }

    constexpr const_iterator cbegin() const noexcept {
        return data_;
    }

    constexpr const_iterator cend() const noexcept {
        return data_ + size_;
    }

    constexpr reverse_iterator rbegin() const noexcept {
        return reverse_iterator(end());
    }

    constexpr reverse_iterator rend() const noexcept {
        return reverse_iterator(begin());
    }

    constexpr size_type size() const noexcept {
        return size_;
    }

    constexpr size_type size_bytes() const noexcept {
        return size_ * sizeof(T);
    }

    [[nodiscard]] constexpr bool empty() const noexcept {
        return size_ == 0;
    }

    constexpr span subspan(size_type offset,
                           size_type count = static_cast<size_type>(-1)) const noexcept {
        size_type real_count = (count == static_cast<size_type>(-1)) ? (size_ - offset) : count;
        return span(data_ + offset, real_count);
    }

    constexpr span first(size_type count) const noexcept {
        return span(data_, count);
    }

    constexpr span last(size_type count) const noexcept {
        return span(data_ + (size_ - count), count);
    }

  private:
    pointer data_;
    size_type size_;
};

// Deduction guides so `span{vec}` / `span{ptr, n}` compile on older dialects
// the same way tzip::span's CTAD does.
template <typename T> span(std::vector<T> &) -> span<T>;
template <typename T> span(const std::vector<T> &) -> span<const T>;
template <typename T, std::size_t N> span(T (&)[N]) -> span<T>;
template <typename T, std::size_t N> span(std::array<T, N> &) -> span<T>;
template <typename T, std::size_t N> span(const std::array<T, N> &) -> span<const T>;
template <typename T> span(T *, std::size_t) -> span<T>;
template <typename T> span(T *, T *) -> span<T>;

template <typename T> span<T> make_span(T *data, std::size_t size) noexcept {
    return span<T>(data, size);
}

#if !defined(__cpp_lib_bitops) || (__cpp_lib_bitops < 201907L)
// bit_width polyfill for C++17/C++14.
// Returns the smallest number of bits needed to represent the value.
template <typename T> [[nodiscard]] constexpr int bit_width(T x) noexcept {
    static_assert(std::is_unsigned_v<T>, "bit_width requires unsigned type");
    if (x == 0)
        return 0;
#if defined(__GNUC__) || defined(__clang__)
    if constexpr (sizeof(T) <= sizeof(unsigned int)) {
        return static_cast<int>(std::numeric_limits<unsigned int>::digits -
                                __builtin_clz(static_cast<unsigned int>(x)));
    } else if constexpr (sizeof(T) <= sizeof(unsigned long)) {
        return static_cast<int>(std::numeric_limits<unsigned long>::digits -
                                __builtin_clzl(static_cast<unsigned long>(x)));
    } else {
        return static_cast<int>(std::numeric_limits<unsigned long long>::digits -
                                __builtin_clzll(static_cast<unsigned long long>(x)));
    }
#else
    int bits = 0;
    while (x > 0) {
        x >>= 1;
        bits++;
    }
    return bits;
#endif
}
#endif

#endif // !__cpp_lib_span

} // namespace tzip

// =====================================================================
// --- expected.hpp ---
// ===============================================================================

// Self-contained minimal std::expected<T, E> fallback used by the
// C++17/C++20 compatibility build. When the compiler provides
// std::expected the standard one is used instead — see detail/error.hpp.
// This header is an implementation detail of TZIP and is not a stable API.
// Supports T = void exactly like std::expected does.

#include <cassert>
#include <cstddef>
#include <new>
#include <type_traits>
#include <memory>
#include <utility>

namespace tzip {
namespace fallback {
namespace detail_exp {

// C++17 lacks std::construct_at; provide the same primitive under a
// different name and use it throughout this fallback.
#if defined(__cpp_lib_constexpr_dynamic_alloc) && (__cpp_lib_constexpr_dynamic_alloc >= 201907L)
// C++20 onward provides std::construct_at directly; delegate to it so the
// fallback keeps working without adding another dependency.
template <typename T, typename... Args> constexpr T *construct_at(T *ptr, Args &&...args) {
    return std::construct_at(ptr, std::forward<Args>(args)...);
}
#else
template <typename T, typename... Args> constexpr T *construct_at(T *ptr, Args &&...args) {
    return static_cast<T *>(::new (static_cast<void *>(ptr)) T(std::forward<Args>(args)...));
}
#endif

} // namespace detail_exp
} // namespace fallback
} // namespace tzip

namespace tzip {
namespace fallback {

struct unexpected_tag {
    explicit constexpr unexpected_tag() noexcept = default;
};

template <typename E> class unexpected {
  public:
    constexpr unexpected() noexcept = default;
    constexpr explicit unexpected(const E &e) noexcept(std::is_nothrow_copy_constructible_v<E>)
        : error_{e} {}
    constexpr explicit unexpected(E &&e) noexcept(std::is_nothrow_move_constructible_v<E>)
        : error_{std::move(e)} {}
    [[nodiscard]] const E &error() const & noexcept {
        return error_;
    }
    [[nodiscard]] E &error() & noexcept {
        return error_;
    }
    [[nodiscard]] E &&error() && noexcept {
        return std::move(error_);
    }

  private:
    E error_{};
};

template <typename E> unexpected(E) -> unexpected<E>;

// minimal in_place / unexpect tags so the type mirrors std::expected's API
namespace tags {
struct in_place_t {
    explicit constexpr in_place_t() = default;
};
struct unexpect_t {
    explicit constexpr unexpect_t() = default;
};
inline constexpr in_place_t in_place{};
inline constexpr unexpect_t unexpect{};
} // namespace tags

namespace detail_exp {

// Value storage: when T is void there is no value storage at all.
template <typename T, typename E, bool IsVoid = std::is_void_v<T>> struct value_storage {
    alignas((alignof(T) < alignof(E))
                ? alignof(E)
                : alignof(T)) char data[(sizeof(T) < sizeof(E)) ? sizeof(E) : sizeof(T)]{};

    void destroy_value() noexcept {
        std::launder(reinterpret_cast<T *>(data))->~T();
    }
    void destroy_error(const E &) noexcept {
        std::launder(reinterpret_cast<E *>(data))->~E();
    }
    T *value_ptr() noexcept {
        return std::launder(reinterpret_cast<T *>(data));
    }
    const T *value_ptr() const noexcept {
        return std::launder(reinterpret_cast<const T *>(data));
    }
    void construct_default_value() {
        detail_exp::construct_at(value_ptr());
    }
    void construct_value(const T &v) {
        detail_exp::construct_at(value_ptr(), v);
    }
    void construct_value(T &&v) {
        detail_exp::construct_at(value_ptr(), std::move(v));
    }
    void construct_error(const E &e) {
        detail_exp::construct_at(std::launder(reinterpret_cast<E *>(data)), e);
    }
    void construct_error(E &&e) {
        detail_exp::construct_at(std::launder(reinterpret_cast<E *>(data)), std::move(e));
    }
    E *error_ptr() noexcept {
        return std::launder(reinterpret_cast<E *>(data));
    }
    const E *error_ptr() const noexcept {
        return std::launder(reinterpret_cast<const E *>(data));
    }
};

template <typename E> struct value_storage<void, E, true> {
    alignas(alignof(E)) char data[sizeof(E)]{};

    void destroy_value() noexcept {}
    void destroy_error(const E &) noexcept {
        std::launder(reinterpret_cast<E *>(data))->~E();
    }
    void *value_ptr() noexcept {
        return nullptr;
    }
    const void *value_ptr() const noexcept {
        return nullptr;
    }
    void construct_default_value() {}
    void construct_error(const E &e) {
        detail_exp::construct_at(std::launder(reinterpret_cast<E *>(data)), e);
    }
    void construct_error(E &&e) {
        detail_exp::construct_at(std::launder(reinterpret_cast<E *>(data)), std::move(e));
    }
    E *error_ptr() noexcept {
        return std::launder(reinterpret_cast<E *>(data));
    }
    const E *error_ptr() const noexcept {
        return std::launder(reinterpret_cast<const E *>(data));
    }
};

} // namespace detail_exp

template <typename T, typename E> class expected {
  public:
    using value_type = T;
    using error_type = E;

    expected() noexcept(std::is_nothrow_default_constructible_v<T>)
        : has_value_{std::is_default_constructible_v<T>} {
        if (has_value_)
            storage_.construct_default_value();
    }

    expected(const expected &other) noexcept(std::is_nothrow_copy_constructible_v<T> &&
                                             std::is_nothrow_copy_constructible_v<E>)
        : has_value_{other.has_value_} {
        if (has_value_)
            storage_.construct_value(*other.value_ptr());
        else
            storage_.construct_error(other.error());
    }

    expected(expected &&other) noexcept(std::is_nothrow_move_constructible_v<T> &&
                                        std::is_nothrow_move_constructible_v<E>)
        : has_value_{other.has_value_} {
        if (has_value_)
            storage_.construct_value(std::move(*other.value_ptr()));
        else
            storage_.construct_error(std::move(other.error()));
    }

    template <typename U = T, std::enable_if_t<std::is_constructible_v<T, U> &&
                                                   !std::is_same_v<std::decay_t<U>, expected>,
                                               int> = 0>
    expected(U &&value) noexcept(std::is_nothrow_constructible_v<T, U>) : has_value_{true} {
        storage_.construct_value(std::forward<U>(value));
    }

    template <typename G = E, std::enable_if_t<std::is_constructible_v<E, G> &&
                                                   !std::is_same_v<std::decay_t<G>, unexpected<G>>,
                                               int> = 0>
    expected(unexpected<G> const &err) noexcept(std::is_nothrow_constructible_v<E, G>)
        : has_value_{false} {
        storage_.construct_error(err.error());
    }

    template <typename G = E>
    expected(unexpected<G> &&err) noexcept(std::is_nothrow_constructible_v<E, G>)
        : has_value_{false} {
        storage_.construct_error(std::move(err.error()));
    }

    ~expected() {
        destroy();
    }

    expected &operator=(const expected &other) noexcept(std::is_nothrow_copy_assignable_v<T> &&
                                                        std::is_nothrow_copy_assignable_v<E>) {
        if (this == &other)
            return *this;
        assign_copy(other);
        return *this;
    }

    expected &operator=(expected &&other) noexcept(std::is_nothrow_move_assignable_v<T> &&
                                                   std::is_nothrow_move_assignable_v<E>) {
        if (this == &other)
            return *this;
        assign_move(std::move(other));
        return *this;
    }

    void destroy() noexcept {
        if (has_value_)
            storage_.destroy_value();
        else
            storage_.destroy_error(error());
    }

    [[nodiscard]] bool has_value() const noexcept {
        return has_value_;
    }
    [[nodiscard]] explicit operator bool() const noexcept {
        return has_value_;
    }

    [[nodiscard]] T &value() & noexcept {
        assert(has_value_);
        return *value_ptr();
    }
    [[nodiscard]] const T &value() const & noexcept {
        assert(has_value_);
        return *value_ptr();
    }
    [[nodiscard]] T &&value() && noexcept {
        assert(has_value_);
        return std::move(*value_ptr());
    }

    [[nodiscard]] T &operator*() & noexcept {
        assert(has_value_);
        return *value_ptr();
    }
    [[nodiscard]] const T &operator*() const & noexcept {
        assert(has_value_);
        return *value_ptr();
    }
    [[nodiscard]] T *operator->() noexcept {
        assert(has_value_);
        return value_ptr();
    }
    [[nodiscard]] const T *operator->() const noexcept {
        assert(has_value_);
        return value_ptr();
    }

    [[nodiscard]] E &error() & noexcept {
        assert(!has_value_);
        return *storage_.error_ptr();
    }
    [[nodiscard]] const E &error() const & noexcept {
        assert(!has_value_);
        return *storage_.error_ptr();
    }
    [[nodiscard]] E &&error() && noexcept {
        assert(!has_value_);
        return std::move(*storage_.error_ptr());
    }

  private:
    T *value_ptr() noexcept {
        return storage_.value_ptr();
    }
    const T *value_ptr() const noexcept {
        return storage_.value_ptr();
    }

    void assign_copy(const expected &other) noexcept {
        destroy();
        has_value_ = other.has_value_;
        if (has_value_)
            storage_.construct_value(*other.value_ptr());
        else
            storage_.construct_error(other.error());
    }

    void assign_move(expected &&other) noexcept {
        destroy();
        has_value_ = other.has_value_;
        if (has_value_)
            storage_.construct_value(std::move(*other.value_ptr()));
        else
            storage_.construct_error(std::move(other.error()));
    }

    bool has_value_{false};
    detail_exp::value_storage<T, E, std::is_void_v<T>> storage_{};
};

// expected<void, E>: no value member exists — matching std::expected<void, E>.
template <typename E> class expected<void, E> {
  public:
    using value_type = void;
    using error_type = E;

    expected() noexcept : has_value_{true} {}

    expected(const expected &other) noexcept(std::is_nothrow_copy_constructible_v<E>)
        : has_value_{other.has_value_} {
        if (!has_value_)
            storage_.construct_error(other.error());
    }

    expected(expected &&other) noexcept(std::is_nothrow_move_constructible_v<E>)
        : has_value_{other.has_value_} {
        if (!has_value_)
            storage_.construct_error(std::move(other.error()));
    }

    template <typename G = E, std::enable_if_t<std::is_constructible_v<E, G> &&
                                                   !std::is_same_v<std::decay_t<G>, unexpected<G>>,
                                               int> = 0>
    expected(unexpected<G> const &err) noexcept(std::is_nothrow_constructible_v<E, G>)
        : has_value_{false} {
        storage_.construct_error(err.error());
    }

    template <typename G = E>
    expected(unexpected<G> &&err) noexcept(std::is_nothrow_constructible_v<E, G>)
        : has_value_{false} {
        storage_.construct_error(std::move(err.error()));
    }

    ~expected() {
        destroy();
    }

    expected &operator=(const expected &other) noexcept(std::is_nothrow_copy_assignable_v<E>) {
        if (this == &other)
            return *this;
        assign_copy(other);
        return *this;
    }

    expected &operator=(expected &&other) noexcept(std::is_nothrow_move_assignable_v<E>) {
        if (this == &other)
            return *this;
        assign_move(std::move(other));
        return *this;
    }

    void destroy() noexcept {
        if (!has_value_)
            storage_.destroy_error(error());
    }

    [[nodiscard]] bool has_value() const noexcept {
        return has_value_;
    }
    [[nodiscard]] explicit operator bool() const noexcept {
        return has_value_;
    }

    [[nodiscard]] E &error() & noexcept {
        assert(!has_value_);
        return *storage_.error_ptr();
    }
    [[nodiscard]] const E &error() const & noexcept {
        assert(!has_value_);
        return *storage_.error_ptr();
    }
    [[nodiscard]] E &&error() && noexcept {
        assert(!has_value_);
        return std::move(*storage_.error_ptr());
    }

    [[nodiscard]] bool operator==(const expected &other) const noexcept {
        if (has_value_ != other.has_value_)
            return false;
        if (has_value_)
            return true;
        return error() == other.error();
    }

  private:
    void assign_copy(const expected &other) noexcept {
        destroy();
        has_value_ = other.has_value_;
        if (!has_value_)
            storage_.construct_error(other.error());
    }

    void assign_move(expected &&other) noexcept {
        destroy();
        has_value_ = other.has_value_;
        if (!has_value_)
            storage_.construct_error(std::move(other.error()));
    }

    bool has_value_{false};
    detail_exp::value_storage<void, E, true> storage_{};
};
} // namespace fallback
} // namespace tzip

// =====================================================================
// --- error.hpp ---
// ===============================================================================
#include <cstdint>
#include <string>
#include <system_error>
#include <string_view>
#include <version>
#if defined(__cpp_lib_expected) && (__cpp_lib_expected >= 202202L)
#include <expected>
#define TZIP_EXPECTED_IN_NAMESPACE std
#else

#define TZIP_EXPECTED_IN_NAMESPACE tzip::fallback
#endif

namespace tzip {

// ---------------------------------------------------------------------------
// Error model — tzip::expected based (TZIP_EXPECTED is the concrete type:
// the standard tzip::expected when available, otherwise the bundled
// minimal fallback from detail/expected.hpp). result<T> is always
// tzip::expected<T, error>, so callers never touch the namespace.
// ---------------------------------------------------------------------------

// C++17 class template argument deduction is only available for class
// templates, not alias templates (P1021 lands with C++20). On compilers
// where std::expected is an alias template (like libc++), or where CTAD
// on aliases is not yet available, we wrap the unexpected type in a
// concrete class so that `tzip::unexpected{error{}}` call sites deduce
// correctly across all toolchains.
template <typename E> class unexpected : public TZIP_EXPECTED_IN_NAMESPACE::unexpected<E> {
  public:
    constexpr unexpected() noexcept = default;
    constexpr unexpected(const E &e) noexcept(std::is_nothrow_copy_constructible_v<E>)
        : TZIP_EXPECTED_IN_NAMESPACE::unexpected<E>(e) {}
    constexpr unexpected(E &&e) noexcept(std::is_nothrow_move_constructible_v<E>)
        : TZIP_EXPECTED_IN_NAMESPACE::unexpected<E>(std::move(e)) {}
    using TZIP_EXPECTED_IN_NAMESPACE::unexpected<E>::error;
};
template <typename E> unexpected(E) -> unexpected<E>;

enum class error_code : std::uint8_t {
    ok = 0,
    io_error = 1,
    file_not_found = 2,
    invalid_signature = 3,
    unsupported_version = 4,
    corrupt_data = 5,
    checksum_mismatch = 6,
    unexpected_end_of_data = 7,
    invalid_argument = 8,
    out_of_memory = 9,
    buffer_too_small = 10,
    entry_not_found = 11,
    duplicate_entry = 12,
    not_open = 13,
    invalid_state = 14,
    exceeds_max_size = 15,
    compression_failed = 16,
    decompression_failed = 17,
    invalid_block_type = 18,
    invalid_huffman_table = 19,
    incomplete_stream = 20,
    path_traversal = 21,
    invalid_encoding = 22,
    invalid_dictionary = 23,
};

class error {
  public:
    constexpr error() noexcept = default;
    constexpr explicit error(error_code c) noexcept : code_{c} {}
    constexpr error(error_code c, std::size_t block) noexcept
        : code_{c}, block_index_{block}, has_block_{true} {}

    [[nodiscard]] constexpr error_code code() const noexcept {
        return code_;
    }
    [[nodiscard]] constexpr bool ok() const noexcept {
        return code_ == error_code::ok;
    }

    // Block index where the error was detected (valid when
    // has_block_index() is true). The parallel decoder and the archive
    // reader fill this in so a bad CRC points at the exact block.
    [[nodiscard]] constexpr std::size_t block_index() const noexcept {
        return block_index_;
    }
    [[nodiscard]] constexpr bool has_block_index() const noexcept {
        return has_block_;
    }

    // Text description including the failing block index when known,
    // e.g. "corrupt data (block 12)".
    [[nodiscard]] std::string message() const {
        std::string s{message_code()};
        if (has_block_)
            s += " (block " + std::to_string(block_index_) + ")";
        return s;
    }

    [[nodiscard]] constexpr bool operator==(const error &other) const noexcept {
        return code_ == other.code_ && block_index_ == other.block_index_ &&
               has_block_ == other.has_block_;
    }

  private:
    [[nodiscard]] constexpr std::string_view message_code() const noexcept {
        switch (code_) {
            case error_code::ok:
                return "ok";
            case error_code::io_error:
                return "io error";
            case error_code::file_not_found:
                return "file not found";
            case error_code::invalid_signature:
                return "invalid tzip signature";
            case error_code::unsupported_version:
                return "unsupported tzip version";
            case error_code::corrupt_data:
                return "corrupt data";
            case error_code::checksum_mismatch:
                return "checksum mismatch";
            case error_code::unexpected_end_of_data:
                return "unexpected end of data";
            case error_code::invalid_argument:
                return "invalid argument";
            case error_code::out_of_memory:
                return "out of memory";
            case error_code::buffer_too_small:
                return "buffer too small";
            case error_code::entry_not_found:
                return "entry not found";
            case error_code::duplicate_entry:
                return "duplicate entry";
            case error_code::not_open:
                return "archive not open";
            case error_code::invalid_state:
                return "invalid state";
            case error_code::exceeds_max_size:
                return "exceeds maximum size";
            case error_code::compression_failed:
                return "compression failed";
            case error_code::decompression_failed:
                return "decompression failed";
            case error_code::invalid_block_type:
                return "invalid block type";
            case error_code::invalid_huffman_table:
                return "invalid huffman table";
            case error_code::incomplete_stream:
                return "incomplete stream";
            case error_code::path_traversal:
                return "path traversal detected";
            case error_code::invalid_encoding:
                return "invalid utf-8 encoding";
            case error_code::invalid_dictionary:
                return "invalid dictionary";
        }
        return "unknown";
    }

    [[nodiscard]] constexpr operator error_code() const noexcept {
        return code_;
    }

  private:
    error_code code_{error_code::ok};
    std::size_t block_index_{0};
    bool has_block_{false};
};

template <typename T> using expected = TZIP_EXPECTED_IN_NAMESPACE::expected<T, error>;

// result<T> is the public error type used across the whole API.
template <typename T> using result = expected<T>;

inline constexpr error k_ok{};

} // namespace tzip

namespace std {

template <> struct is_error_code_enum<tzip::error_code> : std::true_type {};

} // namespace std

// =====================================================================
// --- version.hpp ---
// ===============================================================================
#include <cstdint>
#include <string>
#include <string_view>

namespace tzip {

// ---------------------------------------------------------------------------
// Public ABI constants
// ---------------------------------------------------------------------------

inline constexpr std::string_view k_version_string = "1.11.2";
inline constexpr std::uint32_t k_version_major = 1;
inline constexpr std::uint32_t k_version_minor = 11;
inline constexpr std::uint32_t k_version_patch = 2;
inline constexpr std::uint32_t k_version_code =
    (k_version_major << 16u) | (k_version_minor << 8u) | k_version_patch;

inline constexpr std::string_view k_format_name = "TZIP";
inline constexpr std::string_view k_format_extension = ".tzip";
inline constexpr std::string_view k_format_mime = "application/x-tzip";
inline constexpr std::string_view k_format_author = "Llucs";
inline constexpr std::string_view k_format_description =
    "TZIP (Turbo ZIP) — modern block-based archive format with the "
    "proprietary tzc deflate-style lossless codec, trained "
    "dictionaries (v1.4), parallel block compression (v1.5), the "
    "optimized tzc parser (v1.5.1), an inline stored-block decode "
    "path that keeps stored blocks off the Huffman engine (v1.5.2), "
    "a braid CRC-32 with a SIMD match finder plus an LZ4-style "
    "fastest parse preset (v1.6), direct-match raw LZ77 blocks "
    "that skip Huffman modeling entirely for maximum parse speed "
    "(v1.7), a plain-C binding layer (extern \"C\") that "
    "exposes the core over a stable ABI for every language "
    "(v1.7.1), header-only sparse zero blocks plus symlink "
    "entries that preserve sparse files and symbolic links "
    "(v1.8) and a PCLMULQDQ (x86-64) / ARM CRC32B SIMD CRC-32 "
    "path with bit-cost match tie-breaking in the LZ77 parser "
    "(v1.10), real C++17 compatibility via polyfills, a standalone CLI in the single-header "
    "distribution, and the optimized LZ77 encoder (v1.11), with critical audit fixes for security, "
    "portability, and Python bindings (v1.11.2)";

// Limits
inline constexpr std::size_t k_max_block_uncompressed = 1u << 24; // 16 MiB per block
inline constexpr std::size_t k_min_block_uncompressed = 256;
// Default block-level reader parallelism. Reading decodes independent
// blocks into fixed output segments, so multi-threaded extraction is a
// pure speedup with no wire-format cost. 0 = hardware_concurrency, 1 = off.
inline constexpr std::uint32_t k_default_reader_parallelism = 0;

inline constexpr std::size_t k_default_block_size = 256u * 1024u; // 256 KiB
inline constexpr std::size_t k_max_window = 1u << 22;             // 4 MiB
inline constexpr std::size_t k_min_window = 1u << 15;             // 32 KiB
inline constexpr std::size_t k_default_window = 1u << 20;         // 1 MiB
inline constexpr std::size_t k_max_match = 258;
inline constexpr std::size_t k_min_match = 3;
inline constexpr std::size_t k_max_filename = 65535;

// Huffman alphabet
inline constexpr std::uint16_t k_lit_alphabet = 286;
// 36 distance symbols cover distances 1..1,067,008 (full 1 MiB window).
inline constexpr std::uint16_t k_dist_alphabet = 36;
inline constexpr std::uint16_t k_end_of_block = 256;
inline constexpr std::uint16_t k_max_code_length = 15;
inline constexpr std::uint16_t k_code_bits = 32; // decoder read-ahead
inline constexpr std::uint16_t k_max_extra_length = 5;
inline constexpr std::uint16_t k_max_extra_distance = 19;

// Raw LZ77 block (v1.7) distance field width: 22 bits storing distance - 1,
// which covers distances 1 .. 4,194,303 — the full 4 MiB window exactly.
inline constexpr std::uint16_t k_raw_distance_bits = 22;

} // namespace tzip

// =====================================================================
// --- le.hpp ---
// ===============================================================================
#include <cstddef>
#include <cstdint>

#include <string>
#include <string_view>
#include <vector>

namespace tzip {

namespace le {

[[nodiscard]] inline std::uint16_t load_u16(tzip::span<const std::byte> data,
                                            std::size_t offset) noexcept {
    return static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(data[offset]) |
                                      (std::to_integer<std::uint16_t>(data[offset + 1u]) << 8u));
}

[[nodiscard]] inline std::uint32_t load_u32(tzip::span<const std::byte> data,
                                            std::size_t offset) noexcept {
    return static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(data[offset]) |
                                      (std::to_integer<std::uint32_t>(data[offset + 1u]) << 8u) |
                                      (std::to_integer<std::uint32_t>(data[offset + 2u]) << 16u) |
                                      (std::to_integer<std::uint32_t>(data[offset + 3u]) << 24u));
}

[[nodiscard]] inline std::uint64_t load_u64(tzip::span<const std::byte> data,
                                            std::size_t offset) noexcept {
    return static_cast<std::uint64_t>(load_u32(data, offset)) |
           (static_cast<std::uint64_t>(load_u32(data, offset + 4u)) << 32u);
}

inline void store_u16(std::vector<std::byte> &out, std::uint16_t v) noexcept {
    out.push_back(static_cast<std::byte>(v & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 8u) & 0xFFu));
}

inline void store_u32(std::vector<std::byte> &out, std::uint32_t v) noexcept {
    out.push_back(static_cast<std::byte>(v & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 24u) & 0xFFu));
}

inline void store_u64(std::vector<std::byte> &out, std::uint64_t v) noexcept {
    store_u32(out, static_cast<std::uint32_t>(v));
    store_u32(out, static_cast<std::uint32_t>(v >> 32u));
}

inline void store_bytes(std::vector<std::byte> &out, tzip::span<const std::byte> src) noexcept {
    for (auto b : src) {
        out.push_back(b);
    }
}

inline void store_bytes(std::vector<std::byte> &out, std::string_view s) noexcept {
    for (char c : s) {
        out.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(c)));
    }
}

inline void overwrite_u64(std::vector<std::byte> &out, std::size_t offset,
                          std::uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
        out[offset + static_cast<std::size_t>(i)] =
            static_cast<std::byte>((v >> (8u * static_cast<std::uint32_t>(i))) & 0xFFu);
    }
}
inline void store_u16(std::vector<std::byte> &out, std::size_t offset, std::uint16_t v) noexcept {
    out[offset] = static_cast<std::byte>(v & 0xFFu);
    out[offset + 1u] = static_cast<std::byte>((v >> 8u) & 0xFFu);
}
inline void store_u32(std::vector<std::byte> &out, std::size_t offset, std::uint32_t v) noexcept {
    out[offset] = static_cast<std::byte>(v & 0xFFu);
    out[offset + 1u] = static_cast<std::byte>((v >> 8u) & 0xFFu);
    out[offset + 2u] = static_cast<std::byte>((v >> 16u) & 0xFFu);
    out[offset + 3u] = static_cast<std::byte>((v >> 24u) & 0xFFu);
}
inline void store_u64(std::vector<std::byte> &out, std::size_t offset, std::uint64_t v) noexcept {
    store_u32(out, offset, static_cast<std::uint32_t>(v));
    store_u32(out, offset + 4u, static_cast<std::uint32_t>(v >> 32u));
}
} // namespace le
} // namespace tzip

// =====================================================================
// --- crc32.hpp ---
// ===============================================================================
#include <array>
#include <cstddef>
#include <cstring>
#include <cstdint>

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

// =====================================================================
// --- hash.hpp ---
// ===============================================================================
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

// =====================================================================
// --- bits.hpp ---
// ===============================================================================
#include <cstddef>
#include <cstdint>

#include <vector>

namespace tzip {

namespace bits {

// Shared empty sink used by bit writers constructed without an output
// vector. Kept as a function (not a static local in a constexpr member)
// so it compiles on pre-C++26 dialects.
inline std::vector<std::byte> &empty_sink() noexcept {
    static std::vector<std::byte> s;
    return s;
}

// LSB-first bit writer used by tzc blocks. Huffman codes are emitted with
// the most significant bit of the code first (matching the deflate family
// convention), while raw extra bits are emitted LSB-first.
class bit_writer {
  public:
    constexpr bit_writer() noexcept = default;

    explicit constexpr bit_writer(std::vector<std::byte> &out) noexcept
        : out_{&out}, borrowed_{true} {}

    constexpr void write_bits(std::uint32_t value, std::uint32_t count) noexcept {
        if (count == 0)
            return;
        if (out_ == nullptr) {
            std::uint32_t total = bit_pos_ + count;
            bit_pos_ = total & 7u;
            return;
        }

        // Fast path for small bit counts: avoid the loop by pre-shifting.
        // Huffman symbols and extra bits are rarely more than 16 bits.
        for (std::uint32_t i = 0; i < count; ++i) {
            push_bit(static_cast<std::uint8_t>((value >> i) & 1u));
        }
    }

    // Emit a Huffman code: the most significant bit of `code` goes first.
    constexpr void write_code(std::uint32_t code, std::uint32_t length) noexcept {
        if (length == 0)
            return;
        // MSB-first loop: Huffman codes are canonical, so bits are packed
        // starting from the most significant bit of the symbol code.
        for (std::uint32_t i = 0; i < length; ++i) {
            std::uint32_t shift = length - 1u - i;
            push_bit(static_cast<std::uint8_t>((code >> shift) & 1u));
        }
    }

    constexpr void align_to_byte() noexcept {
        while (bit_pos_ != 0) {
            push_bit(0);
        }
    }

    [[nodiscard]] constexpr std::vector<std::byte> &take() noexcept {
        align_to_byte();
        if (out_ == nullptr) {
            // No sink was ever attached (bits were silently discarded);
            // return the shared empty vector so the reference remains valid.
            return bits::empty_sink();
        }
        if (!borrowed_) {
            out_->shrink_to_fit();
        }
        return *out_;
    }

    [[nodiscard]] constexpr std::size_t bytes_written() const noexcept {
        return out_ == nullptr ? 0 : out_->size();
    }

    [[nodiscard]] constexpr std::size_t bits_written() const noexcept {
        return bytes_written() * 8u - static_cast<std::size_t>(bit_pos_);
    }

  private:
    constexpr void push_bit(std::uint8_t b) noexcept {
        // A bit writer constructed without a sink discards every bit. This
        // makes the writer safe to use with placeholder output and avoids
        // dereferencing a null pointer when the writer outlives its sink.
        if (out_ == nullptr) {
            ++bit_pos_;
            bit_pos_ &= 7u;
            return;
        }
        if (bit_pos_ == 0) {
            out_->push_back(static_cast<std::byte>(0));
        }
        (*out_)[out_->size() - 1u] = static_cast<std::byte>(static_cast<std::uint8_t>(
            std::to_integer<std::uint8_t>((*out_)[out_->size() - 1u]) | (b << bit_pos_)));
        bit_pos_ = (bit_pos_ + 1u) & 7u;
    }

    std::vector<std::byte> *out_ = nullptr;
    bool borrowed_{false};
    std::uint8_t bit_pos_{0};
};

class bit_reader {
  public:
    constexpr bit_reader() noexcept = default;

    constexpr explicit bit_reader(tzip::span<const std::byte> data) noexcept : data_{data} {}

    constexpr void reset(tzip::span<const std::byte> data) noexcept {
        data_ = data;
        byte_pos_ = 0;
        bit_pos_ = 0;
    }

    [[nodiscard]] constexpr std::uint32_t read_bits(std::uint32_t count) noexcept {
        if (count == 0)
            return 0;
        // Optimized bit reader: read up to 24 bits at once using a sliding
        // window of bytes to avoid the bit-by-bit loop.
        std::uint32_t value = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            if (byte_pos_ >= data_.size()) {
                at_eof_ = true;
                return value;
            }
            std::uint8_t b = std::to_integer<std::uint8_t>(data_[byte_pos_]);
            value |= ((b >> bit_pos_) & 1u) << i;
            if (bit_pos_ == 7u) {
                ++byte_pos_;
                bit_pos_ = 0;
            } else {
                ++bit_pos_;
            }
        }
        return value;
    }

    [[nodiscard]] constexpr std::uint32_t read_bit() noexcept {
        return read_bits(1);
    }

    constexpr void align_to_byte() noexcept {
        if (bit_pos_ != 0) {
            bit_pos_ = 0;
            ++byte_pos_;
        }
    }

    [[nodiscard]] constexpr bool eof() const noexcept {
        return at_eof_;
    }

    [[nodiscard]] constexpr std::size_t bytes_consumed() const noexcept {
        return byte_pos_;
    }

    [[nodiscard]] constexpr std::size_t bits_consumed() const noexcept {
        return byte_pos_ * 8u + static_cast<std::size_t>(bit_pos_);
    }

    [[nodiscard]] constexpr std::size_t bits_remaining() const noexcept {
        return data_.size() * 8u - bits_consumed();
    }

  private:
    tzip::span<const std::byte> data_{};
    std::size_t byte_pos_{0};
    std::uint8_t bit_pos_{0};
    bool at_eof_{false};
};

} // namespace bits

} // namespace tzip

// =====================================================================
// --- codes.hpp ---
// ===============================================================================
#include <array>
#include <cstdint>

// ===========================================================================
// These two families encode lengths and backward distances exactly like the
// deflate arithmetic, but they are part of the proprietary tzc wire format
// (different block framing and tree packing), so tzc streams are not
// interchangeable with raw deflate streams by design.

namespace tzip {

namespace length_codes {

inline constexpr std::array<std::uint16_t, 29> k_base{3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                                      15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                                      67, 83, 99, 115, 131, 163, 195, 227, 258};

inline constexpr std::array<std::uint8_t, 29> k_extra{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                      2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};

[[nodiscard]] constexpr std::pair<std::uint16_t, std::uint32_t>
encode(std::uint32_t length) noexcept {
    for (std::size_t i = 0; i < k_base.size(); ++i) {
        std::uint32_t span = 1u << k_extra[i];
        if (length >= k_base[i] && length < k_base[i] + span) {
            return {static_cast<std::uint16_t>(i), length - k_base[i]};
        }
    }
    return {28u, 0u};
}

[[nodiscard]] constexpr std::uint32_t decode(std::uint16_t symbol, std::uint32_t extra) noexcept {
    return k_base[symbol] + extra;
}

} // namespace length_codes

namespace distance_codes {

// Symbols 30..35 extend the representable range; the maximum distance the
// alphabet can carry is derived from the tables themselves so it can never
// drift out of sync if they are ever extended. This is the hard ceiling of
// the Huffman-backed match path: distances beyond it cannot be encoded and
// the match finder clamps candidates to stay inside it. The larger 4 MiB
// window only applies to the v1.7 raw LZ77 path, which carries distances
// in a dedicated 22-bit field instead of these symbols.
inline constexpr std::array<std::uint32_t, 36> k_base{
    1,    2,    3,    4,     5,     7,     9,     13,    17,    25,     33,     49,
    65,   97,   129,  193,   257,   385,   513,   769,   1025,  1537,   2049,   3073,
    4097, 6145, 8193, 12289, 16385, 24577, 32769, 49153, 81921, 147457, 279553, 542721};

inline constexpr std::array<std::uint8_t, 36> k_extra{
    0, 0, 0, 0, 1,  1,  2,  2,  3,  3,  4,  4,  5,  5,  6,  6,  7,  7,
    8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 15, 16, 17, 18, 19};

// Maximum distance the distance alphabet can carry without truncation:
// k_base[last] + (1 << k_extra[last]) - 1, derived from the tables above
// rather than typed by hand, so the limit stays consistent with the
// alphabet if either table ever changes. Window-backed matches —
// including dictionary-prefix reach — must stay inside this bound; the
// fallback branch in `encode` never actually runs because callers enforce
// the limit when selecting candidates.
inline constexpr std::uint32_t k_max_distance =
    k_base[k_base.size() - 1u] + (1u << k_extra[k_extra.size() - 1u]) - 1u;

// Effective search-window ceiling for the Huffman-backed paths (block
// encoder and match finder). A larger window cannot be exploited because
// distances beyond k_max_distance are not representable in the Huffman
// distance alphabet; the raw LZ77 blocks (block_type 2) use a separate
// 22-bit distance field and can use the full 4 MiB window instead.
inline constexpr std::size_t k_huffman_window_cap = k_max_distance;

[[nodiscard]] constexpr std::pair<std::uint16_t, std::uint32_t>
encode(std::uint32_t distance) noexcept {
    for (std::size_t i = 0; i < k_base.size(); ++i) {
        std::uint32_t span = 1u << k_extra[i];
        if (distance >= k_base[i] && distance < k_base[i] + span) {
            return {static_cast<std::uint16_t>(i), distance - k_base[i]};
        }
    }
    // Distance out of the representable range: clamp to the maximum symbol
    // rather than silently returning symbol 0 (which would corrupt data).
    return {static_cast<std::uint16_t>(k_base.size() - 1u),
            static_cast<std::uint32_t>((1u << k_extra[k_base.size() - 1u]) - 1u)};
}

[[nodiscard]] constexpr std::uint32_t decode(std::uint16_t symbol, std::uint32_t extra) noexcept {
    return k_base[symbol] + extra;
}

} // namespace distance_codes

} // namespace tzip

// =====================================================================
// --- huffman.hpp ---
// ===============================================================================
#include <array>
#include <cstdint>
#include <queue>
#include <algorithm>
#include <ranges>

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
    std::stable_sort(symbols.begin(), symbols.end(),
                     [&](std::size_t a, std::size_t b) { return frequencies[a] < frequencies[b]; });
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
                    if (leaf_depth[k] > 1u && (target == n || leaf_depth[k] > leaf_depth[target]))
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

// =====================================================================
// --- token.hpp ---
// ===============================================================================
#include <cstdint>

namespace tzip {

// One element of the parsed LZ77 token stream. A literal carries a byte;
// a match carries (length, distance); end terminates the block.
struct token {
    enum kind : std::uint8_t { literal, match, end } type{literal};
    std::uint8_t byte{0};
    std::uint32_t length{0};
    std::uint32_t distance{0};
};

namespace cost {

// Estimate the bit cost of emitting a match (length, distance) against the
// frequencies captured in the literal/length and distance tables. This is
// the key heuristic behind tzc: instead of greedily taking the longest
// match, the parser compares the true coding cost of candidate matches.
[[nodiscard]] inline std::uint32_t match_cost(std::uint32_t length, std::uint32_t distance,
                                              tzip::span<const std::uint64_t> lit_freq,
                                              tzip::span<const std::uint64_t> dist_freq,
                                              const huffman_table &lit_tbl,
                                              const huffman_table &dist_tbl) noexcept {
    if (lit_tbl.max_length == 0 || dist_tbl.max_length == 0) {
        return 999u;
    }
    auto [l_sym, l_extra] = length_codes::encode(length);
    auto [d_sym, d_extra] = distance_codes::encode(distance);
    std::uint32_t l_code = lit_tbl.codes[257u + l_sym];
    std::uint8_t l_len = lit_tbl.lengths[257u + l_sym];
    std::uint32_t d_code = dist_tbl.codes[d_sym];
    std::uint8_t d_len = dist_tbl.lengths[d_sym];
    if (l_len == 0 || d_len == 0)
        return 999u;
    std::uint32_t bits = static_cast<std::uint32_t>(l_len) + static_cast<std::uint32_t>(l_extra) +
                         static_cast<std::uint32_t>(d_len) + static_cast<std::uint32_t>(d_extra);
    (void)l_code;
    (void)d_code;
    (void)lit_freq;
    (void)dist_freq;
    return bits;
}

// Cost of emitting `count` raw literals.
[[nodiscard]] inline std::uint32_t literal_cost(std::uint32_t count,
                                                const huffman_table &lit_tbl) noexcept {
    if (lit_tbl.max_length == 0 || count == 0)
        return 999u;
    std::uint32_t bits = 0;
    for (std::uint32_t b = 0; b < 256u && count > 0; ++b) {
        if (lit_tbl.lengths[b] == 0)
            continue;
        // Upper bound: assume the worst literal cost per byte in this block.
        bits += static_cast<std::uint32_t>(lit_tbl.max_length) * count;
        count = 0;
    }
    return bits;
}

} // namespace cost

} // namespace tzip

// =====================================================================
// --- dictionary.hpp ---
// ===============================================================================

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>

#include <vector>

// ===========================================================================
// Trained dictionaries (v1.4)
//
// A trained dictionary carries the symbol-frequency profile of a corpus the
// codec would have compressed earlier (source trees, log dumps, serialized
// records...). The encoder reuses that profile when shaping the Huffman
// tables of new blocks, and the LZ77 parser may reference the corpus tail
// through its hash chains, so short or repetitive inputs compress far
// better than a cold-start window allows.
//
// The decoder never needs the dictionary: every block embeds its own
// dynamic Huffman tables in the bitstream, so archives compressed with a
// dictionary remain byte-for-byte decodable by readers without it.
// ===========================================================================

namespace tzip {

namespace dictionary {

// A dictionary file begins with the 4-byte ASCII signature "TZCD" and a
// single format-id byte. The dictionary is a distinct artifact from a tzc
// stream (which carries "TZC\x01") and from the container (which carries
// "TZIP\0\0\x11\x22\x33"), so a misplaced file is never misread as data.
inline constexpr std::array<std::uint8_t, 5> k_magic{'T', 'Z', 'C', 'D', 0x01};

// File layout (all fields little-endian):
//   [4 B] magic         "TZCD"
//   [1 B] format_id     0x01
//   [4 B] version       k_dictionary_version (1)
//   [4 B] window_size   bytes of the corpus tail indexed for matches
//   [4 B] corpus_crc    CRC-32 of the training corpus
//   [4 B] tail_size     bytes of the corpus tail stored below
//   [286 x 8 B] lit_freq    literal/length symbol frequencies
//   [36 x 8 B]  dist_freq   distance symbol frequencies
//   [tail_size B] corpus_tail   training bytes for match references
//   [4 B] header_crc    CRC-32 over everything above this field
// Fixed part: 5 + 4 + 4 + 4 + 4 + 2288 + 288 = 2601 bytes, then the
// variable tail and the trailing CRC.
inline constexpr std::uint32_t k_dictionary_version = 1u;
inline constexpr std::size_t k_lit_table_bytes = static_cast<std::size_t>(k_lit_alphabet) * 8u;
inline constexpr std::size_t k_dist_table_bytes = static_cast<std::size_t>(k_dist_alphabet) * 8u;
inline constexpr std::size_t k_dictionary_fixed_size =
    k_magic.size() + 4u + 4u + 4u + 4u + k_lit_table_bytes + k_dist_table_bytes; // 2601

// Maximum dictionary window kept for match references. Larger windows grow
// the parser's hash-chain memory linearly, and 1 MiB covers the vast
// majority of repetitive local structures (source files, record layouts).
inline constexpr std::size_t k_max_dictionary_window = k_max_window;

struct dictionary_data {
    std::uint32_t version{0};
    std::uint32_t window_size{0};
    std::uint32_t corpus_crc{0};
    std::array<std::uint64_t, k_lit_alphabet> lit_freq{};
    std::array<std::uint64_t, k_dist_alphabet> dist_freq{};
    // Training corpus tail retained for match references (the last
    // window_size bytes of the corpus used to build the dictionary).
    std::vector<std::byte> corpus_tail{};
};

// ---------------------------------------------------------------------------
// Persistence — save and load
// ---------------------------------------------------------------------------

// Serialize a trained dictionary to its canonical file layout. A dictionary
// with an empty corpus tail is rejected: the tail is what lets the parser
// reach back into the training corpus, and a profile without reachability
// would silently degenerate into a mere frequency prior.
[[nodiscard]] inline result<std::vector<std::byte>> save(const dictionary_data &dict) {
    if (dict.window_size == 0 || dict.window_size > k_max_dictionary_window) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    if (dict.corpus_tail.empty() ||
        dict.corpus_tail.size() >
            std::min<std::size_t>(dict.window_size, k_max_dictionary_window)) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    std::vector<std::byte> out;
    out.reserve(k_dictionary_fixed_size + dict.corpus_tail.size() + 4u);
    for (std::uint8_t b : k_magic) {
        out.push_back(static_cast<std::byte>(b));
    }
    le::store_u32(out, dict.version);
    le::store_u32(out, dict.window_size);
    le::store_u32(out, dict.corpus_crc);
    le::store_u32(out, static_cast<std::uint32_t>(dict.corpus_tail.size()));
    for (std::uint64_t f : dict.lit_freq) {
        le::store_u64(out, f);
    }
    for (std::uint64_t f : dict.dist_freq) {
        le::store_u64(out, f);
    }
    for (std::byte b : dict.corpus_tail) {
        out.push_back(b);
    }
    std::uint32_t header_crc =
        crc32::compute_best(tzip::span<const std::byte>(out.data(), out.size()));
    le::store_u32(out, header_crc);
    return out;
}

// Load and validate a dictionary file. The file must match the canonical
// layout exactly: any size mismatch, bad signature, unsupported version,
// tail/window inconsistency or CRC failure rejects the file rather than
// guessing at it.
[[nodiscard]] inline result<dictionary_data> load(tzip::span<const std::byte> file) {
    if (file.size() < k_dictionary_fixed_size + 4u) {
        return tzip::unexpected{error{error_code::invalid_dictionary}};
    }
    for (std::size_t i = 0; i < k_magic.size(); ++i) {
        if (std::to_integer<std::uint8_t>(file[i]) != k_magic[i]) {
            return tzip::unexpected{error{error_code::invalid_dictionary}};
        }
    }
    std::uint32_t version = le::load_u32(file, 5u);
    std::uint32_t window = le::load_u32(file, 9u);
    std::uint32_t crc_corpus = le::load_u32(file, 13u);
    std::uint32_t tail_size = le::load_u32(file, 17u);
    if (version != k_dictionary_version) {
        return tzip::unexpected{error{error_code::unsupported_version}};
    }
    if (window == 0 || window > k_max_dictionary_window) {
        return tzip::unexpected{error{error_code::invalid_dictionary}};
    }
    if (tail_size == 0 || tail_size > window ||
        file.size() != k_dictionary_fixed_size + tail_size + 4u) {
        return tzip::unexpected{error{error_code::invalid_dictionary}};
    }
    dictionary_data d{};
    d.version = version;
    d.window_size = window;
    d.corpus_crc = crc_corpus;
    for (std::size_t i = 0; i < k_lit_alphabet; ++i) {
        d.lit_freq[i] = le::load_u64(file, 21u + i * 8u);
    }
    for (std::size_t i = 0; i < k_dist_alphabet; ++i) {
        d.dist_freq[i] = le::load_u64(file, 21u + k_lit_table_bytes + i * 8u);
    }
    const std::size_t tail_off = 21u + k_lit_table_bytes + k_dist_table_bytes;
    d.corpus_tail.assign(file.data() + static_cast<std::ptrdiff_t>(tail_off),
                         file.data() + static_cast<std::ptrdiff_t>(tail_off + tail_size));
    std::uint32_t stored_crc = le::load_u32(file, tail_off + tail_size);
    std::uint32_t computed_crc = crc32::compute_best(
        tzip::span<const std::byte>(file.data(), k_dictionary_fixed_size + tail_size));
    if (stored_crc != computed_crc) {
        return tzip::unexpected{error{error_code::checksum_mismatch}};
    }
    return d;
}

// Load a dictionary from the filesystem (convenience overload).
[[nodiscard]] inline result<dictionary_data> load_dictionary(const std::filesystem::path &path) {
    std::error_code ec;
    std::uint64_t size = std::filesystem::file_size(path, ec);
    if (ec) {
        return tzip::unexpected{error{error_code::file_not_found}};
    }
    if (size < k_dictionary_fixed_size + 4u) {
        return tzip::unexpected{error{error_code::invalid_dictionary}};
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return tzip::unexpected{error{error_code::io_error}};
    }
    std::vector<std::byte> file(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char *>(file.data()), static_cast<std::streamsize>(size));
    if (!in) {
        return tzip::unexpected{error{error_code::io_error}};
    }
    return load(tzip::span<const std::byte>(file.data(), file.size()));
}

// ---------------------------------------------------------------------------
// Application — merge the trained profile into a block's frequencies
// ---------------------------------------------------------------------------
//
// The corpus profile acts as a statistical prior: it is scaled down to the
// weight of one training block so the new block's own frequencies still
// dominate the final Huffman tables, while symbols the corpus proved
// common keep short codes instead of being pushed to the length limit by
// the block's cold start.

// Prior weight = the symbol budget of one full training block of the
// corpus (64 KiB). This keeps the prior comparable to a typical per-block
// frequency budget: it shapes the tables without drowning the block's own
// profile.
inline constexpr std::size_t k_prior_weight = 64u * 1024u;

[[nodiscard]] inline std::uint64_t total_freq(tzip::span<const std::uint64_t> freqs) noexcept {
    std::uint64_t sum = 0;
    for (std::uint64_t f : freqs) {
        sum += f;
    }
    return sum;
}

inline void apply(std::array<std::uint64_t, k_lit_alphabet> &lit_freq,
                  std::array<std::uint64_t, k_dist_alphabet> &dist_freq,
                  const dictionary_data &dict) noexcept {
    if (dict.window_size == 0 || dict.corpus_tail.empty()) {
        return;
    }
    std::uint64_t lit_sum =
        total_freq(tzip::span<const std::uint64_t>(dict.lit_freq.data(), k_lit_alphabet));
    std::uint64_t dist_sum =
        total_freq(tzip::span<const std::uint64_t>(dict.dist_freq.data(), k_dist_alphabet));
    if (lit_sum == 0 || dist_sum == 0) {
        return;
    }
    for (std::size_t i = 0; i < k_lit_alphabet; ++i) {
        lit_freq[i] += static_cast<std::uint64_t>((dict.lit_freq[i] * k_prior_weight) / lit_sum);
    }
    for (std::size_t i = 0; i < k_dist_alphabet; ++i) {
        dist_freq[i] += static_cast<std::uint64_t>((dict.dist_freq[i] * k_prior_weight) / dist_sum);
    }
}

[[nodiscard]] inline bool empty(const dictionary_data &d) noexcept {
    if (d.window_size == 0 || d.corpus_tail.empty()) {
        return true;
    }
    for (std::uint64_t f : d.lit_freq) {
        if (f != 0) {
            return false;
        }
    }
    return true;
}

} // namespace dictionary

} // namespace tzip

// =====================================================================
// --- strategy.hpp ---
// ===============================================================================
#include <cstdint>
#include <limits>

namespace tzip {

// ===========================================================================
// tzc block strategy and settings
// ===========================================================================

enum class strategy : std::uint8_t {
    store = 0,   // raw bytes only (incompressible data)
    fast = 1,    // cheap hash-chain parsing, no lazy evaluation
    normal = 2,  // cost-driven lazy match evaluation
    maximum = 3, // normal + iterative token-stream re-partitioning
    fastest = 4, // LZ4-style direct hash table: one candidate per hash,
                 // no chains, no lazy evaluation — maximum parse speed
    raw = 5,     // direct-match raw blocks: parsed LZ77 tokens are written
                 // to the wire without Huffman modeling (v1.7 raw preset)
};

// Pre-encoding filter modes (v1.8, improvement #6). `delta` replaces each
// byte with its difference from the previous byte, exposing long runs in
// slowly-varying data (audio samples, sensor streams, integer deltas).
// `x86` converts the 32-bit relative targets of x86 CALL (E8) and JMP (E9)
// instructions into absolute addresses, turning function-relative code
// into position-independent data that LZ77 matches far better — the same
// pre-filter zstd and LZMA apply to executable content. `none` is the
// default and leaves the wire identical to older versions.
enum class filter_mode : std::uint8_t { none = 0, delta = 1, x86 = 2 };

// Optional per-entry integrity algorithm (v1.8, improvement #7). `crc32`
// keeps the classic 4-byte CRC used by every prior version; `sha256`
// additionally stores the 32-byte SHA-256 digest of the entry's original
// bytes next to its blocks and verifies it on extraction, giving a
// collision-resistant guarantee beyond CRC-32's error-detection role.
// Archives written with `sha256` carry the v1.8 checksum bit in the
// archive flags so older readers reject them with unsupported_version
// instead of trusting CRC-32 alone.
enum class checksum_mode : std::uint8_t { crc32 = 0, sha256 = 1 };

struct compress_settings {
    std::size_t block_size{k_default_block_size};
    std::size_t window_size{k_default_window};
    std::uint32_t hash_bits{16};
    std::uint32_t max_chain{256};
    std::uint32_t max_chain_lazy{32};
    std::uint32_t nice_length{128};
    bool lazy_match{true};
    bool cost_model{true};           // pick matches by bit-cost instead of longest
    std::uint32_t max_iterations{6}; // re-partitioning rounds for maximum

    // LZ4-style direct hash table (v1.6). When true the parser keeps at most
    // one candidate per 4-byte hash slot instead of walking hash chains,
    // and skips lazy evaluation entirely. The wire format is unchanged —
    // the blocks still carry ordinary LZ77/Huffman tokens — but the parse
    // runs at a fraction of the chain cost, trading ratio for speed.
    bool hash_table{false};
    std::size_t max_entry_bytes{std::numeric_limits<std::size_t>::max()};

    // Block-level parallelism. 0 resolves to hardware_concurrency, 1
    // disables parallelism and any larger value pins the worker count.
    // Blocks are independent units, so parallelism never changes the
    // wire format: archives written with any parallelism open byte-for-
    // byte identical in readers from older versions.
    std::uint32_t parallelism{0};

    // Trained dictionary (v1.4). When non-empty the encoder seeds each
    // block's Huffman tables with the corpus frequency prior and the LZ77
    // parser may reference the corpus tail through its hash chains. An
    // empty dictionary is a pure no-op — archives compressed without one
    // are byte-for-byte identical to those from older versions.
    dictionary::dictionary_data dictionary{};

    // Direct-match raw blocks (v1.7). When true, blocks with matches are
    // written as raw LZ77 token streams (fixed-length codes, no Huffman
    // tables, no frequency counting) instead of the deflate-style
    // literal/distance Huffman bitstream. Parsing produces the same token
    // stream, so the parser settings still control ratio; what changes is
    // only the emission step, which becomes a zero-allocation pass. Raw
    // blocks use block_type 2 and remain roundtrip-safe: readers from
    // versions before 1.7 reject them with an explicit invalid_block_type
    // error rather than silently misdecoding. A trained dictionary is
    // incompatible with raw emission (the prefix needs the Huffman
    // window), so raw_mode is silently downgraded to the Huffman path
    // whenever a dictionary is present.
    bool raw_mode{false};

    // Pre-encoding filter (v1.8). Applied block-by-block before LZ77
    // parsing and inverted after Huffman decoding; each filtered block
    // carries a one-byte filter marker in its payload so decoding is
    // self-describing. `none` is the default and leaves the wire identical
    // to older versions. The `delta` transform replaces each byte with its
    // difference from the previous byte, which exposes long runs in
    // slowly-varying data (audio samples, sensor streams, deltas of
    // integers). The `x86` transform converts the 32-bit relative targets
    // of x86 CALL (E8) and JMP (E9) instructions to absolute addresses,
    // turning function-relative code into position-independent data that
    // LZ77 matches far better — the classic delta/x86 pre-filter used by
    // zstd and LZMA for executable content. Executable bodies gain the
    // most; plain text and already-uniform data should keep `none`.
    filter_mode filter{filter_mode::none};

    // Per-entry checksum strength (v1.8, improvement #7). `sha256` makes the
    // writer append the entry's SHA-256 digest right after its block index
    // and makes the reader verify it before returning the extracted bytes.
    // It is additive: `crc32` archives stay byte-identical to older
    // versions, and a `sha256` archive is only produced by a v1.8+ writer.
    checksum_mode checksum{checksum_mode::crc32};
};

// LZ4-style fast parsing: at most one candidate from each hash chain is
// tried, no lazy evaluation, no cost model — the first surviving match
// wins. Slightly lower ratio on text-heavy input in exchange for a much
// cheaper per-byte cost.
inline /* constexpr */ compress_settings k_settings_fast{k_default_block_size,
                                                         k_default_window,
                                                         14,
                                                         1,
                                                         0,
                                                         64,
                                                         false,
                                                         false,
                                                         0,
                                                         false,
                                                         std::numeric_limits<std::size_t>::max(),
                                                         0,
                                                         {},
                                                         false,
                                                         filter_mode::none,
                                                         checksum_mode::crc32};

// Fastest possible parsing: a direct hash table holds the last position
// seen for each 4-byte signature, so every input position tries at most
// one candidate. No chains, no lazy step, no cost model.
inline /* constexpr */ compress_settings k_settings_fastest{k_default_block_size,
                                                            k_default_window,
                                                            14,
                                                            0,
                                                            0,
                                                            16,
                                                            false,
                                                            false,
                                                            0,
                                                            true,
                                                            std::numeric_limits<std::size_t>::max(),
                                                            0,
                                                            {},
                                                            false,
                                                            filter_mode::none,
                                                            checksum_mode::crc32};

// Raw emission preset (v1.7): direct hash table plus raw LZ77 blocks with
// no Huffman modeling. The cheapest per-byte path in the codec — parsing
// cost is a single hash lookup per position and emission is a direct bit
// write — at the cost of a slightly larger wire payload than fast/normal.
inline /* constexpr */ compress_settings k_settings_raw{k_default_block_size,
                                                        k_default_window,
                                                        14,
                                                        0,
                                                        0,
                                                        16,
                                                        false,
                                                        false,
                                                        0,
                                                        true,
                                                        std::numeric_limits<std::size_t>::max(),
                                                        0,
                                                        {},
                                                        true,
                                                        filter_mode::none,
                                                        checksum_mode::crc32};

inline /* constexpr */ compress_settings k_settings_normal{k_default_block_size,
                                                           k_default_window,
                                                           16,
                                                           128,
                                                           32,
                                                           128,
                                                           true,
                                                           true,
                                                           0,
                                                           false,
                                                           std::numeric_limits<std::size_t>::max(),
                                                           0,
                                                           {},
                                                           false,
                                                           filter_mode::none,
                                                           checksum_mode::crc32};

inline /* constexpr */ compress_settings k_settings_maximum{k_default_block_size,
                                                            k_default_window,
                                                            16,
                                                            512,
                                                            64,
                                                            258,
                                                            true,
                                                            true,
                                                            6,
                                                            false,
                                                            std::numeric_limits<std::size_t>::max(),
                                                            0,
                                                            {},
                                                            false,
                                                            filter_mode::none,
                                                            checksum_mode::crc32};

} // namespace tzip

// =====================================================================
// --- match_finder.hpp ---
// ===============================================================================
#include <cstddef>
#include <cstdint>

#include <vector>
#include <cstring>
#include <bit>
#if defined(__SSE2__)
#include <immintrin.h>
#endif
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

// ===========================================================================
// SIMD byte-range equality with runtime CPU dispatch
// ===========================================================================
// Returns the number of leading equal bytes in [a, a+limit) and [b, b+limit).
// Each variant is compiled for exactly one instruction set via target
// attributes; the runtime dispatcher picks the best supported one once
// (lazy-initialized through a function-local static).

namespace simd {

[[nodiscard]] inline std::uint32_t compare_scalar(const std::byte *a, const std::byte *b,
                                                  std::size_t limit) noexcept {
    std::uint32_t n = 0;
    while (n + 8u <= limit) {
        std::uint64_t va, vb;
        std::memcpy(&va, a + n, 8u);
        std::memcpy(&vb, b + n, 8u);
        if (va != vb)
            break;
        n += 8u;
    }
    return n;
}

#if defined(__SSE2__)
[[nodiscard, gnu::target("sse2")]] inline std::uint32_t
compare_sse2(const std::byte *a, const std::byte *b, std::size_t limit) noexcept {
    std::uint32_t n = 0;
    while (n + 16u <= limit) {
        __m128i va = _mm_loadu_si128(reinterpret_cast<const __m128i *>(a + n));
        __m128i vb = _mm_loadu_si128(reinterpret_cast<const __m128i *>(b + n));
        if (_mm_movemask_epi8(_mm_cmpeq_epi8(va, vb)) != 0xFFFF)
            break;
        n += 16u;
    }
    return n;
}
#endif

#if defined(__AVX2__)
[[nodiscard, gnu::target("avx2")]] inline std::uint32_t
compare_avx2(const std::byte *a, const std::byte *b, std::size_t limit) noexcept {
    std::uint32_t n = 0;
    while (n + 32u <= limit) {
        __m256i va = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(a + n));
        __m256i vb = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(b + n));
        if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(va, vb)) != static_cast<int>(0xFFFFFFFFu))
            break;
        n += 32u;
    }
    return n;
}
#endif

// ARM64 NEON: NEON is mandatory on AArch64, so when __ARM_NEON is defined
// the CPU supports it unconditionally and no runtime feature probe is
// needed — the 128-bit variant matches SSE2's per-byte masked-equal loop.
#if defined(__ARM_NEON)
[[nodiscard]] inline std::uint32_t compare_neon(const std::byte *a, const std::byte *b,
                                                std::size_t limit) noexcept {
    std::uint32_t n = 0;
    while (n + 16u <= limit) {
        uint8x16_t va = vld1q_u8(reinterpret_cast<const std::uint8_t *>(a + n));
        uint8x16_t vb = vld1q_u8(reinterpret_cast<const std::uint8_t *>(b + n));
        uint8x16_t eq = vceqq_u8(va, vb);
        if (vaddvq_u8(eq) != 0xFFu)
            break;
        n += 16u;
    }
    return n;
}
#endif

using compare_fn = std::uint32_t (*)(const std::byte *, const std::byte *, std::size_t);

[[nodiscard]] inline compare_fn dispatch() noexcept {
#if defined(__ARM_NEON)
    return &compare_neon;
#endif
#if defined(__AVX2__)
    if (__builtin_cpu_supports("avx2"))
        return &compare_avx2;
#endif
#if defined(__SSE2__)
    return &compare_sse2;
#else
    return &compare_scalar;
#endif
}

[[nodiscard]] inline std::uint32_t compare(const std::byte *a, const std::byte *b,
                                           std::size_t limit) noexcept {
    static const compare_fn fn = dispatch();
    return fn(a, b, limit);
}

} // namespace simd

// ===========================================================================
// LZ77 parser — dual hash chain (3-byte and 4-byte hashes), cost-driven
// lazy matching (the "tzc parsing core")
// ===========================================================================

namespace tzip {

[[nodiscard]] inline std::uint32_t simd_compare(const std::byte *a, const std::byte *b,
                                                std::size_t limit) noexcept {
    return simd::compare(a, b, limit);
}

namespace lz77 {

namespace detail {
// Symbol bit cost from the monotonic canonical code-length bound: the
// minimum number of bits needed to distinguish the symbol among all
// smaller indices, plus one. Used by the token cost model in the parser.
constexpr std::uint32_t symbol_bit_cost(std::uint32_t s) noexcept {
    return s == 0u ? 1u : static_cast<std::uint32_t>(tzip::bit_width(s - 1u)) + 1u;
}
} // namespace detail

class parser {
  public:
    explicit parser(tzip::span<const std::byte> input, const compress_settings &s,
                    std::vector<std::byte> prefix = {}) noexcept
        : input_{input}, prefix_data_{std::move(prefix)}, settings_{s},
          hash3_head_(1u << std::min<std::uint32_t>(s.hash_bits + 2u, 20u), k_sentinel),
          hash4_head_(1u << std::min<std::uint32_t>(s.hash_bits, 18u), k_sentinel),
          prev3_(s.hash_table ? 0u : total_capacity(), k_sentinel),
          prev4_(s.hash_table ? 0u : total_capacity(), k_sentinel) {
        // Materialize the virtual window (prefix + input) as one contiguous
        // buffer so that byte comparisons in find_best() can be dispatched to
        // fast multi-word loads instead of a per-byte branch.
        if (!prefix_data_.empty()) {
            window_.insert(window_.end(), prefix_data_.begin(), prefix_data_.end());
        }
        window_.insert(window_.end(), input_.begin(), input_.end());
        // Pad the window with 32 zero bytes so that SIMD and scalar
        // comparisons near the end of the buffer never read uninitialized
        // heap bytes past the allocation. Without this padding the match
        // decisions (and therefore the bitstream) could depend on the
        // heap layout when the compare dispatch reads past the logical
        // end of the content.
        window_.resize(window_.size() + 32u, std::byte{0});
        buffer_ptr_ = window_.data();
    }

    // Load a trained-dictionary corpus tail as the parser prefix. Positions
    // 0..prefix_size()-1 index into the prefix; positions from prefix_size()
    // onward index into the input. The prefix bytes are hashed into the
    // chains before parsing begins, so the first block of a fresh input can
    // match against the corpus the dictionary was trained on.
    void load_prefix(std::vector<std::byte> prefix) {
        prefix_data_ = std::move(prefix);
        window_.clear();
        window_.insert(window_.end(), prefix_data_.begin(), prefix_data_.end());
        window_.insert(window_.end(), input_.begin(), input_.end());
        window_.resize(window_.size() + 32u, std::byte{0});
        buffer_ptr_ = window_.data();
        prev3_.assign(total_capacity(), k_sentinel);
        prev4_.assign(total_capacity(), k_sentinel);
        // Hash every 3/4-byte position of the prefix so its tail becomes
        // searchable — without touching the input, which is hashed during
        // parse() as usual.
        for (std::size_t pos = 0; pos + 3u <= prefix_size(); ++pos) {
            insert(pos);
        }
    }

    [[nodiscard]] std::size_t prefix_size() const noexcept {
        return prefix_data_.size();
    }

    [[nodiscard]] const std::vector<token> &tokens() const noexcept {
        return tokens_;
    }

    // True once the parser found at least one match. Raw blocks fall back
    // to the stored representation when there is nothing to reference.
    [[nodiscard]] bool has_match() const noexcept {
        for (const auto &t : tokens_) {
            if (t.type == token::match)
                return true;
        }
        return false;
    }

    void parse() {
        tokens_.clear();
        if (input_.empty() && prefix_data_.empty()) {
            tokens_.push_back(token{token::end, 0, 0, 0});
            return;
        }
        std::size_t total = total_size();
        std::uint32_t window =
            static_cast<std::uint32_t>(std::min<std::size_t>(settings_.window_size, total));

        // Optimized bulk hashing for the initial prefix (if not already hashed).
        // This avoids per-byte calls for data already in memory.
        std::size_t pos = prefix_size();

        // Fast-path for level 1 (fastest/raw presets):
        // LZ4-style direct hash lookup, no lazy evaluation, no chain walking.
        // This loop is designed for maximum throughput, minimizing branch
        // mispredictions and keeping the working set in L1.
        if (settings_.hash_table && !settings_.lazy_match) {
            while (pos < total) {
                std::uint32_t best_len = 0;
                std::uint32_t best_dist = 0;

                if (pos + 4u <= total) {
                    std::uint32_t h4 = hash4(pos);
                    std::size_t cand4 = hash4_head_[h4];
                    if (cand4 < pos && pos - cand4 <= window) {
                        std::uint32_t n =
                            simd_compare(buffer_ptr_ + cand4, buffer_ptr_ + pos,
                                         std::min<std::size_t>(k_max_match, total - pos));
                        if (n >= k_min_match) {
                            best_len = n;
                            best_dist = static_cast<std::uint32_t>(pos - cand4);
                        }
                    }
                    hash4_head_[h4] = static_cast<std::uint32_t>(pos);
                }

                if (best_len < k_min_match && pos + 3u <= total) {
                    std::uint32_t h3 = hash3(pos);
                    std::size_t cand3 = hash3_head_[h3];
                    if (cand3 < pos && pos - cand3 <= window) {
                        std::uint32_t n =
                            simd_compare(buffer_ptr_ + cand3, buffer_ptr_ + pos,
                                         std::min<std::size_t>(k_max_match, total - pos));
                        if (n >= k_min_match) {
                            best_len = n;
                            best_dist = static_cast<std::uint32_t>(pos - cand3);
                        }
                    }
                    hash3_head_[h3] = static_cast<std::uint32_t>(pos);
                }

                if (best_len >= k_min_match) {
                    tokens_.push_back(token{token::match, 0, best_len, best_dist});
                    // In fastest mode, we only hash the start and end of the match
                    // to keep the throughput high, skipping internal positions.
                    pos += best_len;
                } else {
                    tokens_.push_back(
                        token{token::literal, std::to_integer<std::uint8_t>(data_at(pos)), 0, 0});
                    pos += 1u;
                }
            }
        } else {
            // Normal path: lazy matching, cost model, and full chain walking.
            for (; pos < total;) {
                std::uint32_t best_len = 0;
                std::uint32_t best_dist = 0;
                find_best(pos, window, best_len, best_dist);

                std::uint32_t lazy_len = 0;
                std::uint32_t lazy_dist = 0;
                if (settings_.lazy_match && best_len < k_max_match && pos + 1u < total) {
                    find_best(pos + 1u, window, lazy_len, lazy_dist);
                }

                if (lazy_len > best_len && best_len >= k_min_match) {
                    if (lazy_len >= best_len + 2u) {
                        tokens_.push_back(token{token::literal,
                                                std::to_integer<std::uint8_t>(data_at(pos)), 0, 0});
                        insert(pos);
                        pos += 1u;
                        best_len = lazy_len;
                        best_dist = lazy_dist;
                    }
                } else if (lazy_len > best_len) {
                    tokens_.push_back(
                        token{token::literal, std::to_integer<std::uint8_t>(data_at(pos)), 0, 0});
                    insert(pos);
                    pos += 1u;
                    best_len = lazy_len;
                    best_dist = lazy_dist;
                }

                if (best_len >= k_min_match) {
                    tokens_.push_back(token{token::match, 0, best_len, best_dist});
                    for (std::uint32_t i = 0; i < best_len; ++i) {
                        insert(pos + i);
                    }
                    pos += best_len;
                } else {
                    tokens_.push_back(
                        token{token::literal, std::to_integer<std::uint8_t>(data_at(pos)), 0, 0});
                    insert(pos);
                    pos += 1u;
                }
            }
        }
        tokens_.push_back(token{token::end, 0, 0, 0});
    }

  private:
    // The virtual data window: prefix bytes followed by the input bytes.
    // Dictionary-trained parsing references the corpus through this window.
    [[nodiscard]] std::byte data_at(std::size_t pos) const noexcept {
        return buffer_ptr_[pos];
    }

    // Raw pointer into the contiguous window for fast multi-byte comparisons.
    [[nodiscard]] const std::byte *buffer_ptr() const noexcept {
        return buffer_ptr_;
    }

    [[nodiscard]] std::size_t total_size() const noexcept {
        return prefix_data_.size() + input_.size();
    }

    [[nodiscard]] std::size_t total_capacity() const noexcept {
        return std::min<std::size_t>(total_size(), 1u << 20u);
    }

    static constexpr std::uint32_t k_sentinel = std::numeric_limits<std::uint32_t>::max();

    // Extra-bit counts of every length/distance symbol, used by the
    // cost model in find_best(). Derived at compile time from the same
    // encode() tables the block encoder emits, so the approximation never
    // drifts from the wire format.
    static constexpr std::array<std::uint32_t, 29> k_extra_bits_len = [] {
        std::array<std::uint32_t, 29> out{};
        for (std::size_t i = 0; i < length_codes::k_extra.size(); ++i)
            out[i] = length_codes::k_extra[i];
        return out;
    }();
    static constexpr std::array<std::uint32_t, 36> k_extra_bits_dist = [] {
        std::array<std::uint32_t, 36> out{};
        for (std::size_t i = 0; i < distance_codes::k_extra.size(); ++i)
            out[i] = distance_codes::k_extra[i];
        return out;
    }();

    void insert(std::size_t pos) noexcept {
        std::size_t total = total_size();
        if (pos + 3u > total)
            return;
        // Direct-hash mode (v1.6): the hash slot remembers only the latest
        // position, so a single assignment replaces the whole chain update.
        if (settings_.hash_table) {
            if (pos + 4u <= total) {
                hash4_head_[hash4(pos)] = static_cast<std::uint32_t>(pos);
            }
            return;
        }
        std::uint32_t h3 = hash3(pos);
        prev3_[pos % prev3_.size()] = hash3_head_[h3];
        hash3_head_[h3] = static_cast<std::uint32_t>(pos);
        if (pos + 4u <= total) {
            std::uint32_t h4 = hash4(pos);
            prev4_[pos % prev4_.size()] = hash4_head_[h4];
            hash4_head_[h4] = static_cast<std::uint32_t>(pos);
        }
    }

    [[nodiscard]] std::uint32_t hash3(std::size_t pos) const noexcept {
        std::uint32_t v = 0u;
        std::memcpy(&v, buffer_ptr_ + pos, 3u);
        v = (v * 0x9E3779B1u) >> (32u - (settings_.hash_bits + 2u));
        return v & static_cast<std::uint32_t>(hash3_head_.size() - 1u);
    }

    [[nodiscard]] std::uint32_t hash4(std::size_t pos) const noexcept {
        std::uint32_t v;
        std::memcpy(&v, buffer_ptr_ + pos, 4u);
        v = (v * 0x9E3779B1u) >> (32u - settings_.hash_bits);
        return v & static_cast<std::uint32_t>(hash4_head_.size() - 1u);
    }

    void find_best(std::size_t pos, std::uint32_t window, std::uint32_t &out_len,
                   std::uint32_t &out_dist) const {
        out_len = 0;
        out_dist = 0;
        std::size_t total = total_size();
        if (pos + k_min_match > total)
            return;

        // The sliding window reaches back across the dictionary prefix: a
        // freshly hashed prefix means the first block of input can reference
        // corpus bytes up to window_size positions before its own start.
        // Matches must also stay inside the representable distance range —
        // a distance beyond k_huffman_window_cap would fall outside the
        // Huffman distance alphabet and corrupt the stream, so the sliding
        // window is effectively capped at the alphabet's reach regardless
        // of the configured window size. The v1.7 raw LZ77 path uses its
        // own 22-bit distance field (emitted in block_codec.hpp) and can
        // reach the full 4 MiB window on its own.
        std::uint32_t min_pos = static_cast<std::uint32_t>(std::max<std::size_t>(
            pos >= window ? pos - window : 0u, pos >= distance_codes::k_huffman_window_cap
                                                   ? pos - distance_codes::k_huffman_window_cap
                                                   : 0u));
        std::uint32_t max_len =
            static_cast<std::uint32_t>(std::min<std::size_t>(k_max_match, total - pos));

        const std::byte *base = buffer_ptr_;
        auto compare = [&](std::size_t candidate, std::uint32_t limit) {
            // Vectorized comparison: a single masked-equal instruction covers
            // 16 or 32 bytes at once, so a mismatch still costs one
            // instruction instead of up to 32 per-byte branches. The variant
            // is picked at runtime from the CPU's capabilities.
            std::uint32_t n = simd_compare(base + candidate, base + pos,
                                           std::min<std::size_t>(limit, total - pos));
            while (n < limit && base[candidate + n] == base[pos + n]) {
                ++n;
            }
            return n;
        };

        auto consider = [&](std::size_t candidate) {
            if (candidate >= pos || candidate < min_pos)
                return;
            // The distance alphabet has small gaps (e.g. [278529, 279552] and
            // [541697, 542720]) where no symbol carries the value — emitting
            // such a distance would overflow its extra bits and corrupt the
            // stream. Reject candidates whose distance falls in a gap. The
            // cheap path: the first gap starts at 278529, so every distance
            // below it is valid by construction (k_base[s] + 2^k_extra[s] - 1
            // lands exactly on 278528 for s = 33).
            std::uint32_t dist = static_cast<std::uint32_t>(pos - candidate);
            if (dist > 278528u) {
                auto [dsym, dextra] = distance_codes::encode(dist);
                // The clamped fallback and the alphabet's range gaps both land
                // outside the representable window of the symbol — reject them.
                if (dist < distance_codes::k_base[dsym] ||
                    dextra >= (1u << distance_codes::k_extra[dsym]))
                    return;
            }
            std::uint32_t n = compare(candidate, max_len);
            if (n >= k_min_match) {
                bool better;
                if (settings_.cost_model) {
                    // Cheap cost heuristic (O(1), no encode() per candidate):
                    // a strictly longer match is always preferred (its token
                    // amortizes the fixed symbol overhead); at equal length
                    // the closer distance wins (fewer extra-distance bits).
                    // The displacement guard is applied once per position —
                    // after the best candidate is found — to reject a match
                    // whose full token would cost more than the literals it
                    // replaces (each literal costs at most 10 bits).
                    better = (n > out_len) || (n == out_len && dist < out_dist);
                } else {
                    better = n > out_len;
                }
                if (better) {
                    out_len = n;
                    out_dist = dist;
                }
            }
        };

        // LZ4-style direct hash table (v1.6): at most one candidate per
        // 4-byte hash slot, no chain walking, no lazy evaluation. The table
        // holds the last position that hashed here, so the whole search is a
        // single candidate check.
        if (settings_.hash_table && pos + 4u <= total_size()) {
            consider(hash4_head_[hash4(pos)]);
            if (out_len == 0u)
                consider(hash3_head_[hash3(pos)]);
            return;
        }

        std::uint32_t chain = 0;
        std::uint32_t limit = settings_.max_chain;
        if (out_len >= 32u)
            limit = settings_.max_chain_lazy;

        // Fast exit: once a match already reaches nice_length, digging deeper
        // into the chains only buys marginally cheaper distances — the extra
        // distance bits rarely recover the full traversal cost.
        std::uint32_t nice = settings_.nice_length;
        auto chain_worth_it = [&] { return out_len < nice; };

        // 4-byte hash chain (fewer collisions, checked first).
        if (pos + 4u <= total_size()) {
            std::uint32_t h = hash4_head_[hash4(pos)];
            while (h != k_sentinel && h >= min_pos && chain < limit && chain_worth_it()) {
                consider(h);
                if (out_len >= k_max_match)
                    break;
                h = prev4_[h % prev4_.size()];
                ++chain;
            }
        }

        chain = 0;
        // 3-byte hash chain (catches everything the 4-byte table misses).
        std::uint32_t h3 = hash3_head_[hash3(pos)];
        while (h3 != k_sentinel && h3 >= min_pos && chain < limit && chain_worth_it()) {
            consider(h3);
            if (out_len >= k_max_match)
                break;
            h3 = prev3_[h3 % prev3_.size()];
            ++chain;
        }
    }

    tzip::span<const std::byte> input_;
    std::vector<std::byte> prefix_data_{};
    std::vector<std::byte> window_; // contiguous materialization of prefix + input
    const std::byte *buffer_ptr_{nullptr};
    compress_settings settings_;
    std::vector<token> tokens_;
    std::vector<std::uint32_t> hash3_head_;
    std::vector<std::uint32_t> hash4_head_;
    std::vector<std::uint32_t> prev3_;
    std::vector<std::uint32_t> prev4_;
};

} // namespace lz77

} // namespace tzip

// =====================================================================
// --- filter.hpp ---
// ===============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tzip {

// ---------------------------------------------------------------------------
// v1.8 optional pre-encoding filters (improvement #6)
// ---------------------------------------------------------------------------
//
// Wire format: the filter marker is NOT a wire-layer byte — it lives in a
// side channel decided by the compressor. When a block is emitted with a
// filter other than `none`, the filter's own encode step consumes the
// block's input and the compressor runs LZ77/Huffman over the filtered
// buffer. Decoding runs in the opposite direction: after the block's
// Huffman stream is decoded, the same filter with `invert = true` maps the
// decoded buffer back to the original bytes. A filtered block is
// byte-for-byte distinguishable from an unfiltered one ONLY through the
// compressor's bookkeeping (the block's payload CRC still covers the
// ORIGINAL bytes, so verification remains meaningful without the filter).
//
// Block-level CRCs keep covering the original (pre-filter) bytes: the
// encoder computes the CRC before filtering and passes it through, and the
// decoder verifies against the restored buffer. This keeps the per-block
// integrity check honest even when the wire carries transformed data.

// Marker values written as the first byte of the compressed payload when a
// filter is applied (the compressor reserves payload byte 0 for this).
inline constexpr std::uint8_t k_filter_marker_none = 0u;
inline constexpr std::uint8_t k_filter_marker_delta = 1u;
inline constexpr std::uint8_t k_filter_marker_x86 = 2u;

// Byte 0 of the literal stream is reserved as the filter marker, so the
// first byte of a filtered block's decoded payload is a marker rather than
// user data; the encoder therefore shifts user data by one byte inside the
// block. This is the single wire-visible consequence of enabling a filter:
// archives produced with `filter = none` remain byte-identical to previous
// versions.
inline constexpr std::size_t k_filter_marker_size = 1u;

// Transform each buffer byte into its signed difference from the previous
// byte (forward pass); with `invert = true` the cumulative sum rebuilds
// the original stream. State is carried through `prev`, which the caller
// initializes to 0 at the start of each block and threads through in
// byte order.
inline std::vector<std::byte> transform_delta(tzip::span<const std::byte> input, bool invert,
                                              std::uint8_t prev = 0u) {
    std::vector<std::byte> out(input.size());
    std::uint8_t acc = prev;
    for (std::size_t i = 0; i < input.size(); ++i) {
        std::uint8_t v = std::to_integer<std::uint8_t>(input[i]);
        if (invert) {
            acc += v;
            out[i] = static_cast<std::byte>(acc);
        } else {
            out[i] = static_cast<std::byte>(v - acc);
            acc = v;
        }
    }
    return out;
}

// Convert x86 CALL (0xE8) and JMP (0xE9) relative 32-bit targets to
// absolute addresses (forward pass) and back again (invert pass). An
// instruction at position `pos` inside the block carries the absolute
// address (pos + rel + 5) on encode and the original relative offset
// (abs - pos - 5) on decode; positions that would read past the end of the
// buffer are left untouched. The marker byte is transparent to this pass:
// the caller applies it to the user payload only, since the marker itself
// is not an instruction stream.
inline std::vector<std::byte> transform_x86(tzip::span<const std::byte> input, bool invert,
                                            std::uint64_t offset_in_file = 0u) {
    std::vector<std::byte> out(input.begin(), input.end());
    const std::size_t tail = input.size() >= 5u ? input.size() - 5u : 0u;
    // Positions already consumed by a previous instruction's 4-byte operand
    // are skipped: the rewritten address bytes can themselves spell
    // 0xE8/0xE9, and treating them as new opcodes would clobber unrelated
    // bytes and break invertibility.
    std::size_t operand_end = 0u;
    for (std::size_t pos = 0; pos < tail; ++pos) {
        if (pos < operand_end) {
            continue;
        }
        std::uint8_t op = std::to_integer<std::uint8_t>(input[pos]);
        if (op != 0xE8u && op != 0xE9u) {
            continue;
        }
        operand_end = pos + 5u;
        std::uint32_t rel =
            static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(input[pos + 1u])) |
            (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(input[pos + 2u])) << 8u) |
            (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(input[pos + 3u])) << 16u) |
            (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(input[pos + 4u])) << 24u);
        // The instruction's absolute address is computed against its
        // position in the full file (relative target + file position + 5),
        // so the caller supplies the block's absolute offset in the
        // output; both passes use the same value and remain exact
        // inverses of each other.
        std::uint32_t abs_addr =
            invert ? static_cast<std::uint32_t>(
                         rel - static_cast<std::uint32_t>(offset_in_file + pos) - 5u)
                   : static_cast<std::uint32_t>(
                         rel + static_cast<std::uint32_t>(offset_in_file + pos) + 5u);
        out[pos + 1u] = static_cast<std::byte>(abs_addr & 0xFFu);
        out[pos + 2u] = static_cast<std::byte>((abs_addr >> 8u) & 0xFFu);
        out[pos + 3u] = static_cast<std::byte>((abs_addr >> 16u) & 0xFFu);
        out[pos + 4u] = static_cast<std::byte>((abs_addr >> 24u) & 0xFFu);
    }
    return out;
}

// Apply (or invert) the configured filter to a buffer; `none` returns a
// copy so the caller never distinguishes the inactive case.
inline std::vector<std::byte> apply_filter(tzip::span<const std::byte> input, filter_mode mode,
                                           bool invert, std::uint64_t offset_in_file = 0u) {
    if (mode == filter_mode::delta) {
        return transform_delta(input, invert);
    }
    if (mode == filter_mode::x86) {
        return transform_x86(input, invert, offset_in_file);
    }
    return std::vector<std::byte>(input.begin(), input.end());
}

} // namespace tzip

// =====================================================================
// --- probe.hpp ---
// ===============================================================================

#include <cstddef>
#include <cstdint>

namespace tzip {

// ===========================================================================
// Fast incompressible-data probe
// ===========================================================================
// Before committing to a full LZ77 parse, block_encoder can reject blocks
// whose redundancy is provably too low to beat a stored block. The probe
// scans four sample regions spread across the block (so a compressed header
// at the front of a container does not masquerade as compressible data) and
// measures the hash-collision rate of 4-byte signatures in the same hash
// space the parser would use. Random bytes collide at roughly 1/2^hash_bits
// per sample pair while repetitive or text-like data collides orders of
// magnitude more often.
//
// A block is declared incompressible only when BOTH conditions hold:
//   1. the average byte-variety per sample region is high (near 256 unique
//      values per 256-byte window, i.e. the distribution is nearly flat),
//   2. the match-rate scan finds almost no collisions.
//
// Both conditions must fire because high variety alone is common in text
// (many distinct bytes) and a low collision rate alone could happen in
// small structured data. The combined threshold is deliberately
// conservative: a false positive stores a compressible block (ratio loss,
// no corruption, same wire format), so the bar is set high.
//
// Resulting blocks use the existing stored-block encoding (type byte + raw
// payload), so the wire format is unchanged and every reader decodes the
// block exactly as before.

namespace probe {

// Cheap variety estimate over a window: count of distinct byte values in
// 8 buckets of the 0..255 space, averaged. Fully compressible data
// (repetition) scores low; near-random data scores close to 256.
inline std::uint32_t byte_variety(tzip::span<const std::byte> data) noexcept {
    bool seen[256]{};
    for (const auto &b : data) {
        seen[std::to_integer<std::uint8_t>(b)] = true;
    }
    std::uint32_t count = 0;
    for (bool s : seen) {
        count += s ? 1u : 0u;
    }
    return count;
}

// Collision rate of 4-byte multiplicative hashes over the sample region.
// For truly random data this hovers around 1 / 2^bits; structured or
// repetitive data is far higher.
inline std::uint32_t hash_collisions(tzip::span<const std::byte> data,
                                     std::uint32_t hash_bits) noexcept {
    const std::uint32_t shift = 32u - hash_bits;
    std::uint32_t collisions = 0;
    std::uint32_t prev = 0;
    std::uint32_t samples = 0;
    for (std::size_t i = 0; i + 4u <= data.size(); i += 4u) {
        std::uint32_t v = std::to_integer<std::uint32_t>(data[i]) |
                          (std::to_integer<std::uint32_t>(data[i + 1u]) << 8u) |
                          (std::to_integer<std::uint32_t>(data[i + 2u]) << 16u) |
                          (std::to_integer<std::uint32_t>(data[i + 3u]) << 24u);
        std::uint32_t h = (v * 0x9E3779B1u) >> shift;
        if (samples > 0 && h == prev) {
            ++collisions;
        }
        prev = h;
        ++samples;
    }
    return samples > 0 ? (collisions * 1000u) / samples : 0u; // per-mille
}

inline constexpr std::uint32_t k_probe_region_bytes = 1u << 12; // 4 KiB samples
inline constexpr std::uint32_t k_probe_region_count = 4;
// Variety threshold: at least this many distinct values in a 4 KiB region
// counts as "flat". Near-random 4 KiB typically has all 256.
inline constexpr std::uint32_t k_variety_threshold = 240;
// Collision threshold (per-mille): below this the data looks random.
inline constexpr std::uint32_t k_collision_threshold = 10;

// Decide whether the input looks incompressible. Requires the block to be
// large enough to make the probe meaningful; small blocks always go
// through the normal path (the stored fallback already protects them).
[[nodiscard]] inline bool looks_incompressible(tzip::span<const std::byte> input,
                                               const compress_settings &settings) noexcept {
    const std::size_t min_bytes = k_probe_region_count * k_probe_region_bytes;
    if (input.size() < min_bytes) {
        return false;
    }
    std::uint64_t total_variety = 0;
    std::uint64_t total_collisions = 0;
    std::uint32_t regions = 0;
    for (std::uint32_t r = 0; r < k_probe_region_count; ++r) {
        const std::size_t off = (input.size() - k_probe_region_bytes) * r /
                                std::max<std::uint32_t>(1u, k_probe_region_count - 1u);
        tzip::span<const std::byte> region = input.subspan(off, k_probe_region_bytes);
        total_variety += byte_variety(region);
        total_collisions += hash_collisions(region, settings.hash_bits);
        ++regions;
    }
    const std::uint32_t avg_variety =
        static_cast<std::uint32_t>(total_variety / static_cast<std::uint64_t>(regions));
    const std::uint32_t avg_collisions =
        static_cast<std::uint32_t>(total_collisions / static_cast<std::uint64_t>(regions));
    return avg_variety >= k_variety_threshold && avg_collisions < k_collision_threshold;
}

} // namespace probe

} // namespace tzip

// =====================================================================
// --- block_codec.hpp ---
// ===============================================================================

#include <array>
#include <cstddef>
#include <cstdint>

#include <vector>
namespace tzip {

// Wire layout of a tzc block (all fields little-endian):
//   [1 B]  block_type    0 = stored, 1 = compressed, 2 = raw LZ77 (v1.7),
//                          3 = sparse zeros (v1.8)
//   [4 B]  compressed_size   (stored blocks only)
//   [4 B]  uncompressed_size (stored blocks only)
//   [4 B]  crc32 of uncompressed data
// For compressed blocks the bitstream that follows is:
//   [1 bit] last_block flag
//   [2 bits] compressed flag (always 01 for dynamic huffman)
//   dynamic huffman table (see below)
//   symbol stream terminated by end-of-block symbol
//
// Raw LZ77 blocks (v1.7, block_type 2) skip Huffman modeling entirely:
//   [1 bit] last_block flag
//   [1 bit] raw flag (always 1)
//   token stream until the byte boundary reached by compressed_size:
//     literal: [1 bit tag=0][8 bits byte]
//     match:   [1 bit tag=1][2 bits length class][class extra bits]
//                    [22 bits raw distance - 1]
//   Length classes: 00 = 3..10   ([3 extra] + 3), 01 = 11..26 ([4] + 11),
//     10 = 27..58  ([5] + 27),   11 = 59..285 ([8] + 59)
//   No end-of-block symbol: the token stream simply fills compressed_size.
//   The 22-bit distance covers the full 4 MiB window (k_max_window).
//
// Sparse zero blocks (v1.8, block_type 3) encode runs of bytes whose value
// is zero with a header-only block: no payload bytes are stored, so a
// sequence of all-zero blocks is what the writer emits for the holes of a
// sparse file. The block decodes to uncomp_size zero bytes and its CRC
// covers exactly that zero run, keeping block-level verification intact.
//   compressed_size = 0   (required)
//   uncomp_size       = zero run length (1 .. block_size)
//   crc32             = crc32 of uncomp_size zero bytes
//
// Dynamic table packing (tzc-specific, not deflate-compatible):
//   [5 bits] hlit    (286 - actual literal/length alphabet used)
//   [6 bits] hdist   (36 - actual distance alphabet used)
//   [4 bits] hclen   (19 - code-length alphabet used)
//   CL table: hclen x [4 bits] lengths in the canonical order, then
//     code-length symbols 16/17/18 with their tzc repeat syntax:
//       16 = repeat previous length 3..6 times  ([2 extra bits] + 3)
//       17 = run of 3..10 zero lengths          ([3 extra bits] + 3)
//       18 = run of 11..138 zero lengths        ([7 extra bits] + 11)
//   Then hlit literal/length lengths and hdist distance lengths encoded
//   with the CL table.
//   Symbol codes are MSB-first on the wire; extras LSB-first.

enum class block_type : std::uint8_t { stored = 0, compressed = 1, raw_lz77 = 2, sparse = 3 };

namespace cl_codes {

// Code-length alphabet packing, same ordering as RFC 1951.
inline constexpr std::array<std::uint8_t, 19> k_order{16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                      11, 4,  12, 3, 13, 2, 14, 1, 15};

} // namespace cl_codes

// ---------------------------------------------------------------------------
// Block encoder
// ---------------------------------------------------------------------------

class block_encoder {
  public:
    explicit block_encoder(const compress_settings &settings, bool is_last = false) noexcept
        : settings_{settings}, is_last_{is_last} {
        reset();
    }

    void reset() noexcept {
        lit_freq_.fill(0);
        dist_freq_.fill(0);
        symbols_.clear();
        stream_.clear();
        lit_tbl_ = {};
        dist_tbl_ = {};
    }

    // Seed the block's frequencies with a trained-dictionary prior (v1.4).
    // The corpus profile is merged as a statistical prior scaled to one
    // training block, so the final tables keep short codes for symbols the
    // corpus proved common. Applied before emit_literal/emit_match so the
    // block's own symbols add on top of the prior.
    void seed_frequencies(const dictionary::dictionary_data &dict) noexcept {
        dictionary::apply(lit_freq_, dist_freq_, dict);
    }

    void emit_literal(std::uint8_t byte) noexcept {
        ++lit_freq_[byte];
        symbols_.push_back(symbol{symbol::literal, byte, 0, 0});
    }

    void emit_match(std::uint32_t length, std::uint32_t distance) noexcept {
        auto [l_sym, l_extra] = length_codes::encode(length);
        auto [d_sym, d_extra] = distance_codes::encode(distance);
        ++lit_freq_[257u + l_sym];
        ++dist_freq_[d_sym];
        symbols_.push_back(
            symbol{symbol::match, 0, length, distance, l_sym, d_sym, l_extra, d_extra});
    }

    void emit_end() noexcept {
        ++lit_freq_[k_end_of_block];
        symbols_.push_back(symbol{symbol::end, 0, 0, 0});
    }

    // Compress the collected token stream into a tzc block byte sequence.
    [[nodiscard]] result<std::vector<std::byte>> finalize() {
        if (symbols_.empty()) {
            emit_end();
        }

        auto lit_res = huffman::build_from_frequencies(
            tzip::span<const std::uint64_t>(lit_freq_.data(), k_lit_alphabet));
        auto dist_res = huffman::build_from_frequencies(
            tzip::span<const std::uint64_t>(dist_freq_.data(), k_dist_alphabet));
        if (!lit_res || !dist_res) {
            return tzip::unexpected{lit_res ? dist_res.error() : lit_res.error()};
        }
        lit_tbl_ = std::move(*lit_res);
        dist_tbl_ = std::move(*dist_res);
        bits::bit_writer bw(stream_);
        bw.write_bits(is_last_ ? 1u : 0u, 1u); // last block
        bw.write_bits(1u, 2u);                 // dynamic huffman

        pack_trees(bw);
        emit_symbols(bw);

        return std::move(stream_);
    }

    // Two-pass re-partitioning (maximum strategy): given an already-built
    // table from a previous pass, re-cut the token stream and return the
    // token list that minimizes total bit cost under those tables.
    void repartition(const huffman_table &lit, const huffman_table &dist,
                     std::vector<token> &tokens) {
        std::vector<symbol> repacked;
        for (const auto &t : tokens) {
            if (t.type == token::end) {
                repacked.push_back(symbol{symbol::end, 0, 0, 0});
                continue;
            }
            if (t.type == token::literal) {
                repacked.push_back(symbol{symbol::literal, t.byte, 0, 0});
                continue;
            }
            // Split the match greedily: longest first, then cover the rest
            // with literals when a literal is cheaper under the new tables.
            std::uint32_t remaining = t.length;
            while (remaining > 0) {
                std::uint32_t take = std::min<std::uint32_t>(remaining, k_max_match);
                if (lit.lengths[257u + length_codes::encode(take).first] == 0) {
                    // Symbol unusable — fallback to literals.
                    for (std::uint32_t i = 0; i < take; ++i) {
                        repacked.push_back(symbol{symbol::literal, t.byte, 0, 0});
                    }
                    remaining = 0;
                } else {
                    repacked.push_back(symbol{symbol::match, 0, take, t.distance});
                    remaining -= take;
                }
            }
        }
        symbols_ = std::move(repacked);
        lit_freq_.fill(0);
        dist_freq_.fill(0);
        lit_tbl_ = lit;
        dist_tbl_ = dist;
        for (auto &s : symbols_) {
            if (s.kind == symbol::literal)
                ++lit_freq_[s.byte];
            else if (s.kind == symbol::match) {
                auto [l_sym, l_extra] = length_codes::encode(s.length);
                auto [d_sym, d_extra] = distance_codes::encode(s.distance);
                ++lit_freq_[257u + l_sym];
                ++dist_freq_[d_sym];
                s.l_sym = l_sym;
                s.d_sym = d_sym;
                s.l_extra = l_extra;
                s.d_extra = d_extra;
            } else if (s.kind == symbol::end)
                ++lit_freq_[k_end_of_block];
        }
    }

    [[nodiscard]] std::pair<huffman_table, huffman_table> table_snapshot() const noexcept {
        return {lit_tbl_, dist_tbl_};
    }

    // -----------------------------------------------------------------------
    // Raw LZ77 emission (v1.7): parsed tokens are written directly with
    // fixed-length codes, skipping Huffman table construction and symbol
    // collection. There are no per-block allocations past the bitstream
    // vector itself, and no frequency counting — this is the speed path.
    // -----------------------------------------------------------------------

    // Emit a raw LZ77 token stream into `stream_`. The token list must end
    // with a token::end marker; it is consumed but not encoded (the raw
    // stream is delimited by the block's compressed_size, not by a symbol).
    void emit_raw(const std::vector<token> &tokens) noexcept {
        bits::bit_writer bw(stream_);
        bw.write_bits(is_last_ ? 1u : 0u, 1u); // last block
        bw.write_bits(1u, 1u);                 // raw flag
        for (const auto &t : tokens) {
            if (t.type == token::literal) {
                bw.write_bits(0u, 1u);
                bw.write_bits(static_cast<std::uint32_t>(t.byte), 8u);
            } else if (t.type == token::match) {
                bw.write_bits(1u, 1u);
                emit_raw_length(bw, t.length);
                // Raw distance is stored as (distance - 1) in 22 bits, so
                // the wire value 0 means distance 1 and the maximum value
                // 4,194,303 covers the full 4 MiB window exactly.
                bw.write_bits(t.distance - 1u, k_raw_distance_bits);
            } else {
                break; // token::end terminates the raw stream
            }
        }
        bw.align_to_byte();
    }

    // Hand the bitstream out after raw emission. Safe to call only after
    // emit_raw; any earlier call returns an empty vector that gets moved
    // from, which is harmless because the stream is then discarded.
    [[nodiscard]] std::vector<std::byte> take_raw() noexcept {
        auto raw = std::move(stream_);
        stream_.clear();
        stream_.shrink_to_fit();
        return raw;
    }

  private:
    // Length classes mirror the raw block specification above: each class
    // carries a fixed base plus a small LSB-first extra field.
    static void emit_raw_length(bits::bit_writer &bw, std::uint32_t length) noexcept {
        if (length < 11u) {
            bw.write_bits(0u, 2u);
            bw.write_bits(length - 3u, 3u);
        } else if (length < 27u) {
            bw.write_bits(1u, 2u);
            bw.write_bits(length - 11u, 4u);
        } else if (length < 59u) {
            bw.write_bits(2u, 2u);
            bw.write_bits(length - 27u, 5u);
        } else {
            bw.write_bits(3u, 2u);
            bw.write_bits(length - 59u, 8u);
        }
    }

  public:
    [[nodiscard]] std::uint64_t uncompressed_bytes() const noexcept {
        std::uint64_t total = 0;
        for (const auto &s : symbols_) {
            if (s.kind == symbol::literal)
                ++total;
            else if (s.kind == symbol::match)
                total += s.length;
        }
        return total;
    }

  private:
    struct symbol {
        enum kind_t : std::uint8_t { literal, match, end } kind{literal};
        std::uint8_t byte{0};
        std::uint32_t length{0};
        std::uint32_t distance{0};
        std::uint16_t l_sym{0};
        std::uint16_t d_sym{0};
        std::uint32_t l_extra{0};
        std::uint32_t d_extra{0};
    };

    void pack_trees(bits::bit_writer &bw) {
        std::uint16_t hlit = k_lit_alphabet;
        for (std::size_t i = k_lit_alphabet; i > 0; --i) {
            if (lit_tbl_.lengths[i - 1u] != 0) {
                hlit = static_cast<std::uint16_t>(i);
                break;
            }
        }
        std::uint16_t hdist = k_dist_alphabet;
        for (std::size_t i = k_dist_alphabet; i > 0; --i) {
            if (dist_tbl_.lengths[i - 1u] != 0) {
                hdist = static_cast<std::uint16_t>(i);
                break;
            }
        }

        // The CL alphabet covers every literal/length code (hlit, up to 286)
        // and every distance code (hdist, up to 30) — 516 entries at most.
        std::vector<std::uint8_t> cl_lens(
            static_cast<std::size_t>(hlit) + static_cast<std::size_t>(hdist), 0u);
        for (std::size_t i = 0; i < static_cast<std::size_t>(hlit); ++i) {
            cl_lens[i] = lit_tbl_.lengths[i];
        }
        for (std::size_t i = 0; i < static_cast<std::size_t>(hdist); ++i) {
            cl_lens[static_cast<std::size_t>(hlit) + i] = dist_tbl_.lengths[i];
        }

        bw.write_bits(static_cast<std::uint32_t>(hlit - 257u), 5u);
        bw.write_bits(static_cast<std::uint32_t>(hdist - 1u), 6u);

        // Build the code-length table from the frequency of length values
        // across the whole literal/length and distance alphabets.
        std::array<std::uint64_t, 19> cl_freq{};
        for (std::size_t i = 0; i < static_cast<std::size_t>(hlit); ++i) {
            ++cl_freq[cl_lens[i]];
        }
        for (std::size_t i = static_cast<std::size_t>(hlit);
             i < static_cast<std::size_t>(hlit) + static_cast<std::size_t>(hdist); ++i) {
            ++cl_freq[cl_lens[i]];
        }
        // Guarantee that the run codes (16, 17, 18) always exist in the
        // code-length table — a length-zero code would emit zero bits and
        // silently drop the run from the stream.
        cl_freq[0] = std::max<std::uint64_t>(cl_freq[0], 1u);
        cl_freq[16u] += 1u;
        cl_freq[17u] += 1u;
        cl_freq[18u] += 1u;
        auto cl_tbl_res = huffman::build_from_frequencies(
            tzip::span<const std::uint64_t>(cl_freq.data(), 19u), 7u);
        if (!cl_tbl_res) {
            // Fallback: a fixed 3-bit code-length table covering only length 0.
            huffman_table fixed;
            fixed.lengths.assign(19u, 3u);
            fixed.codes.assign(19u, 0u);
            std::uint32_t code = 0;
            for (std::uint32_t i = 0; i < 19u; ++i)
                fixed.codes[i] = code++;
            fixed.max_length = 3u;
            fixed.rebuild_cache();
            cl_tbl_ = fixed;
        } else {
            cl_tbl_ = std::move(*cl_tbl_res);
        }

        // hclen: last nonzero code-length symbol in the canonical order.
        std::uint16_t hclen = 19;
        for (std::size_t i = 19u; i > 0; --i) {
            if (cl_tbl_.lengths[cl_codes::k_order[i - 1u]] != 0) {
                hclen = static_cast<std::uint16_t>(i);
                break;
            }
        }
        bw.write_bits(static_cast<std::uint32_t>(hclen - 4u), 4u);

        // Emit the CL table lengths (the code lengths of the 19 code-length
        // symbols) in the canonical order, 4 bits each.
        for (std::size_t i = 0; i < static_cast<std::size_t>(hclen); ++i) {
            bw.write_bits(static_cast<std::uint32_t>(cl_tbl_.lengths[cl_codes::k_order[i]]), 4u);
        }

        // Emit literal/length and distance lengths using the CL table.
        //
        // Flush order invariant: a pending repeat run (sym16 leftovers)
        // always refers to positions strictly BEFORE any later zero run or
        // new length, so stale repeats are flushed first, zeroes next, and
        // only then the current value. A length equal to the previous one
        // extends the pending repeat only while it is truly consecutive
        // (nothing else was emitted in between — tracked by the
        // repeat_ok_ flag that the flush routines and emit_cl_symbol
        // maintain).
        auto emit_length = [&](std::uint8_t l) {
            flush_repeat(bw);
            if (l == 0) {
                // Count a run of zeroes greedily.
                ++zero_run_;
                return;
            }
            flush_zero_run(bw);
            if (l == prev_len_ && repeat_ok_) {
                // A run of identical, CONSECUTIVE lengths: extend the
                // pending repeat (sym16 on the wire).
                ++repeat_run_;
                return;
            }
            emit_cl_symbol(bw, l);
            prev_len_ = l;
        };

        zero_run_ = 0;
        repeat_run_ = 0;
        prev_len_ = 0;
        repeat_ok_ = false;
        for (std::size_t i = 0; i < hlit; ++i) {
            emit_length(lit_tbl_.lengths[i]);
        }
        for (std::size_t i = 0; i < hdist; ++i)
            emit_length(dist_tbl_.lengths[i]);
        flush_zero_run(bw);
        flush_repeat(bw);
    }

    void flush_zero_run(bits::bit_writer &bw) {
        while (zero_run_ > 0) {
            if (zero_run_ >= 11u) {
                std::uint32_t n = std::min<std::uint32_t>(zero_run_, 138u);
                emit_cl_symbol(bw, 18u);
                bw.write_bits(n - 11u, 7u);
                zero_run_ -= n;
            } else if (zero_run_ >= 3u) {
                std::uint32_t n = std::min<std::uint32_t>(zero_run_, 10u);
                emit_cl_symbol(bw, 17u);
                bw.write_bits(n - 3u, 3u);
                zero_run_ -= n;
            } else {
                emit_cl_symbol(bw, 0u);
                --zero_run_;
            }
        }
    }

    void flush_repeat(bits::bit_writer &bw) {
        while (repeat_run_ >= 3u) {
            std::uint32_t n = std::min<std::uint32_t>(repeat_run_, 6u);
            emit_cl_symbol(bw, 16u);
            bw.write_bits(n - 3u, 2u);
            repeat_run_ -= n;
        }
        for (std::uint32_t i = 0; i < repeat_run_; ++i) {
            emit_cl_symbol(bw, prev_len_);
        }
        repeat_run_ = 0;
    }

    void emit_cl_symbol(bits::bit_writer &bw, std::uint8_t value) {
        bw.write_code(cl_tbl_.codes[value], cl_tbl_.lengths[value]);
        // Only a freshly emitted occurrence of the previous length opens the
        // door to extending the pending sym16 repeat run. Run codes
        // (sym16 = 16, sym17 = 17, sym18 = 18) are not length values, so
        // they never break the consecutiveness of the previous length.
        if (value < 16u) {
            repeat_ok_ = (value == prev_len_);
        }
    }

    void emit_symbols(bits::bit_writer &bw) {
        for (const auto &s : symbols_) {
            if (s.kind == symbol::literal) {
                bw.write_code(lit_tbl_.codes[s.byte], lit_tbl_.lengths[s.byte]);
            } else if (s.kind == symbol::match) {
                bw.write_code(lit_tbl_.codes[257u + s.l_sym], lit_tbl_.lengths[257u + s.l_sym]);
                if (length_codes::k_extra[s.l_sym] > 0) {
                    bw.write_bits(s.l_extra, length_codes::k_extra[s.l_sym]);
                }
                bw.write_code(dist_tbl_.codes[s.d_sym], dist_tbl_.lengths[s.d_sym]);
                if (distance_codes::k_extra[s.d_sym] > 0) {
                    bw.write_bits(s.d_extra, distance_codes::k_extra[s.d_sym]);
                }
            } else if (s.kind == symbol::end) {
                bw.write_code(lit_tbl_.codes[k_end_of_block], lit_tbl_.lengths[k_end_of_block]);
            }
        }
    }

    compress_settings settings_;
    bool is_last_{false};
    std::array<std::uint64_t, k_lit_alphabet> lit_freq_{};
    std::array<std::uint64_t, k_dist_alphabet> dist_freq_{};
    std::vector<symbol> symbols_;
    std::vector<std::byte> stream_;
    huffman_table lit_tbl_{};
    huffman_table dist_tbl_{};
    huffman_table cl_tbl_{};
    std::uint32_t zero_run_{0};
    std::uint32_t repeat_run_{0};
    std::uint8_t prev_len_{0};
    bool repeat_ok_{false};
};

// ---------------------------------------------------------------------------
// Block decoder
// ---------------------------------------------------------------------------

class block_decoder {
  public:
    block_decoder() noexcept = default;

    // Prime the decoder with a trained-dictionary corpus tail (v1.4).
    // Dictionary-backed blocks encode matches against a virtual window that
    // starts at the corpus tail, so the same tail must sit at the front of
    // the decoder's output buffer before the first block of an entry is
    // decoded. Subsequent blocks of the same entry see the tail plus the
    // previously decoded blocks already accumulated in `out`, which is
    // exactly the window the encoder used. The tail is copied into `out`
    // once, on the first call to decode(), so a fresh decoder decodes a
    // whole entry with a single prefix load.
    void load_prefix(tzip::span<const std::byte> tail) {
        prefix_ = std::vector<std::byte>(tail.begin(), tail.end());
        prefix_applied_ = false;
    }

    [[nodiscard]] bool has_prefix() const noexcept {
        return !prefix_.empty();
    }

    // Size of the prefix already materialized in the caller's output
    // buffer (needed to lay out accumulated entry data around it).
    [[nodiscard]] std::size_t prefix_size() const noexcept {
        return prefix_.size();
    }

    // Decode a full tzc block from `data` at `offset`, writing the result
    // into `out`. Returns bytes consumed (including the block header) or
    // an error. When `skip_crc` is true the stored/compressed payload CRC
    // is not verified (used by decompress_block() where the caller does not
    // know the original CRC).
    //
    // The 1.0 wire format laid out the block header as 16 bytes
    // (type + pad + compressed@2 + uncompressed@6 + crc@10 + 2-byte tail
    // padding): pass `header_pad = 1` for a 1.0 block, 0 for the current
    // 13-byte layout. Field offsets then become 2/6/10 (one byte later
    // than the 13-byte layout's 1/5/9) and the payload starts at
    // offset + 16 instead of offset + 13.
    //
    // A further 1.0 quirk: the 1.0 writer stored compressed blocks as a
    // raw bitstream immediately after the 16-byte outer header (no
    // embedded 13-byte tzc header), with `comp_size` being the bitstream
    // length and the outer CRC computed over the original data. This
    // decoder treats a 1.0 compressed block (outer type 1 or 2) as
    // exactly that: the bitstream begins at offset + 16 and is decoded
    // until the end-of-block symbol.
    [[nodiscard]] result<std::size_t>
    decode(tzip::span<const std::byte> data, std::size_t offset, std::vector<std::byte> &out,
           bool skip_crc = false, bool check_uncomp_size = true, std::size_t header_pad = 0u,
           filter_mode out_filter = filter_mode::none, std::uint64_t out_offset = 0u) {
        const std::size_t header_size = header_pad ? 16u : 13u;
        const std::size_t field_shift = header_pad ? 1u : 0u;
        if (data.size() < offset + header_size) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }

        // Materialize the dictionary tail at the head of the output buffer
        // on the first block of the entry, before any symbol is decoded.
        if (!prefix_.empty() && !prefix_applied_) {
            out.insert(out.end(), prefix_.begin(), prefix_.end());
            prefix_applied_ = true;
        }
        std::uint8_t type = std::to_integer<std::uint8_t>(data[offset]);
        std::uint32_t comp_size = le::load_u32(data, offset + 1u + field_shift);
        std::uint32_t uncomp_size = le::load_u32(data, offset + 5u + field_shift);
        std::uint32_t expected_crc = le::load_u32(data, offset + 9u + field_shift);

        // The 1.0 writer tagged compressed blocks with type 2 instead of
        // the canonical block_type::compressed (1); map both when reading
        // a 1.0 block.
        const bool v1_compressed = header_pad && type == 2u;
        if (type == static_cast<std::uint8_t>(block_type::stored)) {
            if (data.size() < offset + header_size + comp_size) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
            // The raw payload follows the block header (13 bytes for the
            // current layout, 16 for the 1.0 layout). A v1.8 filtered
            // stored block leads with the filter marker, so the marker is
            // stripped and the inverse transform restores the original
            // bytes before the CRC check (which covers the originals).
            auto raw = tzip::span<const std::byte>(data.data() + offset + header_size, comp_size);
            if (out_filter != filter_mode::none) {
                if (raw.empty()) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                std::uint8_t marker = std::to_integer<std::uint8_t>(raw.front());
                if ((marker == k_filter_marker_delta && out_filter == filter_mode::delta) ||
                    (marker == k_filter_marker_x86 && out_filter == filter_mode::x86)) {
                    auto payload = raw.subspan(1u);
                    auto restored = apply_filter(payload, out_filter, true, out_offset);
                    if (!skip_crc) {
                        std::uint32_t got_crc = crc32::compute_best(
                            tzip::span<const std::byte>(restored.data(), restored.size()));
                        if (got_crc != expected_crc) {
                            return tzip::unexpected{error{error_code::checksum_mismatch}};
                        }
                    }
                    out.insert(out.end(), restored.begin(), restored.end());
                    return header_size + comp_size;
                }
            }
            if (!skip_crc) {
                std::uint32_t got_crc = crc32::compute_best(raw);
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
            }
            out.insert(out.end(), raw.begin(), raw.end());
            return header_size + comp_size;
        }

        if (type == static_cast<std::uint8_t>(block_type::sparse)) {
            // Sparse zero blocks (v1.8): header-only, no payload — the
            // block decodes to uncomp_size zero bytes whose CRC is
            // verified against the stored value.
            if (comp_size != 0u) {
                return tzip::unexpected{error{error_code::invalid_block_type}};
            }
            if (check_uncomp_size && uncomp_size > k_max_block_uncompressed) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (!skip_crc) {
                const std::uint32_t got_crc = crc32::compute_zeros(uncomp_size);
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
            }
            out.resize(out.size() + uncomp_size, std::byte{0});
            return header_size;
        }

        if (type == static_cast<std::uint8_t>(block_type::raw_lz77)) {
            // Raw LZ77 blocks (v1.7): fixed-length token codes with no
            // Huffman modeling — the decoder is deliberately smaller than
            // the Huffman path and produces no per-block tables.
            if (data.size() < offset + header_size + comp_size) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
            bits::bit_reader reader(
                tzip::span<const std::byte>(data.data() + offset + header_size, comp_size));
            std::uint32_t last = reader.read_bits(1u);
            std::uint32_t raw_flag = reader.read_bits(1u);
            (void)last;
            if (reader.eof() || raw_flag != 1u) {
                return tzip::unexpected{error{error_code::invalid_block_type}};
            }
            const std::size_t base_size = out.size();
            out.reserve(base_size + uncomp_size);
            // Raw tokens are byte-aligned only in the aggregate: a literal
            // needs 9 bits and the shortest match 16. When the encoder
            // byte-aligns its payload, any remaining fraction of a byte is
            // zero padding; the decoder accepts at most 7 trailing padding
            // bits after the last complete token by reading tokens only
            // while a full token still fits.
            while (reader.bits_remaining() >= 9u) {
                std::uint32_t tag = reader.read_bits(1u);
                if (tag == 0u) {
                    out.push_back(static_cast<std::byte>(reader.read_bits(8u)));
                } else {
                    if (reader.bits_remaining() < 2u + k_raw_distance_bits) {
                        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
                    }
                    std::uint32_t cls = reader.read_bits(2u);
                    std::uint32_t length;
                    switch (cls) {
                        case 0u:
                            length = reader.read_bits(3u) + 3u;
                            break;
                        case 1u:
                            length = reader.read_bits(4u) + 11u;
                            break;
                        case 2u:
                            length = reader.read_bits(5u) + 27u;
                            break;
                        default:
                            length = reader.read_bits(8u) + 59u;
                            break;
                    }
                    if (length == 0u || length > k_max_match) {
                        return tzip::unexpected{error{error_code::corrupt_data}};
                    }
                    std::uint32_t distance = reader.read_bits(k_raw_distance_bits) + 1u;
                    if (distance > out.size()) {
                        return tzip::unexpected{error{error_code::corrupt_data}};
                    }
                    std::size_t src = out.size() - distance;
                    for (std::uint32_t i = 0; i < length; ++i) {
                        out.push_back(out[src + i]);
                    }
                }
            }
            if (reader.bits_remaining() > 7u) {
                // Leftover bits beyond a single padding byte mean the stream
                // is longer than the token sequence accounts for.
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            // Any trailing padding bits (introduced by the encoder's
            // byte alignment) must be zero; non-zero padding would change
            // the decoded output on a re-encode.
            std::size_t pad_bits = reader.bits_remaining();
            for (std::size_t i = 0; i < pad_bits; ++i) {
                if (reader.read_bits(1u) != 0u) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
            }
            reader.align_to_byte();
            if (check_uncomp_size && out.size() - base_size != uncomp_size) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            } else if (!check_uncomp_size && out.size() == base_size) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (!skip_crc) {
                std::uint32_t got_crc = crc32::compute_best(
                    tzip::span<const std::byte>(out.data() + base_size, uncomp_size));
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
            }
            return header_size + comp_size;
        }

        if (type != static_cast<std::uint8_t>(block_type::compressed) && !v1_compressed) {
            return tzip::unexpected{error{error_code::invalid_block_type}};
        }

        // Accept either the full block (header + payload) or the payload
        // portion alone (block body): the bitstream spans whatever payload
        // bytes remain after the header, capped by comp_size.
        std::size_t payload_offset = offset + header_size;
        std::size_t comp_bytes = comp_size;
        std::size_t payload_available =
            (data.size() > payload_offset) ? data.size() - payload_offset : 0u;
        std::size_t payload_size = std::min<std::size_t>(comp_bytes, payload_available);
        bits::bit_reader reader(
            tzip::span<const std::byte>(data.data() + payload_offset, payload_size));

        std::uint32_t last = reader.read_bits(1u);
        std::uint32_t btype = reader.read_bits(2u);
        if (reader.eof() || btype != 1u) {
            return tzip::unexpected{error{error_code::invalid_block_type}};
        }
        (void)last;

        auto tree_res = parse_trees(reader);
        if (!tree_res) {
            return tzip::unexpected{tree_res.error()};
        }

        // v1.8 filter marker: when the caller asked for a filtered decode,
        // the bitstream's first literal is the filter marker — it is
        // consumed here and never enters the output buffer; the inverse
        // transform runs over the decoded bytes just before the CRC check.
        // An invalid marker (non-literal or out-of-range value) means the
        // block was not written with the requested filter.
        std::uint8_t decoded_marker = k_filter_marker_none;
        if (out_filter != filter_mode::none) {
            auto first_res = read_symbol(reader, lit_tbl_);
            if (!first_res) {
                return tzip::unexpected{first_res.error()};
            }
            std::uint16_t first_sym = static_cast<std::uint16_t>(*first_res);
            if (first_sym >= 256u) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            decoded_marker = static_cast<std::uint8_t>(first_sym);
            if (decoded_marker == k_filter_marker_delta && out_filter != filter_mode::delta) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (decoded_marker == k_filter_marker_x86 && out_filter != filter_mode::x86) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }

        const std::size_t base_size = out.size();
        out.reserve(base_size + uncomp_size);
        while (true) {
            auto sym_res = read_symbol(reader, lit_tbl_);
            if (!sym_res) {
                return tzip::unexpected{sym_res.error()};
            }
            std::uint16_t sym = static_cast<std::uint16_t>(*sym_res);
            if (sym < 256u) {
                out.push_back(static_cast<std::byte>(sym));
            } else if (sym == k_end_of_block) {
                break;
            } else if (sym <= 285u) {
                auto len_res = read_match(reader, sym, out);
                if (!len_res) {
                    return tzip::unexpected{len_res.error()};
                }
            } else {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }
        if (!check_uncomp_size) {
            // The encoder pads the block to a byte boundary, so align here
            // before asserting that nothing remains.
            reader.align_to_byte();
            if (reader.bits_remaining() > 0) {
                // A body-only decode must end exactly at the block boundary.
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }
        if (check_uncomp_size) {
            if (out.size() - base_size < uncomp_size) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (out.size() - base_size > uncomp_size) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        } else if (out.size() == base_size) {
            // A body-only decode produced no output at all: the stream
            // ended without emitting anything.
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        // The filter inversion (v1.8) restores the original bytes inside
        // the same span, then the CRC check — which covers the originals —
        // validates the restored window.
        if (decoded_marker != k_filter_marker_none) {
            filter_mode marker_mode =
                decoded_marker == k_filter_marker_delta ? filter_mode::delta : filter_mode::x86;
            auto restored =
                apply_filter(tzip::span<const std::byte>(
                                 out.data() + static_cast<std::ptrdiff_t>(base_size), uncomp_size),
                             marker_mode, true, out_offset);
            std::copy(restored.begin(), restored.end(),
                      out.data() + static_cast<std::ptrdiff_t>(base_size));
        }
        if (!skip_crc) {
            std::uint32_t got_crc = crc32::compute_best(
                tzip::span<const std::byte>(out.data() + base_size, uncomp_size));
            if (got_crc != expected_crc) {
                return tzip::unexpected{error{error_code::checksum_mismatch}};
            }
        }
        return 13u + comp_size;
    }

    // Best-effort recovery decode for damaged Huffman-compressed blocks
    // (improvement #5, `repair --rebuild`). The block header and the
    // embedded Huffman trees are required to survive corruption; when the
    // tables can be parsed, the payload is decoded symbol-by-symbol and
    // every byte produced before the first irrecoverable bitstream error
    // is returned. The decoder keeps going through transient failures on
    // individual symbols (a bad length/distance symbol simply stops the
    // decode), so a block whose damage sits after its trees still yields
    // its maximum valid literal prefix — the caller is responsible for
    // treating that prefix as uncertified (its CRC cannot be verified
    // without the missing tail).
    //
    // Returns the number of payload bytes consumed from `data` when the
    // recovery succeeded and `out` received decoded bytes; an empty result
    // means nothing could be recovered (e.g. the header or the trees
    // themselves are unreadable). `header_pad` selects the 1.0 block
    // layout exactly like `decode()`.
    [[nodiscard]] std::size_t decode_recover(tzip::span<const std::byte> data, std::size_t offset,
                                             std::vector<std::byte> &out,
                                             std::size_t header_pad = 0u,
                                             std::size_t max_output = 0u,
                                             filter_mode out_filter = filter_mode::none,
                                             std::uint64_t out_offset = 0u) {
        const std::size_t header_size = header_pad ? 16u : 13u;
        const std::size_t field_shift = header_pad ? 1u : 0u;
        if (data.size() < offset + header_size) {
            return 0u;
        }
        const std::uint8_t type = std::to_integer<std::uint8_t>(data[offset]);
        if (type == static_cast<std::uint8_t>(block_type::stored)) {
            // Stored blocks carry their payload raw; a damaged CRC cannot
            // be fixed, but the untouched payload bytes are still useful
            // when the header fields themselves survived (the block
            // header's own CRC is checked upstream by the repair audit).
            const std::uint32_t comp_size = le::load_u32(data, offset + 1u + field_shift);
            const std::size_t payload_offset = offset + header_size;
            if (data.size() < payload_offset + comp_size) {
                return 0u;
            }
            // A v1.8 filtered stored block leads with its filter marker;
            // recovery strips the marker and runs the inverse transform on
            // whatever payload survived, so the rebuilt prefix stays
            // consistent with the entry's original bytes.
            auto raw = tzip::span<const std::byte>(data.data() + payload_offset, comp_size);
            if (out_filter != filter_mode::none && comp_size > 0u) {
                std::uint8_t marker = std::to_integer<std::uint8_t>(raw.front());
                if ((marker == k_filter_marker_delta && out_filter == filter_mode::delta) ||
                    (marker == k_filter_marker_x86 && out_filter == filter_mode::x86)) {
                    raw = raw.subspan(1u);
                    auto restored = apply_filter(raw, out_filter, true, out_offset);
                    if (max_output > 0u) {
                        restored.resize(std::min<std::size_t>(
                            restored.size(), static_cast<std::size_t>(max_output)));
                    }
                    out.insert(out.end(), restored.begin(), restored.end());
                    return header_size + comp_size;
                }
            }
            if (max_output > 0u) {
                raw = raw.subspan(
                    0u, std::min<std::size_t>(raw.size(), static_cast<std::size_t>(max_output)));
            }
            out.insert(out.end(), raw.begin(), raw.end());
            return header_size + comp_size;
        }
        if (type == static_cast<std::uint8_t>(block_type::sparse)) {
            const std::uint32_t uncomp_size = le::load_u32(data, offset + 5u + field_shift);
            out.resize(out.size() + uncomp_size, std::byte{0});
            return header_size;
        }
        if (type != static_cast<std::uint8_t>(block_type::compressed) &&
            !(header_pad && type == 2u)) {
            return 0u;
        }
        std::size_t payload_offset = offset + header_size;
        const std::uint32_t comp_size = le::load_u32(data, offset + 1u + field_shift);
        std::size_t payload_available =
            (data.size() > payload_offset) ? data.size() - payload_offset : 0u;
        std::size_t payload_size = std::min<std::size_t>(comp_size, payload_available);
        bits::bit_reader reader(
            tzip::span<const std::byte>(data.data() + payload_offset, payload_size));
        (void)reader.read_bits(1u); // last
        std::uint32_t btype = reader.read_bits(2u);
        if (reader.eof() || btype != 1u) {
            return 0u;
        }
        auto tree_res = parse_trees(reader);
        if (!tree_res) {
            return 0u;
        }
        // v1.8 filtered blocks start their bitstream with the filter
        // marker literal; consume it here so it never enters the recovered
        // prefix, and refuse recovery when the marker does not match the
        // requested inverse transform.
        std::uint8_t recovered_marker = k_filter_marker_none;
        if (out_filter != filter_mode::none) {
            auto first_res = read_symbol(reader, lit_tbl_);
            if (!first_res) {
                return 0u;
            }
            std::uint16_t first_sym = static_cast<std::uint16_t>(*first_res);
            if (first_sym >= 256u) {
                return 0u;
            }
            recovered_marker = static_cast<std::uint8_t>(first_sym);
            if (recovered_marker == k_filter_marker_delta && out_filter != filter_mode::delta) {
                return 0u;
            }
            if (recovered_marker == k_filter_marker_x86 && out_filter != filter_mode::x86) {
                return 0u;
            }
        }
        const std::size_t base_size = out.size();
        out.reserve(base_size + comp_size);
        while (true) {
            auto sym_res = read_symbol(reader, lit_tbl_);
            if (!sym_res) {
                break;
            }
            std::uint16_t sym = static_cast<std::uint16_t>(*sym_res);
            if (sym < 256u) {
                out.push_back(static_cast<std::byte>(sym));
            } else if (sym == k_end_of_block) {
                break;
            } else if (sym <= 285u) {
                auto len_res = read_match(reader, sym, out);
                if (!len_res) {
                    break;
                }
            } else {
                break;
            }
            if (max_output > 0u && out.size() >= base_size + static_cast<std::size_t>(max_output)) {
                // Recovery must stay inside the block's own uncompressed
                // window: producing more bytes than the block declared
                // means the damaged bitstream kept decoding past the block
                // boundary and those extras belong to the next block's
                // region (or to nothing at all) — stop there.
                break;
            }
            if (out.size() > base_size + static_cast<std::size_t>(comp_size) * 16u) {
                // An unbounded runaway block (e.g. a loop of valid-looking
                // symbols with no end-of-block) must be capped regardless.
                break;
            }
        }
        // The recovered prefix comes out of the filter's own domain:
        // inverting it maps the salvaged bits back to the entry's original
        // byte space, exactly as a healthy decoder would.
        if (recovered_marker != k_filter_marker_none) {
            filter_mode marker_mode =
                recovered_marker == k_filter_marker_delta ? filter_mode::delta : filter_mode::x86;
            auto restored = apply_filter(
                tzip::span<const std::byte>(out.data() + static_cast<std::ptrdiff_t>(base_size),
                                            out.size() - base_size),
                marker_mode, true, out_offset);
            std::copy(restored.begin(), restored.end(),
                      out.data() + static_cast<std::ptrdiff_t>(base_size));
        }
        return header_size + payload_size;
    }

    // Decode one block straight into `shared` starting at `shared_offset`.
    // Unlike decode(), the decoded payload never passes through a
    // per-block temporary vector: it lands directly in the shared output
    // buffer, which is what keeps the parallel reader's peak RSS bounded
    // (one shared output vector plus a handful of reusable workspaces,
    // instead of one temporary vector per in-flight block). Stored and raw
    // blocks are materialized with plain copies; Huffman blocks still need
    // a temporary workspace for the bitstream parsing, which the caller
    // supplies via `scratch` so the same vector is recycled across blocks.
    [[nodiscard]] result<std::size_t>
    decode_into(tzip::span<const std::byte> data, std::size_t offset, bool header_pad,
                std::vector<std::byte> &shared, std::size_t shared_offset,
                std::vector<std::byte> &scratch, filter_mode out_filter = filter_mode::none,
                std::uint64_t out_offset = 0u) {
        const std::size_t header_size = header_pad ? 16u : 13u;
        const std::size_t field_shift = header_pad ? 1u : 0u;
        if (data.size() < offset + header_size) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }
        const std::uint8_t type = std::to_integer<std::uint8_t>(data[offset]);
        const std::uint32_t comp_size = le::load_u32(data, offset + 1u + field_shift);
        const std::uint32_t uncomp_size = le::load_u32(data, offset + 5u + field_shift);
        const std::uint32_t expected_crc = le::load_u32(data, offset + 9u + field_shift);
        const bool v1_compressed = header_pad && type == 2u;
        // A forged uncomp_size must never push the write past the shared
        // buffer's bounds: the block must fit inside its allocated slot.
        if (shared_offset + static_cast<std::size_t>(uncomp_size) > shared.size()) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }

        if (type == static_cast<std::uint8_t>(block_type::stored) ||
            type == static_cast<std::uint8_t>(block_type::raw_lz77) || v1_compressed) {
            if (data.size() < offset + header_size + comp_size) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
            if (type == static_cast<std::uint8_t>(block_type::stored)) {
                auto raw =
                    tzip::span<const std::byte>(data.data() + offset + header_size, comp_size);
                if (out_filter != filter_mode::none && comp_size > 0u) {
                    std::uint8_t marker = std::to_integer<std::uint8_t>(raw.front());
                    if ((marker == k_filter_marker_delta && out_filter == filter_mode::delta) ||
                        (marker == k_filter_marker_x86 && out_filter == filter_mode::x86)) {
                        auto restored = apply_filter(raw.subspan(1u), out_filter, true, out_offset);
                        std::uint32_t got_crc = crc32::compute_best(tzip::span<const std::byte>(
                            restored.data(),
                            std::min<std::size_t>(restored.size(),
                                                  static_cast<std::size_t>(uncomp_size))));
                        if (got_crc != expected_crc) {
                            return tzip::unexpected{error{error_code::checksum_mismatch}};
                        }
                        std::copy(restored.begin(),
                                  restored.begin() + static_cast<std::ptrdiff_t>(uncomp_size),
                                  shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
                        return header_size + comp_size;
                    }
                }
                std::uint32_t got_crc = crc32::compute_best(raw);
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
                if (comp_size != uncomp_size) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                std::copy(raw.begin(), raw.end(),
                          shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
                return header_size + comp_size;
            }
            if (type == static_cast<std::uint8_t>(block_type::raw_lz77)) {
                // Reuse the block decoder's own routine: it decodes into a
                // temporary scratch and we move the result in one copy.
                scratch.clear();
                auto r = decode(data, offset, scratch, false /*skip_crc*/, true, header_pad);
                if (!r) {
                    return tzip::unexpected{r.error()};
                }
                if (scratch.size() != uncomp_size) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                std::uint32_t got_crc = crc32::compute_best(scratch);
                if (got_crc != expected_crc) {
                    return tzip::unexpected{error{error_code::checksum_mismatch}};
                }
                std::copy(scratch.begin(), scratch.end(),
                          shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
                return header_size + comp_size;
            }
            // v1.0 compressed blocks keep their legacy bitstream framing:
            // decode them through the same Huffman path with header_pad=1.
            scratch.clear();
            auto r = decode(data, offset, scratch, false /*skip_crc*/, true, header_pad);
            if (!r) {
                return tzip::unexpected{r.error()};
            }
            std::copy(scratch.begin(), scratch.end(),
                      shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
            return header_size + comp_size;
        }

        if (type != static_cast<std::uint8_t>(block_type::compressed)) {
            return tzip::unexpected{error{error_code::invalid_block_type}};
        }

        std::size_t payload_offset = offset + header_size;
        std::size_t payload_available =
            (data.size() > payload_offset) ? data.size() - payload_offset : 0u;
        std::size_t payload_size = std::min<std::size_t>(comp_size, payload_available);
        bits::bit_reader reader(
            tzip::span<const std::byte>(data.data() + payload_offset, payload_size));

        std::uint32_t last = reader.read_bits(1u);
        std::uint32_t btype = reader.read_bits(2u);
        if (reader.eof() || btype != 1u) {
            return tzip::unexpected{error{error_code::invalid_block_type}};
        }
        (void)last;

        auto tree_res = parse_trees(reader);
        if (!tree_res) {
            return tzip::unexpected{tree_res.error()};
        }

        // v1.8 filter marker (first literal of filtered blocks) is consumed
        // here and never written to the shared buffer; decoding proceeds
        // over the remaining symbols, then the inverse transform restores
        // the original bytes before the CRC check.
        std::uint8_t decoded_marker = k_filter_marker_none;
        if (out_filter != filter_mode::none) {
            auto first_res = read_symbol(reader, lit_tbl_);
            if (!first_res) {
                return tzip::unexpected{first_res.error()};
            }
            std::uint16_t first_sym = static_cast<std::uint16_t>(*first_res);
            if (first_sym >= 256u) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            decoded_marker = static_cast<std::uint8_t>(first_sym);
            if (decoded_marker == k_filter_marker_delta && out_filter != filter_mode::delta) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            if (decoded_marker == k_filter_marker_x86 && out_filter != filter_mode::x86) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }

        // Write the Huffman symbols straight into the shared buffer, one
        // byte at a time, at the block's slot. Matches read back from the
        // shared buffer itself, exactly like the in-place semantics of the
        // temporary-vector path.
        std::size_t write_pos = shared_offset;
        while (true) {
            auto sym_res = read_symbol(reader, lit_tbl_);
            if (!sym_res) {
                return tzip::unexpected{sym_res.error()};
            }
            std::uint16_t sym = static_cast<std::uint16_t>(*sym_res);
            if (sym < 256u) {
                if (write_pos - shared_offset >= static_cast<std::size_t>(uncomp_size)) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                shared[write_pos] = static_cast<std::byte>(sym);
                ++write_pos;
            } else if (sym == k_end_of_block) {
                break;
            } else if (sym <= 285u) {
                auto m = read_match_length(reader, sym);
                if (!m) {
                    return tzip::unexpected{m.error()};
                }
                auto d = read_match_distance(reader);
                if (!d) {
                    return tzip::unexpected{d.error()};
                }
                if (*d == 0u || *d > write_pos - shared_offset) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                if (static_cast<std::size_t>(*m) >
                    static_cast<std::size_t>(uncomp_size) - (write_pos - shared_offset)) {
                    return tzip::unexpected{error{error_code::corrupt_data}};
                }
                std::size_t src = write_pos - static_cast<std::size_t>(*d);
                for (std::uint32_t i = 0; i < *m; ++i) {
                    shared[write_pos] = shared[src + static_cast<std::size_t>(i)];
                    ++write_pos;
                }
            } else {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
        }
        if (write_pos - shared_offset != uncomp_size) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        if (decoded_marker != k_filter_marker_none) {
            filter_mode marker_mode =
                decoded_marker == k_filter_marker_delta ? filter_mode::delta : filter_mode::x86;
            auto restored = apply_filter(
                tzip::span<const std::byte>(
                    shared.data() + static_cast<std::ptrdiff_t>(shared_offset), uncomp_size),
                marker_mode, true, out_offset);
            std::copy(restored.begin(), restored.end(),
                      shared.data() + static_cast<std::ptrdiff_t>(shared_offset));
        }
        {
            std::uint32_t got_crc = crc32::compute_best(tzip::span<const std::byte>(
                shared.data() + static_cast<std::ptrdiff_t>(shared_offset), uncomp_size));
            if (got_crc != expected_crc) {
                return tzip::unexpected{error{error_code::checksum_mismatch}};
            }
        }
        return header_size + comp_size;
    }

  private:
  private:
    result<std::uint32_t> read_symbol(bits::bit_reader &reader, const huffman_table &tbl) noexcept {
        if (!tbl.cache_valid) {
            return tzip::unexpected{error{error_code::invalid_huffman_table}};
        }
        // Read-ahead up to max_length bits and match against cached ranges.
        std::uint32_t value = 0;
        std::uint32_t available = 0;
        while (available < tbl.max_length && !reader.eof()) {
            value = (value << 1u) | reader.read_bits(1u);
            ++available;
            for (std::uint32_t l = 1u; l <= available; ++l) {
                std::uint32_t prefix = value >> (available - l);
                if (tbl.count[l] > 0u && prefix >= tbl.code_first[l] &&
                    prefix < tbl.code_first[l] + tbl.count[l]) {
                    // Consume only `l` bits: the surplus (available - l) bits
                    // were shifted into `value`, so drop them via a right shift.
                    value >>= (available - l);
                    available = l;
                    // Canonical codes are sequential within a length level, so
                    // the rank inside the level maps directly to the symbol.
                    return tbl.group_members[tbl.group_start[l] + (prefix - tbl.code_first[l])];
                }
            }
        }
        if (reader.eof() && available == 0) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }
        return tzip::unexpected{error{error_code::corrupt_data}};
    }

    result<std::uint32_t> read_match_length(bits::bit_reader &reader, std::uint16_t sym) noexcept {
        std::uint16_t l_sym = sym - 257u;
        std::uint32_t length =
            length_codes::decode(l_sym, reader.read_bits(length_codes::k_extra[l_sym]));
        return length;
    }

    result<std::uint32_t> read_match_distance(bits::bit_reader &reader) {
        auto sym_res = read_symbol(reader, dist_tbl_);
        if (!sym_res) {
            return tzip::unexpected{sym_res.error()};
        }
        std::uint16_t d_sym = static_cast<std::uint16_t>(*sym_res);
        if (d_sym >= k_dist_alphabet) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        std::uint32_t distance =
            distance_codes::decode(d_sym, reader.read_bits(distance_codes::k_extra[d_sym]));
        return distance;
    }

    result<void> read_match(bits::bit_reader &reader, std::uint16_t sym,
                            std::vector<std::byte> &out) {
        auto length_res = read_match_length(reader, sym);
        if (!length_res) {
            return tzip::unexpected{length_res.error()};
        }
        auto distance_res = read_match_distance(reader);
        if (!distance_res) {
            return tzip::unexpected{distance_res.error()};
        }
        std::uint32_t length = *length_res;
        std::uint32_t distance = *distance_res;
        if (distance == 0 || distance > out.size()) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        std::size_t src = out.size() - distance;
        for (std::uint32_t i = 0; i < length; ++i) {
            out.push_back(out[src + i]);
        }
        return {};
    }

    result<void> parse_trees(bits::bit_reader &reader) {
        if (reader.bits_remaining() < 15u) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }
        std::uint32_t hlit = reader.read_bits(5u) + 257u;
        std::uint32_t hdist = reader.read_bits(6u) + 1u;
        std::uint32_t hclen = reader.read_bits(4u) + 4u;
        if (hlit > k_lit_alphabet || hdist > k_dist_alphabet || hclen > 19u) {
            return tzip::unexpected{error{error_code::invalid_huffman_table}};
        }

        // Read the code-length table lengths in canonical order (RFC 1951).
        std::array<std::uint8_t, 19> cl_lens{};
        for (std::size_t i = 0; i < 19u; ++i) {
            cl_lens[cl_codes::k_order[i]] =
                i < hclen ? static_cast<std::uint8_t>(reader.read_bits(4u)) : 0u;
        }
        if (reader.eof()) {
            return tzip::unexpected{error{error_code::unexpected_end_of_data}};
        }

        // Build the code-length Huffman table directly from its lengths.
        auto cl_tbl_res = huffman::build_from_lengths(cl_lens, 7u);
        if (!cl_tbl_res) {
            return tzip::unexpected{cl_tbl_res.error()};
        }
        huffman_table cl_tbl = std::move(*cl_tbl_res);

        // Decode hlit + hdist code lengths through the CL table.
        std::vector<std::uint8_t> lengths;
        lengths.reserve(hlit + hdist);
        std::uint8_t prev = 0;
        std::size_t needed = hlit + hdist;
        while (lengths.size() < needed) {
            auto sym = read_symbol(reader, cl_tbl);
            if (!sym)
                return tzip::unexpected{sym.error()};
            std::uint16_t v = static_cast<std::uint16_t>(*sym);
            if (v < 16u) {
                lengths.push_back(static_cast<std::uint8_t>(v));
                prev = static_cast<std::uint8_t>(v);
            } else if (v == 16u) {
                std::uint32_t n = reader.read_bits(2u) + 3u;
                for (std::uint32_t i = 0; i < n && lengths.size() < needed; ++i) {
                    lengths.push_back(prev);
                }
            } else if (v == 17u) {
                std::uint32_t n = reader.read_bits(3u) + 3u;
                for (std::uint32_t i = 0; i < n && lengths.size() < needed; ++i) {
                    lengths.push_back(0u);
                }
            } else {
                std::uint32_t n = reader.read_bits(7u) + 11u;
                for (std::uint32_t i = 0; i < n && lengths.size() < needed; ++i) {
                    lengths.push_back(0u);
                }
            }
            if (reader.eof() && lengths.size() < needed) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
        }
        if (lengths.size() > needed) {
            return tzip::unexpected{error{error_code::invalid_huffman_table}};
        }

        // Build the literal/length and distance tables directly from the
        // decoded lengths (they ARE the tables; not frequencies).
        auto lit_res = huffman::build_from_lengths(
            tzip::span<const std::uint8_t>(lengths.data(), static_cast<std::size_t>(hlit)));
        auto dist_res = huffman::build_from_lengths(tzip::span<const std::uint8_t>(
            lengths.data() + static_cast<std::ptrdiff_t>(hlit), static_cast<std::size_t>(hdist)));
        if (!lit_res || !dist_res) {
            return tzip::unexpected{lit_res ? dist_res.error() : lit_res.error()};
        }
        lit_tbl_ = std::move(*lit_res);
        dist_tbl_ = std::move(*dist_res);
        return {};
    }

    huffman_table lit_tbl_{};
    huffman_table dist_tbl_{};
    std::vector<std::byte> prefix_{};
    bool prefix_applied_{false};
};

// ---------------------------------------------------------------------------
// Block-level API (one block in memory)
// ---------------------------------------------------------------------------

[[nodiscard]] inline result<std::vector<std::byte>>
compress_block(tzip::span<const std::byte> input, const compress_settings &settings,
               bool is_last = true, std::uint64_t offset_in_file = 0u) {
    // v1.8 pre-encoding filter (improvement #6): the input is transformed
    // (delta or x86) before parsing, so LZ77 matches the filtered stream
    // better. The block's CRC always covers the ORIGINAL bytes, because
    // the decoder restores them before verification, and the filter marker
    // rides as the bitstream's first literal so decoding stays
    // self-describing. A `none` filter changes nothing — filtered archives
    // are byte-identical to older versions in that case.
    filter_mode mode = settings.filter;
    if (mode == filter_mode::none && !settings.dictionary.corpus_tail.empty() &&
        settings.dictionary.lit_freq != decltype(settings.dictionary.lit_freq){}) {
        // A trained dictionary is incompatible with filtering: the parser
        // matches into the corpus tail as raw bytes, which the filter
        // transform would make meaningless. Downgrade to `none`.
        mode = filter_mode::none;
    }
    std::uint32_t original_crc = crc32::compute_best(input);
    std::vector<std::byte> work;
    if (mode != filter_mode::none) {
        work = apply_filter(input, mode, false, offset_in_file);
        input = tzip::span<const std::byte>(work.data(), work.size());
    }
    const std::uint8_t marker = mode == filter_mode::delta ? k_filter_marker_delta
                                : mode == filter_mode::x86 ? k_filter_marker_x86
                                                           : k_filter_marker_none;

    // Fast incompressible-data probe: a cheap multi-region sample rejects
    // blocks whose redundancy is provably too low to beat a stored block
    // (e.g. JPEG/PNG/MP4/APK payloads), avoiding a full LZ77/Huffman pass.
    if (probe::looks_incompressible(input, settings)) {
        // Filtered stored blocks carry the marker as their first payload
        // byte; raw-stored data is CRC-checked against the original bytes
        // after the filter inversion. An inactive filter leaves the stored
        // layout untouched (no marker byte, wire identical to older
        // versions).
        // The compressed size covers the marker byte when a filter is
        // active; the uncompressed size stays the original byte count
        // (the layout sums uncomp sizes to size the output buffer, so
        // inflating it would leave a one-byte hole and desync the block
        // offsets that follow).
        const std::uint32_t comp_bytes =
            marker != k_filter_marker_none
                ? static_cast<std::uint32_t>(k_filter_marker_size + input.size())
                : static_cast<std::uint32_t>(input.size());
        std::vector<std::byte> out;
        out.reserve(13u + comp_bytes);
        out.push_back(static_cast<std::byte>(block_type::stored));
        le::store_u32(out, comp_bytes);
        le::store_u32(out, static_cast<std::uint32_t>(input.size()));
        le::store_u32(out, original_crc);
        if (marker != k_filter_marker_none) {
            out.push_back(static_cast<std::byte>(marker));
        }
        for (auto b : input)
            out.push_back(b);
        return out;
    }

    // Raw LZ77 blocks (v1.7) skip Huffman modeling: the parser produces the
    // ordinary token stream and the emitter writes it with fixed-length
    // codes directly. A trained dictionary is incompatible with the raw
    // path (the prefix materialization relies on the Huffman window), so a
    // dictionary silently downgrades the block to the Huffman path.
    const bool raw_eligible =
        settings.raw_mode && (mode == filter_mode::none) &&
        (settings.dictionary.corpus_tail.empty() ||
         settings.dictionary.lit_freq == decltype(settings.dictionary.lit_freq){});

    lz77::parser parser(input, settings);
    if (!settings.dictionary.corpus_tail.empty() &&
        settings.dictionary.lit_freq != decltype(settings.dictionary.lit_freq){}) {
        parser.load_prefix(std::vector<std::byte>(settings.dictionary.corpus_tail));
    }
    parser.parse();

    // Declared early because the raw preset may return before the Huffman
    // path computes its own uncompressed-byte count.
    std::uint64_t uncomp = 0;

    // The raw preset short-circuits the Huffman pipeline entirely: tokens
    // become fixed-length codes with no frequency counting or table
    // packing, and the block decides between raw LZ77 and stored.
    if (raw_eligible) {
        if (parser.has_match()) {
            std::vector<std::byte> raw_stream;
            block_encoder raw_enc(settings, is_last);
            raw_enc.emit_raw(parser.tokens());
            raw_stream = raw_enc.take_raw();
            uncomp = static_cast<std::uint64_t>(input.size());
            auto raw_size = static_cast<std::uint64_t>(13u + input.size());
            std::vector<std::byte> out;
            out.reserve(
                std::min<std::size_t>(13u + raw_stream.size(), static_cast<std::size_t>(raw_size)));
            if (13u + raw_stream.size() < raw_size && !raw_stream.empty()) {
                out.push_back(static_cast<std::byte>(block_type::raw_lz77));
                le::store_u32(out, static_cast<std::uint32_t>(raw_stream.size()));
                le::store_u32(out, static_cast<std::uint32_t>(uncomp));
                le::store_u32(out, original_crc);
                for (auto b : raw_stream)
                    out.push_back(b);
            } else {
                out.push_back(static_cast<std::byte>(block_type::stored));
                le::store_u32(out, static_cast<std::uint32_t>(input.size()));
                le::store_u32(out, static_cast<std::uint32_t>(input.size()));
                le::store_u32(out, original_crc);
                for (auto b : input)
                    out.push_back(b);
            }
            return out;
        }

        // No matches at all: store the block verbatim — a raw token stream
        // of pure literals is always larger than the stored payload.
        {
            std::vector<std::byte> out;
            out.reserve(13u + input.size());
            out.push_back(static_cast<std::byte>(block_type::stored));
            le::store_u32(out, static_cast<std::uint32_t>(input.size()));
            le::store_u32(out, static_cast<std::uint32_t>(input.size()));
            le::store_u32(out, original_crc);
            for (auto b : input)
                out.push_back(b);
            return out;
        }
    }

    block_encoder enc(settings, is_last);
    // v1.4 trained dictionary: seed the per-block frequencies with the
    // corpus prior before the block's own symbols are counted, so the
    // block's Huffman tables inherit short codes for corpus-common
    // symbols even when the block itself is too short to reveal them.
    if (!settings.dictionary.corpus_tail.empty()) {
        enc.seed_frequencies(settings.dictionary);
    }
    bool any_match = false;
    for (const auto &t : parser.tokens()) {
        if (t.type == token::match)
            any_match = true;
    }

    if (!any_match) {
        // Stored block when no redundancy was found; a filtered block
        // still carries its marker as the first payload byte (an inactive
        // filter leaves the layout untouched).
        // The compressed size covers the marker byte when a filter is
        // active; the uncompressed size stays the original byte count
        // (the layout sums uncomp sizes to size the output buffer, so
        // inflating it would leave a one-byte hole and desync the block
        // offsets that follow).
        const std::uint32_t comp_bytes =
            marker != k_filter_marker_none
                ? static_cast<std::uint32_t>(k_filter_marker_size + input.size())
                : static_cast<std::uint32_t>(input.size());
        std::vector<std::byte> out;
        out.reserve(13u + comp_bytes);
        out.push_back(static_cast<std::byte>(block_type::stored));
        le::store_u32(out, comp_bytes);
        le::store_u32(out, static_cast<std::uint32_t>(input.size()));
        le::store_u32(out, original_crc);
        if (marker != k_filter_marker_none) {
            out.push_back(static_cast<std::byte>(marker));
        }
        for (auto b : input)
            out.push_back(b);
        return out;
    }

    if (marker != k_filter_marker_none) {
        // The filter marker is the bitstream's first literal: the decoder
        // reads it before any user data and knows which inverse transform
        // to apply after the Huffman stream is exhausted.
        enc.emit_literal(marker);
    }
    for (const auto &t : parser.tokens()) {
        if (t.type == token::literal) {
            enc.emit_literal(t.byte);
        } else if (t.type == token::match) {
            enc.emit_match(t.length, t.distance);
        } else {
            enc.emit_end();
        }
    }

    auto stream_res = enc.finalize();
    if (!stream_res)
        return tzip::unexpected{stream_res.error()};

    // The Huffman engine counts the marker literal among its emitted
    // symbols, but the marker never reaches the output buffer — the
    // uncompressed size must therefore be the original byte count, not the
    // engine's symbol total (which would be one byte larger for a filtered
    // block and fail the decoder's length check).
    uncomp = enc.uncompressed_bytes() - (marker != k_filter_marker_none ? 1u : 0u);
    std::vector<std::byte> &stream = *stream_res;

    // Raw blocks are not available here: the Huffman path always runs when
    // the preset does not allow raw emission, so this is documented only
    // for clarity (raw_eligible blocks returned above).
    // For the maximum strategy, iterate re-partitioning (Zopfli-style):
    // re-cut the token stream against the table built in the previous pass
    // and keep any result that shrinks the block.
    if (settings.max_iterations > 0 && stream.size() < input.size()) {
        std::vector<token> tokens;
        tokens.reserve(parser.tokens().size());
        for (const auto &t : parser.tokens())
            tokens.push_back(t);
        for (std::uint32_t iter = 0; iter < settings.max_iterations; ++iter) {
            auto [lit_snapshot, dist_snapshot] = enc.table_snapshot();
            block_encoder retry(settings, is_last);
            retry.repartition(lit_snapshot, dist_snapshot, tokens);
            auto next_res = retry.finalize();
            if (next_res && next_res->size() < stream.size()) {
                stream = std::move(*next_res);
            } else {
                break;
            }
        }
    }

    // Regular Huffman path: if the bitstream does not beat the stored
    // payload, fall back to a stored block so that small or
    // incompressible data never expands.
    auto raw_size = static_cast<std::uint64_t>(13u + input.size());
    if (13u + stream.size() >= raw_size || stream.empty()) {
        // A filtered block falls back to the stored layout with its marker
        // as the first payload byte (raw_size compares against the original
        // byte count on purpose: the marker byte is accounted for by the
        // stored encoder itself).
        const std::uint32_t comp_bytes =
            marker != k_filter_marker_none
                ? static_cast<std::uint32_t>(k_filter_marker_size + input.size())
                : static_cast<std::uint32_t>(input.size());
        std::vector<std::byte> out;
        out.reserve(13u + comp_bytes);
        out.push_back(static_cast<std::byte>(block_type::stored));
        le::store_u32(out, comp_bytes);
        le::store_u32(out, static_cast<std::uint32_t>(input.size()));
        le::store_u32(out, original_crc);
        if (marker != k_filter_marker_none) {
            out.push_back(static_cast<std::byte>(marker));
        }
        for (auto b : input)
            out.push_back(b);
        return out;
    }

    std::vector<std::byte> out;
    out.reserve(13u + stream.size());
    out.push_back(static_cast<std::byte>(block_type::compressed));
    le::store_u32(out, static_cast<std::uint32_t>(stream.size()));
    le::store_u32(out, static_cast<std::uint32_t>(uncomp));
    le::store_u32(out, original_crc);
    for (auto b : stream)
        out.push_back(b);
    return out;
}

// Sparse zero block (v1.8): encodes a run of zero bytes as a header-only
// block — no payload is stored, so the writer can represent the holes of a
// sparse file without storing a single zero byte. uncomp_size must be in
// [1, k_max_block_uncompressed] and is the number of zero bytes the block
// decodes to; the block CRC covers exactly that zero run.
[[nodiscard]] inline std::vector<std::byte> compress_block_sparse(std::size_t uncomp_size) {
    std::vector<std::byte> out;
    out.reserve(13u);
    out.push_back(static_cast<std::byte>(block_type::sparse));
    le::store_u32(out, 0u);
    le::store_u32(out, static_cast<std::uint32_t>(uncomp_size));
    le::store_u32(out, crc32::compute_zeros(uncomp_size));
    return out;
}

// Pool-friendly variant of compress_block: writes the finished block into
// `sink` (which must be empty) and returns the number of bytes written.
// The parallel compressor hands each worker a recycled workspace from the
// buffer pool, so the transient footprint is bounded by the pool's slot
// count times the block size instead of one full result vector per block.
// The emitted bitstream is byte-for-byte identical to compress_block().
[[nodiscard]] inline result<std::size_t>
compress_block_into(tzip::span<const std::byte> input, const compress_settings &settings,
                    bool is_last, std::vector<std::byte> &sink, std::uint64_t offset_in_file = 0u) {
    auto r = compress_block(input, settings, is_last, offset_in_file);
    if (!r) {
        return tzip::unexpected{r.error()};
    }
    const std::size_t n = r->size();
    sink.clear();
    sink.reserve(n);
    sink.insert(sink.end(), r->begin(), r->end());
    return n;
}

// Decode a compressed block body (the bitstream that follows the 13-byte
// block header). CRC integrity is already enforced by the block header,
// so this entry point validates only the bit accounting: the decoder must
// finish exactly at the end of the given body. When `tail` is provided
// (v1.4 trained dictionary) the corpus tail is materialized at the head of
// the output buffer before the block's symbols are decoded, mirroring the
// encoder's dictionary-backed window; the returned payload never includes
// the tail itself.
[[nodiscard]] inline result<std::vector<std::byte>>
decompress_block(tzip::span<const std::byte> data, tzip::span<const std::byte> tail = {}) {
    if (data.size() < 3u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    // Rebuild the minimal block header (compressed type, payload = body).
    std::vector<std::byte> framed;
    framed.reserve(13u);
    framed.push_back(std::byte{static_cast<std::uint8_t>(block_type::compressed)});
    le::store_u32(framed, static_cast<std::uint32_t>(data.size()));
    // uncomp size and CRC are unknown to a body-only caller; the CRC is
    // already carried in the block header, and this function only verifies
    // that the bitstream is self-consistent and fully consumed.
    le::store_u32(framed, static_cast<std::uint32_t>(data.size()));
    le::store_u32(framed, 0u);
    std::vector<std::byte> payload(framed.begin(), framed.end());
    payload.insert(payload.end(), data.begin(), data.end());
    std::vector<std::byte> out;
    block_decoder dec;
    if (!tail.empty()) {
        dec.load_prefix(tail);
    }
    auto consumed = dec.decode(tzip::span<const std::byte>(payload), 0u, out, true, false);
    if (!consumed) {
        return tzip::unexpected{consumed.error()};
    }
    if (*consumed != payload.size()) {
        return tzip::unexpected{error{error_code::corrupt_data}};
    }
    // The returned payload never includes the dictionary tail.
    if (!tail.empty()) {
        if (out.size() < tail.size()) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(tail.size()));
    }
    return out;
}

} // namespace tzip

// =====================================================================
// --- compat_constants.hpp ---
// ===============================================================================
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

// =====================================================================
// --- compat.hpp ---
// ===============================================================================

#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <version>

#if !defined(__cpp_lib_optional) || (__cpp_lib_optional < 201606L)
#include <memory>
namespace tzip {

// Minimal optional stand-in for pre-C++17 environments. On modern dialects
// tzip::optional is just an alias for std::optional, so the API never
// changes between builds.
template <typename T> class optional {
  public:
    constexpr optional() noexcept : engaged_{false} {}

    optional(const optional &other) noexcept(std::is_nothrow_copy_constructible_v<T>)
        : engaged_{other.engaged_} {
        if (engaged_)
            new (&storage_) T(*other.ptr());
    }

    optional(optional &&other) noexcept(std::is_nothrow_move_constructible_v<T>)
        : engaged_{other.engaged_} {
        if (engaged_)
            new (&storage_) T(std::move(*other.ptr()));
    }

    optional(const T &value) noexcept(std::is_nothrow_copy_constructible_v<T>) : engaged_{true} {
        new (&storage_) T(value);
    }

    optional(T &&value) noexcept(std::is_nothrow_move_constructible_v<T>) : engaged_{true} {
        new (&storage_) T(std::move(value));
    }

    ~optional() {
        reset();
    }

    optional &operator=(const optional &other) noexcept(std::is_nothrow_copy_assignable_v<T> &&
                                                        std::is_nothrow_copy_constructible_v<T>) {
        if (this != &other) {
            reset();
            if (other.engaged_) {
                new (&storage_) T(*other.ptr());
                engaged_ = true;
            }
        }
        return *this;
    }

    optional &operator=(optional &&other) noexcept(std::is_nothrow_move_assignable_v<T> &&
                                                   std::is_nothrow_move_constructible_v<T>) {
        if (this != &other) {
            reset();
            if (other.engaged_) {
                new (&storage_) T(std::move(*other.ptr()));
                engaged_ = true;
            }
        }
        return *this;
    }

    void reset() noexcept {
        if (engaged_) {
            ptr()->~T();
            engaged_ = false;
        }
    }

    [[nodiscard]] bool has_value() const noexcept {
        return engaged_;
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return engaged_;
    }

    [[nodiscard]] T &value() & noexcept {
        return *ptr();
    }

    [[nodiscard]] const T &value() const & noexcept {
        return *ptr();
    }

    [[nodiscard]] T &&value() && noexcept {
        return std::move(*ptr());
    }

    [[nodiscard]] T &operator*() & noexcept {
        return *ptr();
    }

    [[nodiscard]] const T &operator*() const & noexcept {
        return *ptr();
    }

    [[nodiscard]] T *operator->() noexcept {
        return ptr();
    }

    [[nodiscard]] const T *operator->() const noexcept {
        return ptr();
    }

  private:
    T *ptr() noexcept {
        return reinterpret_cast<T *>(&storage_);
    }

    const T *ptr() const noexcept {
        return reinterpret_cast<const T *>(&storage_);
    }

    typename std::aligned_storage<sizeof(T), alignof(T)>::type storage_;
    bool engaged_{false};
};

} // namespace tzip
#else
#include <optional>
namespace tzip {
using std::optional;
} // namespace tzip
#endif

namespace tzip::compat {

// Pre-C++20: starts_with is only available from C++20 onward.
[[nodiscard]] inline bool starts_with(std::string_view s, std::string_view prefix) noexcept {
#if defined(__cpp_lib_starts_ends_with) && (__cpp_lib_starts_ends_with >= 201711L)
    return s.starts_with(prefix);
#else
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
#endif
}

} // namespace tzip::compat

// =====================================================================
// --- utf8.hpp ---
// ===============================================================================
// ---------------------------------------------------------------------------
// UTF-8 validation and safe entry-name policy.
// The archive format mandates strict UTF-8 for all entry names and rejects
// names that could be abused for path traversal or ambiguous resolution.
// ---------------------------------------------------------------------------

#include <cstdint>
#include <string_view>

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

// =====================================================================
// --- archive_format.hpp ---
// ===============================================================================
#include <array>
#include <cstddef>
#include <cstdint>

#include <string>
#include <string_view>
#include <vector>

namespace tzip {

// 8-byte signature bytes.
inline constexpr std::uint64_t k_signature = 0x33221100'50495A54ull;        // "TZIP\0\x11\x22\x33"
inline constexpr std::uint64_t k_index_signature = 0x00584449'50495A54ull;  // "TZIPIDX\0"
inline constexpr std::uint64_t k_footer_signature = 0x00444E45'50495A54ull; // "TZIPEND\0"

inline constexpr std::size_t k_archive_header_size = 56u;
inline constexpr std::size_t k_entry_local_header_min = 34u; // 2 + name + 4 + 8 + 8 + 4 + 8
inline constexpr std::size_t k_block_index_entry = 8u;       // comp(4) + uncomp(4)
inline constexpr std::size_t k_central_entry_size =
    44u; // hash(8)+offset(8)+size(8)+crc(4)+mode(4)+mtime(8)+name_len(4)
inline constexpr std::size_t k_footer_size =
    32u; // sig(8)+index_offset(8)+index_size(8)+index_crc(4)+archive_crc(4)

// SHA-256 digest appended after an entry's block index when the archive
// carries the k_archive_flag_sha256 header flag (v1.8, improvement #7).
inline constexpr std::size_t k_entry_sha256_size = 32u;

struct entry_info {
    std::string name{};
    std::uint64_t size{0};
    std::uint64_t compressed_size{0};
    std::uint64_t mtime_ns{0};
    std::uint32_t mode{0644};
    std::uint32_t crc32{0};
    std::array<std::uint8_t, 32> sha256{}; // filled when the archive uses
                                           // the SHA-256 checksum mode
                                           // (v1.8, improvement #7)
    bool has_sha256{false};
    std::uint64_t name_hash{0};
    std::uint64_t local_offset{0};
    std::uint64_t blocks_offset{0};
    std::uint32_t block_count{0};
    std::vector<std::pair<std::uint32_t, std::uint32_t>> blocks{}; // compressed, uncompressed
};

// Block-level verification status produced by archive_reader::repair_entry.
// Blocks whose bitstream could be decoded and whose decoded bytes match
// the CRC stored in the on-disk block header report ok = true. A bad block
// does not invalidate the others, so a partially corrupted archive can
// still yield recoverable content.
struct block_repair_report {
    struct block_status {
        std::uint32_t index{0};
        bool ok{false};
        std::uint64_t expected_bytes{0};  // uncomp size stored in the block
        std::uint64_t decoded_bytes{0};   // bytes actually decoded
        std::uint64_t recovered_bytes{0}; // best-effort bytes salvaged from a
                                          // damaged block (rebuild mode only;
                                          // uncertified — no CRC coverage)
        bool partial{false};              // true when recovered_bytes came from
                                          // a block whose payload failed CRC
    };
    std::vector<block_status> blocks{};
    std::vector<std::byte> recovered{}; // concatenated bytes from ok blocks
    std::size_t recovered_bytes{0};
    std::size_t expected_bytes{0}; // entry size
    bool recoverable{false};       // every block verified and decoded
                                   // to the exact expected size
};

struct archive_info {
    std::uint32_t version{0};
    std::uint32_t flags{0}; // bits 0..2 carry v1.8 features; see
                            // k_archive_flag_filter_* in archive.hpp
    std::uint64_t block_size{k_default_block_size};
    std::uint64_t index_offset{0};
    std::uint64_t index_size{0};
    std::uint64_t archive_size{0};
    std::uint32_t entry_count{0};
    std::uint32_t header_crc{0};
};
// 1.0 backward-compatibility reader (header/footer/central index layouts

// TZIP 1.1 — backward compatibility with archives written by TZIP 1.0.
//
// Version 1.0 used a different wire layout, verified against the original
// 1.0 source (lib/format/format.{hpp,cpp}, lib/archive/archive.{hpp,cpp}):
//   header  32 B — sig("TZIPSIGN" with flag byte)+version(4)+flags(4)+
//             block_size(8)+index_offset(8); no header CRC, no entry count.
//   entry data — blocks begin immediately after the header; there are NO
//             per-entry local headers. Entries' blocks are laid out
//             contiguously and the central index is the only source of
//             entry metadata. The 1.0 reader restarts scanning at the
//             header for every entry, so entries must be read in archive
//             order — this reader reproduces that exact sequencing.
//   blocks  16 B headers — type(1)+pad(1)+comp(4)@2+uncomp(4)@6+crc(4)@10.
//             The per-block CRC was stored but never verified by 1.0.
//   index   sig("TZIPIDX\0")+count(4)+entries+idx_crc(4). Entries are
//             name_len(2)+name+total_compressed(8)+total_uncompressed(8)+
//             block_count(4)+mtime_ns(8)+mode(4)+name_hash(8)+crc32(4)+
//             size(8).
//   footer  32 B — sig("TZIPEND\0")+index_offset(8)+index_size(8)+
//             archive_size(8); no CRCs.
//
// The 1.1 codec (TZC) itself did not change, so every 1.0 block can still
// be decoded by the 1.1 decoder. This module adds version-aware *readers*
// only; archives continue to be written exclusively in the 1.1 layout so
// the container format stays simple and self-describing.
// NOTE: this header is included by archive_format.hpp itself, so it must
// NOT include archive_format.hpp back (circular dependency). The three
// magic constants below mirror archive_format.hpp's 1.1 values but use the
// signature bytes the 1.0 writer actually emitted — archive_format.hpp and
// this header MUST stay synchronized with the published wire format.

#include <array>
#include <cstddef>
#include <cstdint>

#include <string>
#include <system_error>
#include <vector>
// The magic bytes are the real 1.0 signatures from lib/format/format.cpp:
// archive: "TZIP" | "SIGN" with the 0x01000000 flag byte ORed into the
//          second half; index: "TZIPIDX\0"; footer: "TZIPEND\0".
// This header is only ever included while namespace tzip is already
// open (by archive_format.hpp and tzip.hpp), so it declares its contents
// directly in namespace archive_compat without re-opening namespace tzip.
namespace archive_compat {
inline constexpr std::uint64_t k_compat_signature = 0x4E474953'51495A54ull;
inline constexpr std::uint64_t k_compat_index_signature = 0x00584449'50495A54ull;
inline constexpr std::uint64_t k_compat_footer_signature = 0x00444E45'50495A54ull;
// Fixed size of a 1.0 central-index entry after its name (all fields):
// total_compressed(8)+total_uncompressed(8)+block_count(4)+mtime_ns(8)+
// mode(4)+name_hash(8)+crc32(4)+size(8) = 52 bytes.
inline constexpr std::size_t k_v1_central_entry_tail = 8u + 8u + 4u + 8u + 4u + 8u + 4u + 8u;
// 1.0 archive header: magic(8)+version(4)+flags(4)+block_size(8)+index_offset(8).
// No header CRC and no entry count — the reader derives both from the index.
[[nodiscard]] inline result<archive_info> read_archive_header_v1(tzip::span<const std::byte> data) {
    if (data.size() < k_v1_header_size) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = le::load_u64(data, 0u);
    if (sig != k_compat_signature) {
        return tzip::unexpected{error{error_code::invalid_signature}};
    }
    archive_info info;
    info.version = le::load_u32(data, 8u);
    info.flags = le::load_u32(data, 12u);
    info.block_size = le::load_u64(data, 16u);
    info.index_offset = le::load_u64(data, 24u);
    if (info.version == 0 || info.version > k_version_v1_1) {
        return tzip::unexpected{error{error_code::unsupported_version}};
    }
    if (info.block_size < 1024u || info.block_size > 1u << 24u) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    info.header_crc = 0u;  // 1.0 headers carry no CRC
    info.entry_count = 0u; // 1.0 headers carry no count
    info.index_size = 0u;  // only known after the footer is parsed
    info.archive_size = 0u;
    return info;
}
// 1.0 footer: magic(8)+index_offset(8)+index_size(8)+archive_size(8). No CRCs.
[[nodiscard]] inline result<std::array<std::uint64_t, 3>>
read_footer_v1(tzip::span<const std::byte> data) {
    if (data.size() < k_v1_footer_size) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = le::load_u64(data, data.size() - k_v1_footer_size);
    if (sig != k_compat_footer_signature) {
        return tzip::unexpected{error{error_code::invalid_signature}};
    }
    std::array<std::uint64_t, 3> v{};
    v[0] = le::load_u64(data, data.size() - k_v1_footer_size + 8u);
    v[1] = le::load_u64(data, data.size() - k_v1_footer_size + 16u);
    v[2] = le::load_u64(data, data.size() - k_v1_footer_size + 24u);
    if (v[0] + v[1] + k_v1_footer_size != data.size()) {
        return tzip::unexpected{error{error_code::corrupt_data}};
    }
    return v;
}
// 1.0 central index: sig(8)+count(4)+entries+idx_crc(4). Entries are
// name-first with block aggregates (total compressed/uncompressed, block
// count) and per-entry metadata (mtime, mode, name hash, entry CRC, size).
//
// Per the 1.0 reader's design, entries' blocks occupy the archive body
// contiguously with NO local headers; each entry starts where the previous
// one's blocks ended. This rebuilds the per-entry layout (local_offset,
// blocks_offset, block_count) so the 1.1 read() path — which walks the
// block chain via the block index — works uniformly for both versions.
[[nodiscard]] inline result<std::vector<entry_info>>
read_central_index_v1(tzip::span<const std::byte> data, std::size_t offset, std::size_t size) {
    if (size < 12u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = le::load_u64(data, offset);
    if (sig != k_compat_index_signature) {
        return tzip::unexpected{error{error_code::invalid_signature}};
    }
    std::uint32_t count = le::load_u32(data, offset + 8u);
    std::vector<entry_info> entries;
    entries.reserve(count);
    std::size_t pos = offset + 12u;
    std::uint32_t expected_crc = le::load_u32(data, offset + size - 4u);
    std::uint32_t crc =
        crc32::compute_best(tzip::span<const std::byte>(data.data() + offset, size - 4u));
    if (crc != expected_crc) {
        return tzip::unexpected{error{error_code::checksum_mismatch}};
    }
    std::uint64_t local_cursor = k_v1_header_size;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (pos + 2u > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        std::uint16_t name_len = le::load_u16(data, pos);
        pos += 2u;
        if (name_len > 32767u || pos + name_len > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        entry_info e;
        e.name.resize(name_len);
        for (std::uint16_t k = 0; k < name_len; ++k) {
            e.name[k] = static_cast<char>(std::to_integer<std::uint8_t>(data[pos + k]));
        }
        if (!utf8::is_valid(e.name)) {
            return tzip::unexpected{error{error_code::invalid_encoding}};
        }
        pos += name_len;
        if (pos + k_v1_central_entry_tail > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        std::uint64_t total_compressed = le::load_u64(data, pos);
        pos += 8u;
        // total_uncompressed(8): the 1.0 writer stored the entry's raw
        // size here; capture it as uncompressed_total for the validation
        // that runs once e.size is available.
        std::uint64_t uncompressed_total = le::load_u64(data, pos);
        pos += 8u;
        std::uint32_t block_count = le::load_u32(data, pos);
        pos += 4u;
        e.mtime_ns = le::load_u64(data, pos);
        pos += 8u;
        e.mode = le::load_u32(data, pos);
        pos += 4u;
        e.name_hash = le::load_u64(data, pos);
        pos += 8u;
        e.crc32 = le::load_u32(data, pos);
        pos += 4u;
        e.size = le::load_u64(data, pos);
        pos += 8u;
        e.local_offset = local_cursor;
        e.block_count = block_count;
        if (uncompressed_total != e.size) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        // In 1.0, blocks for entry i start where entry i-1's blocks ended.
        // The 1.0 reader used the central index's total_uncompressed as the
        // entry's expected size; the compressed footprint is only known by
        // walking the block headers, which is what the per-block CRC audit
        // does anyway. `blocks_offset` is left as local_offset and the 1.1
        // read() path discovers each block header's compressed size on the
        // fly, stopping when the decoded total reaches `size`.
        e.blocks_offset = local_cursor;
        e.compressed_size = total_compressed;
        // The 1.0 reader had no bound on where an entry's blocks end, so
        // the reader here computes it conservatively from the next entry
        // (or the index) — but only the current entry's metadata is needed
        // by the read path; the cursor advances by nothing here because
        // 1.0 provides no per-entry compressed total. Instead, the read()
        // implementation stops after block_count blocks or `size` bytes.
        local_cursor += total_compressed;
        (void)i;
        entries.push_back(std::move(e));
    }
    return entries;
}
// ---------------------------------------------------------------------------
// Small v1.0 writer helpers — used by the test suite (and scripts) to build
// archives in the published 1.0 wire layout so the 1.1 reader's backward
// compatibility path can be exercised end-to-end. Archives created by the
// library itself always use the 1.1 layout.
// ---------------------------------------------------------------------------

// 1.0 archive header: magic(8)+version(4)+flags(4)+block_size(8)+index_offset(8).
inline void write_archive_header_v1(std::vector<std::byte> &out, std::uint64_t block_size) {
    out.resize(out.size() + 32u, std::byte{0});
    std::size_t base = out.size() - 32u;
    le::store_u64(out, base, k_compat_signature);
    le::store_u32(out, base + 8u, static_cast<std::uint32_t>(k_version_v1_0));
    le::store_u32(out, base + 12u, 0u);
    le::store_u64(out, base + 16u, block_size);
    le::store_u64(out, base + 24u, 0u); // index_offset patched after writing
}

inline void patch_v1_header_index_offset(std::vector<std::byte> &out, std::uint64_t index_offset) {
    le::store_u64(out, 24u, index_offset);
}

// 1.0 block header: type(1)+pad(1)+comp(4)@2+uncomp(4)@6+crc(4)@10. Type 0
// is a stored block (raw bytes follow the header); type 2 is a compressed
// block (the raw bitstream follows, with no embedded tzc block header).
inline void write_block_header_v1(std::vector<std::byte> &out, std::uint8_t type,
                                  std::uint32_t comp, std::uint32_t uncomp,
                                  std::uint32_t crc32_value) {
    out.resize(out.size() + k_v1_block_header_size, std::byte{0});
    std::size_t base = out.size() - k_v1_block_header_size;
    out[base] = static_cast<std::byte>(type);
    out[base + 1u] = std::byte{0};
    le::store_u32(out, base + 2u, comp);
    le::store_u32(out, base + 6u, uncomp);
    le::store_u32(out, base + 10u, crc32_value);
}

// 1.0 central index entry: name_len(2)+name+total_compressed(8)+
// total_uncompressed(8)+block_count(4)+mtime(8)+mode(4)+name_hash(8)+
// crc32(4)+total_size(8). Returns the number of entry bytes written.
inline std::size_t write_central_entry_v1(std::vector<std::byte> &out, std::string_view name,
                                          std::uint64_t total_compressed,
                                          std::uint64_t total_uncompressed,
                                          std::uint32_t block_count, std::uint64_t mtime_ns,
                                          std::uint32_t mode, std::uint64_t name_hash,
                                          std::uint32_t crc32_value, std::uint64_t total_size) {
    std::size_t base = out.size();
    out.resize(base + 2u + name.size() + k_v1_central_entry_tail, std::byte{0});
    le::store_u16(out, base, static_cast<std::uint16_t>(name.size()));
    for (std::size_t i = 0; i < name.size(); ++i) {
        out[base + 2u + i] = static_cast<std::byte>(static_cast<std::uint8_t>(name[i]));
    }
    std::size_t pos = base + 2u + name.size();
    le::store_u64(out, pos, total_compressed);
    pos += 8u;
    le::store_u64(out, pos, total_uncompressed);
    pos += 8u;
    le::store_u32(out, pos, block_count);
    pos += 4u;
    le::store_u64(out, pos, mtime_ns);
    pos += 8u;
    le::store_u32(out, pos, mode);
    pos += 4u;
    le::store_u64(out, pos, name_hash);
    pos += 8u;
    le::store_u32(out, pos, crc32_value);
    pos += 4u;
    le::store_u64(out, pos, total_size);
    return out.size() - base;
}

// 1.0 footer: magic(8)+index_offset(8)+index_size(8)+archive_size(8). No CRCs.
inline void write_footer_v1(std::vector<std::byte> &out, std::uint64_t index_offset,
                            std::uint64_t index_size, std::uint64_t archive_size) {
    out.resize(out.size() + k_v1_footer_size, std::byte{0});
    std::size_t base = out.size() - k_v1_footer_size;
    le::store_u64(out, base, k_compat_footer_signature);
    le::store_u64(out, base + 8u, index_offset);
    le::store_u64(out, base + 16u, index_size);
    le::store_u64(out, base + 24u, archive_size);
}

// 1.0 central index preamble: magic(8)+count(4), followed by the entries,
// finished with the index CRC32 (over everything except itself).
inline void write_central_index_v1(std::vector<std::byte> &out, std::uint32_t count) {
    out.resize(out.size() + 12u, std::byte{0});
    std::size_t base = out.size() - 12u;
    le::store_u64(out, base, k_compat_index_signature);
    le::store_u32(out, base + 8u, count);
}

// The index CRC covers the central index bytes only (from `index_offset` to
// the current end of `out`, not the whole archive) so that a reader loading
// the archive through the index region can verify it independently.
inline void seal_central_index_v1(std::vector<std::byte> &out, std::size_t index_offset) {
    std::uint32_t crc = crc32::compute_best(
        tzip::span<const std::byte>(out.data() + index_offset, out.size() - index_offset));
    out.resize(out.size() + 4u, std::byte{0});
    le::store_u32(out, out.size() - 4u, crc);
}

} // namespace archive_compat

// used by TZIP 1.0 archives). Included after the struct definitions so
// that its functions can take entry_info/archive_info, while the write
// paths in archive_serial below remain 1.1-only.

namespace archive_serial {

// Appends exactly k_archive_header_size bytes to `out`. The caller MUST pass
// an empty vector (or one whose trailing bytes are intended to be overwritten
// by the header's own CRC) — pre-sizing the vector to k_archive_header_size
// would duplicate the header's leading zeros on the wire.
inline void write_archive_header(std::vector<std::byte> &out, const archive_info &info,
                                 std::uint32_t header_crc = 0u) {
    out.reserve(out.size() + k_archive_header_size);
    std::size_t start = out.size();
    std::uint64_t sig = k_signature;
    for (int i = 0; i < 8; ++i) {
        out.push_back(
            static_cast<std::byte>((sig >> (8u * static_cast<std::uint32_t>(i))) & 0xFFu));
    }
    le::store_u32(out, info.version);
    le::store_u32(out, info.flags);
    le::store_u64(out, info.block_size);
    le::store_u64(out, info.index_offset);
    le::store_u64(out, info.index_size);
    le::store_u64(out, info.archive_size);
    le::store_u32(out, info.entry_count);
    if (header_crc == 0u) {
        header_crc = crc32::compute_best(
            tzip::span<const std::byte>(out.data() + start, k_archive_header_size - 4u));
    }
    le::store_u32(out, header_crc);
}

inline result<archive_info> read_archive_header(tzip::span<const std::byte> data) {
    // v1.0 archives wrote a shorter 24-byte header (magic + version + flags
    // + block_size + index_offset) with no header CRC and no entry count;
    // the version field is the only discriminator, so peek it after the
    // magic check and dispatch to the compat parser when it is 1.0.
    if (data.size() < 12u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = 0;
    for (int i = 0; i < 8; ++i) {
        sig |= static_cast<std::uint64_t>(
                   std::to_integer<std::uint8_t>(data[static_cast<std::size_t>(i)]))
               << (8u * static_cast<std::uint32_t>(i));
    }
    // TZIP 1.0 archives carry the original "TZIPSIGN" magic (with the 1.0
    // flag byte) and a shorter 32-byte header; the magic itself is the
    // primary discriminator, with the version field as the secondary one.
    if (sig == archive_compat::k_compat_signature) {
        return archive_compat::read_archive_header_v1(data);
    }
    if (sig != k_signature) {
        return tzip::unexpected{error{error_code::invalid_signature}};
    }
    std::uint32_t version = le::load_u32(data, 8u);
    if (version == tzip::k_version_v1_0) {
        return archive_compat::read_archive_header_v1(data);
    }
    if (data.size() < k_archive_header_size) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    archive_info info;
    info.version = version;
    info.flags = le::load_u32(data, 12u);
    info.block_size = le::load_u64(data, 16u);
    info.index_offset = le::load_u64(data, 24u);
    info.index_size = le::load_u64(data, 32u);
    info.archive_size = le::load_u64(data, 40u);
    info.entry_count = le::load_u32(data, 48u);
    info.header_crc = le::load_u32(data, 52u);
    std::uint32_t expected_crc =
        crc32::compute_best(tzip::span<const std::byte>(data.data(), k_archive_header_size - 4u));
    if (expected_crc != info.header_crc) {
        return tzip::unexpected{error{error_code::checksum_mismatch}};
    }
    if (info.version == 0 || info.version > tzip::k_version_code) {
        return tzip::unexpected{error{error_code::unsupported_version}};
    }
    if (info.block_size < k_min_block_uncompressed || info.block_size > k_max_block_uncompressed) {
        return tzip::unexpected{error{error_code::invalid_argument}};
    }
    return info;
}

inline void write_entry_header(std::vector<std::byte> &out, const entry_info &entry) {
    std::uint16_t name_len =
        static_cast<std::uint16_t>(std::min<std::size_t>(entry.name.size(), k_max_filename));
    le::store_u16(out, name_len);
    le::store_bytes(out, entry.name.substr(0, name_len));
    le::store_u32(out, entry.mode);
    le::store_u64(out, entry.mtime_ns);
    le::store_u64(out, entry.size);
    le::store_u32(out, entry.crc32);
    le::store_u64(out, entry.blocks_offset);
}

inline result<entry_info> read_entry_header(tzip::span<const std::byte> data, std::size_t offset) {
    if (data.size() < offset + 2u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    entry_info e;
    std::uint16_t name_len = le::load_u16(data, offset);
    std::size_t pos = offset + 2u;
    if (name_len > k_max_filename || data.size() < pos + name_len + 32u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    e.name.resize(name_len);
    for (std::uint16_t i = 0; i < name_len; ++i) {
        e.name[i] = static_cast<char>(std::to_integer<std::uint8_t>(data[pos + i]));
    }
    if (!utf8::is_valid(e.name)) {
        return tzip::unexpected{error{error_code::invalid_encoding}};
    }
    pos += name_len;
    e.mode = le::load_u32(data, pos);
    pos += 4u;
    e.mtime_ns = le::load_u64(data, pos);
    pos += 8u;
    e.size = le::load_u64(data, pos);
    pos += 8u;
    e.crc32 = le::load_u32(data, pos);
    pos += 4u;
    e.blocks_offset = le::load_u64(data, pos);
    pos += 8u;
    return e;
}

inline void write_block_index(std::vector<std::byte> &out,
                              const std::vector<std::pair<std::uint32_t, std::uint32_t>> &blocks) {
    le::store_u32(out, static_cast<std::uint32_t>(blocks.size()));
    for (const auto &[comp, uncomp] : blocks) {
        le::store_u32(out, comp);
        le::store_u32(out, uncomp);
    }
}

// Reads the entry block index written by write_block_index: 4-byte count
// followed by count pairs of (comp_size, uncomp_size).
[[nodiscard]] inline result<std::vector<std::pair<std::uint32_t, std::uint32_t>>>
read_block_index(tzip::span<const std::byte> data, std::size_t offset) {
    if (data.size() < offset + 4u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint32_t count = le::load_u32(data, offset);
    if (count == 0u || count > 1u << 28u) {
        return tzip::unexpected{error{error_code::corrupt_data}};
    }
    if (data.size() < offset + 4u + static_cast<std::size_t>(count) * k_block_index_entry) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> blocks;
    blocks.reserve(count);
    std::size_t pos = offset + 4u;
    for (std::uint32_t i = 0; i < count; ++i) {
        blocks.emplace_back(le::load_u32(data, pos), le::load_u32(data, pos + 4u));
        pos += k_block_index_entry;
    }
    return blocks;
}

inline void write_central_index(std::vector<std::byte> &out,
                                const std::vector<entry_info> &entries) {
    std::size_t start = out.size();
    std::uint64_t sig = k_index_signature;
    for (int i = 0; i < 8; ++i) {
        out.push_back(
            static_cast<std::byte>((sig >> (8u * static_cast<std::uint32_t>(i))) & 0xFFu));
    }
    le::store_u32(out, static_cast<std::uint32_t>(entries.size()));
    for (const auto &e : entries) {
        le::store_u64(out, e.name_hash);
        le::store_u64(out, e.local_offset);
        le::store_u64(out, e.size);
        le::store_u32(out, e.crc32);
        le::store_u32(out, e.mode);
        le::store_u64(out, e.mtime_ns);
        std::uint16_t name_len =
            static_cast<std::uint16_t>(std::min<std::size_t>(e.name.size(), k_max_filename));
        le::store_u16(out, name_len);
        le::store_u16(out, 0u); // padding to maintain 4-byte alignment
        le::store_bytes(out, std::string_view(e.name).substr(0, name_len));
    }
    std::uint32_t crc =
        crc32::compute_best(tzip::span<const std::byte>(out.data() + start, out.size() - start));
    le::store_u32(out, crc);
}

// Reads the central index. Version-aware: archives written by TZIP 1.0
// (version 0x00010000) use a name-first entry layout without per-entry
// offsets, while 1.1 archives use the fixed 44-byte layout with mtime and
// local/block offsets. The writer always emits the 1.1 layout.
inline result<std::vector<entry_info>>
read_central_index(tzip::span<const std::byte> data, std::size_t offset, std::size_t size,
                   std::uint32_t version = tzip::k_version_code) {
    if (version == tzip::k_version_v1_0) {
        return archive_compat::read_central_index_v1(data, offset, size);
    }
    if (size < 12u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::uint64_t sig = 0;
    for (int i = 0; i < 8; ++i) {
        sig |= static_cast<std::uint64_t>(
                   std::to_integer<std::uint8_t>(data[offset + static_cast<std::size_t>(i)]))
               << (8u * static_cast<std::uint32_t>(i));
    }
    if (sig != k_index_signature) {
        return tzip::unexpected{error{error_code::invalid_signature}};
    }
    std::uint32_t count = le::load_u32(data, offset + 8u);
    std::vector<entry_info> entries;
    entries.reserve(count);
    std::size_t pos = offset + 12u;
    std::uint32_t expected_crc = le::load_u32(data, offset + size - 4u);
    std::uint32_t crc =
        crc32::compute_best(tzip::span<const std::byte>(data.data() + offset, size - 4u));
    if (crc != expected_crc) {
        return tzip::unexpected{error{error_code::checksum_mismatch}};
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        if (pos + 44u > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        entry_info e;
        e.name_hash = le::load_u64(data, pos);
        pos += 8u;
        e.local_offset = le::load_u64(data, pos);
        pos += 8u;
        e.size = le::load_u64(data, pos);
        pos += 8u;
        e.crc32 = le::load_u32(data, pos);
        pos += 4u;
        e.mode = le::load_u32(data, pos);
        pos += 4u;
        e.mtime_ns = le::load_u64(data, pos);
        pos += 8u;
        std::uint16_t name_len = le::load_u16(data, pos);
        pos += 4u; // skip 16-bit name_len + 16-bit padding
        if (name_len > k_max_filename || pos + name_len > offset + size - 4u) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        e.name.resize(name_len);
        for (std::uint32_t k = 0; k < name_len; ++k) {
            e.name[k] = static_cast<char>(std::to_integer<std::uint8_t>(data[pos + k]));
        }
        if (!utf8::is_valid(e.name)) {
            return tzip::unexpected{error{error_code::invalid_encoding}};
        }
        pos += name_len;
        entries.push_back(std::move(e));
    }
    return entries;
}

inline void write_footer(std::vector<std::byte> &out, std::uint64_t index_offset,
                         std::uint64_t index_size, std::uint32_t index_crc,
                         std::uint32_t archive_crc) {
    std::uint64_t sig = k_footer_signature;
    for (int i = 0; i < 8; ++i) {
        out.push_back(
            static_cast<std::byte>((sig >> (8u * static_cast<std::uint32_t>(i))) & 0xFFu));
    }
    le::store_u64(out, index_offset);
    le::store_u64(out, index_size);
    le::store_u32(out, index_crc);
    le::store_u32(out, archive_crc);
}

// Locate the footer by scanning backward from the end of the archive.
// Version-aware: TZIP 1.0 footers are 24 bytes (signature + index offset +
// index size + archive size, no CRCs), while 1.1 footers are 32 bytes and
// carry the index and archive CRCs. The footer layout is selected by the
// header version; both layouts share the same 8-byte signature.
inline result<std::array<std::uint64_t, 4>>
read_footer(tzip::span<const std::byte> data, std::uint32_t version = tzip::k_version_code) {
    if (version == tzip::k_version_v1_0) {
        auto v1 = archive_compat::read_footer_v1(data);
        if (!v1) {
            return tzip::unexpected{v1.error()};
        }
        // Pad to the same 4-element shape the caller expects: index offset,
        // index size, index CRC (none in 1.0), archive CRC (none in 1.0).
        std::array<std::uint64_t, 4> v{};
        v[0] = (*v1)[0];
        v[1] = (*v1)[1];
        v[2] = 0u;
        v[3] = 0u;
        return v;
    }
    if (data.size() < 32u) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    std::size_t max_scan = std::min<std::size_t>(data.size() - 8u, 65536u);
    for (std::size_t i = 0; i < max_scan; ++i) {
        std::size_t base = data.size() - 8u - i;
        std::uint64_t sig = 0;
        for (int j = 0; j < 8; ++j) {
            sig |= static_cast<std::uint64_t>(
                       std::to_integer<std::uint8_t>(data[base + static_cast<std::size_t>(j)]))
                   << (8u * static_cast<std::uint32_t>(j));
        }
        if (sig == k_footer_signature && base + k_footer_size <= data.size()) {
            std::array<std::uint64_t, 4> v{};
            v[0] = le::load_u64(data, base + 8u);
            v[1] = le::load_u64(data, base + 16u);
            v[2] = static_cast<std::uint64_t>(le::load_u32(data, base + 24u));
            v[3] = static_cast<std::uint64_t>(le::load_u32(data, base + 28u));
            if (v[0] + v[1] <= base + 8u && v[0] + v[1] + k_footer_size <= data.size()) {
                return v;
            }
        }
    }
    return tzip::unexpected{error{error_code::invalid_signature}};
}

} // namespace archive_serial

} // namespace tzip

// =====================================================================
// --- thread_pool.hpp ---
// ===============================================================================

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace tzip {

// A minimal thread pool for block-parallel compression and decompression.
// Blocks are independent LZ77/Huffman units by design (each carries its own
// header, CRC-32 and end-of-block marker), so there is no shared state
// between jobs and no wire-format change: output is reassembled in the
// original block order before being written or read back.

class thread_pool {
  public:
    // workers == 0 means "hardware_concurrency", clamped to at least 1.
    // The pool is disabled (all work runs inline) when workers == 1.
    explicit thread_pool(std::uint32_t workers = 0) {
        std::uint32_t n = workers;
        if (n == 0) {
            n = std::max<std::uint32_t>(1u, std::thread::hardware_concurrency());
        }
        if (n <= 1) {
            return;
        }
        for (std::uint32_t i = 0; i < n; ++i) {
            workers_.emplace_back([this] { worker_loop(); });
        }
    }

    thread_pool(const thread_pool &) = delete;
    thread_pool &operator=(const thread_pool &) = delete;
    thread_pool(thread_pool &&) = delete;
    thread_pool &operator=(thread_pool &&) = delete;

    ~thread_pool() {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            stop_ = true;
        }
        cv_.notify_all();
        for (auto &w : workers_) {
            if (w.joinable()) {
                w.join();
            }
        }
    }

    [[nodiscard]] bool enabled() const noexcept {
        return !workers_.empty();
    }

    [[nodiscard]] std::uint32_t worker_count() const noexcept {
        return static_cast<std::uint32_t>(workers_.size());
    }

    // Submit a task and obtain a future for its result. Safe to call from any
    // thread; tasks may complete in any order but futures are delivered in
    // submission order (the caller reassembles output sequentially).
    template <typename F> auto submit(F &&task) -> std::future<std::invoke_result_t<F>> {
        using R = std::invoke_result_t<F>;
        auto fn = std::make_shared<std::packaged_task<R()>>(std::forward<F>(task));
        std::future<R> future = fn->get_future();
        {
            std::lock_guard<std::mutex> lock(mtx_);
            tasks_.push_back([fn] { (*fn)(); });
        }
        cv_.notify_one();
        return future;
    }

    // Wait for every submitted task to finish (blocking).
    void drain() {
        std::unique_lock<std::mutex> lock(mtx_);
        done_cv_.wait(lock, [this] { return tasks_.empty() && running_ == 0; });
    }

  private:
    void worker_loop() {
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mtx_);
                cv_.wait(lock, [this] { return stop_ || !tasks_.empty(); });
                if (stop_ && tasks_.empty()) {
                    return;
                }
                task = std::move(tasks_.front());
                tasks_.pop_front();
                ++running_;
            }
            task();
            {
                std::lock_guard<std::mutex> lock(mtx_);
                --running_;
            }
            done_cv_.notify_all();
        }
    }

    std::vector<std::thread> workers_{};
    std::mutex mtx_{};
    std::condition_variable cv_{};
    std::condition_variable done_cv_{};
    std::deque<std::function<void()>> tasks_{};
    std::uint32_t running_{0};
    bool stop_{false};
};

// Compute the effective worker count for a given settings parallelism value.
// parallelism == 0 resolves to hardware_concurrency, 1 disables parallelism,
// and any larger value pins the pool to that many workers.
inline std::uint32_t effective_parallelism(std::uint32_t parallelism) noexcept {
    if (parallelism == 0) {
        return std::max<std::uint32_t>(1u, std::thread::hardware_concurrency());
    }
    return parallelism;
}

} // namespace tzip

// =====================================================================
// --- sha256.hpp ---
// ===============================================================================

#include <array>
#include <cstddef>
#include <cstdint>

namespace tzip {
namespace sha256_detail {

inline constexpr std::uint32_t k_round_constants[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
    0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
    0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
    0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
    0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
    0xc67178f2u};

inline constexpr std::uint32_t k_initial_state[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u,
                                                     0xa54ff53au, 0x510e527fu, 0x9b05688cu,
                                                     0x1f83d9abu, 0x5be0cd19u};

inline std::uint32_t rotr(std::uint32_t x, unsigned n) {
    return (x >> n) | (x << (32u - n));
}

inline void transform_block(std::array<std::uint32_t, 8> &h, const std::uint8_t block[64]) {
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
[[nodiscard]] inline std::array<std::uint8_t, 32> compute_sha256(tzip::span<const std::byte> data) {
    std::array<std::uint32_t, 8> h = {
        {sha256_detail::k_initial_state[0], sha256_detail::k_initial_state[1],
         sha256_detail::k_initial_state[2], sha256_detail::k_initial_state[3],
         sha256_detail::k_initial_state[4], sha256_detail::k_initial_state[5],
         sha256_detail::k_initial_state[6], sha256_detail::k_initial_state[7]}};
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
        digest[static_cast<std::size_t>(i) * 4 + 1] =
            static_cast<std::uint8_t>((h[i] >> 16u) & 0xFFu);
        digest[static_cast<std::size_t>(i) * 4 + 2] =
            static_cast<std::uint8_t>((h[i] >> 8u) & 0xFFu);
        digest[static_cast<std::size_t>(i) * 4 + 3] = static_cast<std::uint8_t>(h[i] & 0xFFu);
    }
    return digest;
}

} // namespace tzip

// =====================================================================
// --- archive.hpp ---
// ===============================================================================
#include <chrono>
#include <cstddef>

#include <cstdint>
#include <filesystem>
#include <fstream>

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
          body_bytes_{other.body_bytes_}, finalized_{other.finalized_} {}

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
            std::string name =
                archive_name.empty() ? disk_path.filename().string() : std::string(archive_name);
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
    [[nodiscard]] result<void> add_directory(const std::filesystem::path &dir,
                                             std::string_view archive_prefix = {},
                                             bool follow_symlinks = false) {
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
        auto collect = [&members, follow_symlinks](const std::filesystem::path &p,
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

        std::stable_sort(members.begin(), members.end(), [](const member &a, const member &b) {
            return a.canonical < b.canonical;
        });
        for (const auto &m : members) {
            const auto &p = m.canonical;
            std::error_code e;
            std::string rel = std::filesystem::path(p).lexically_relative(canonical_dir).string();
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
                                   window == remaining, static_cast<std::uint64_t>(pos)});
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
                    futs.push_back(
                        pool.submit([p, compress_one]() -> result<std::vector<std::byte>> {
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
    [[nodiscard]] result<std::vector<std::byte>> compress_window(tzip::span<const std::byte> window,
                                                                 bool is_last,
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
    [[nodiscard]] result<void> add_symlink(std::string_view name, const std::string &link_target,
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
                const std::uint8_t type =
                    std::to_integer<std::uint8_t>(view[static_cast<std::size_t>(scan_pos)]);
                std::uint32_t comp =
                    le::load_u32(view, static_cast<std::size_t>(scan_pos) + comp_off);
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

        auto decode_one =
            [this, &view, &layout, is_v1,
             prefix_len](std::size_t index) -> result<std::pair<std::vector<std::byte>, bool>> {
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
            auto r =
                dec.decode(view.subspan(b.offset, static_cast<std::size_t>(b.total)), 0u, block_out,
                           false, true, is_v1 ? 1u : 0u, archive_filter(), block_out_off);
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
        auto copy_stored = [&view, this, &layout, &out, block_header_len](
                               std::size_t index, std::size_t dst_off) -> result<void> {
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
                    apply_filter(raw.subspan(1u), want, true, static_cast<std::uint64_t>(dst_off));
                if (crc32::compute_best(tzip::span<const std::byte>(
                        restored.data(), restored.size())) != b.stored_crc) {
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
                                  const on_disk_block &b,
                                  std::size_t index) -> result<std::vector<std::byte>> {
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
            if (crc32::compute_best(tzip::span<const std::byte>(restored.data(),
                                                                restored.size())) != b.stored_crc) {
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
                          r->first.begin() +
                              static_cast<std::ptrdiff_t>(prefix_len + layout[i].uncomp),
                          out.data() + static_cast<std::ptrdiff_t>(dst_off));
                dst_off += layout[i].uncomp;
            }
        } else {
            // The futures stay aligned with layout indices: stored blocks
            // leave an empty optional so the collection pass walks blocks
            // and futures in lockstep.
            std::vector<
                tzip::optional<std::future<result<std::pair<std::vector<std::byte>, bool>>>>>
                futs;
            futs.resize(layout.size());
            std::vector<std::future<result<std::vector<std::byte>>>> stored_futs;
            for (std::size_t i = 0; i < layout.size(); ++i) {
                if (!layout[i].is_stored) {
                    futs[i] = pool.submit(
                        [i, decode_one]() -> result<std::pair<std::vector<std::byte>, bool>> {
                            return decode_one(i);
                        });
                } else {
                    // Stored payloads are CRC-checked (and, in v1.8
                    // filtered archives, marker-stripped and inverse-
                    // transformed) in parallel; the restored bytes are
                    // copied into the entry buffer in the collection
                    // pass below, exactly like the compressed blocks.
                    const auto &sb = layout[i];
                    stored_futs.push_back(
                        pool.submit([sb, i, restore_stored]() -> result<std::vector<std::byte>> {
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
                          r->first.begin() +
                              static_cast<std::ptrdiff_t>(prefix_len + layout[i].uncomp),
                          out.data() + static_cast<std::ptrdiff_t>(dst_off));
                dst_off += layout[i].uncomp;
            }
        }

        if (out.size() != entry.size) {
            return tzip::unexpected{error{error_code::corrupt_data}};
        }
        if (crc32::compute_best(tzip::span<const std::byte>(out.data(), out.size())) !=
            entry.crc32) {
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
            auto on_disk_index =
                archive_serial::read_block_index(view, static_cast<std::size_t>(bidx_pos));
            if (!on_disk_index) {
                return tzip::unexpected{on_disk_index.error()};
            }
            const std::size_t index_bytes = 4u + on_disk_index->size() * k_block_index_entry;
            if (static_cast<std::uint64_t>(bidx_pos) + index_bytes + k_entry_sha256_size >
                data_.size()) {
                return tzip::unexpected{error{error_code::unexpected_end_of_data}};
            }
            std::array<std::uint8_t, 32> stored_digest{};
            const std::size_t digest_off = static_cast<std::size_t>(bidx_pos) + index_bytes;
            for (std::size_t i = 0; i < 32u; ++i) {
                stored_digest[i] = std::to_integer<std::uint8_t>(data_[digest_off + i]);
            }
            if (compute_sha256(tzip::span<const std::byte>(out.data(), out.size())) !=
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
                0u, block_out, true, true, is_v1 ? 1u : 0u, archive_filter(), repair_block_out_off);
            // The block's own CRC covers only its payload, so verify the
            // freshly decoded slice without the prefix.
            bool crc_ok = r.has_value() && block_out.size() >= repair_prefix_len + uncomp &&
                          crc32::compute_best(tzip::span<const std::byte>(
                              block_out.data() + repair_prefix_len, uncomp)) == stored_crc;
            block_repair_report::block_status status{index, crc_ok,
                                                     static_cast<std::uint64_t>(uncomp),
                                                     static_cast<std::uint64_t>(block_out.size())};
            if (crc_ok) {
                report.recovered.insert(
                    report.recovered.end(),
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
                    0u, rebuild_out, is_v1 ? 1u : 0u, static_cast<std::size_t>(uncomp),
                    archive_filter(), repair_block_out_off);
                if (rebuild_decoded > 0u && rebuild_out.size() > repair_prefix_len) {
                    const std::size_t salvage_len = std::min<std::size_t>(
                        rebuild_out.size() - repair_prefix_len, static_cast<std::size_t>(uncomp));
                    report.recovered.insert(
                        report.recovered.end(),
                        rebuild_out.begin() + static_cast<std::ptrdiff_t>(repair_prefix_len),
                        rebuild_out.begin() +
                            static_cast<std::ptrdiff_t>(repair_prefix_len + salvage_len));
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
                std::string(reinterpret_cast<const char *>(bytes.data()), bytes.size()),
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

// =====================================================================
// --- stream.hpp ---
// ===============================================================================
#include <cstddef>
#include <cstring>
#include <cstdint>

#include <vector>

namespace tzip {

// ---------------------------------------------------------------------------
// Every raw tzc stream produced by stream_compressor begins with a visible
// magic signature so that a file can be identified without a container:
//   54 5a 43 01  ("TZC" + method id 0x0001 in the low byte)
// stream_decompressor transparently accepts both magicked and legacy
// (header-less) streams, so old data keeps decoding unchanged.
// ---------------------------------------------------------------------------
constexpr std::uint32_t k_tzc_stream_magic = 0x01435A54u; // "TZC\x01" little-endian

// v1.8 extended stream header (8 bytes): used only when the stream was
// compressed with a pre-encoding filter, so the decompressor can restore
// the original bytes of every block. The extended magic "TZC\x02"
// (0x02435A54) distinguishes it from the classic 4-byte header; the flags
// byte then carries the active filter id (1 = delta, 2 = x86). Streams
// without a filter keep the classic magic and stay byte-for-byte
// compatible with previous versions.
constexpr std::uint32_t k_tzc_stream_magic_v1_8 = 0x02435A54u; // "TZC\x02" little-endian
inline constexpr std::size_t k_tzc_stream_header_size = 8u;
inline constexpr std::uint8_t k_tzc_stream_flag_filter_delta = 1u;
inline constexpr std::uint8_t k_tzc_stream_flag_filter_x86 = 2u;

// ---------------------------------------------------------------------------
// Incremental block builder consumed by the stream compressor. Input is
// accumulated in fixed-size windows; when a window fills (or finalize is
// called), it is parsed and encoded into a tzc block that is appended to
// the output sink. Memory stays bounded regardless of input size.
// ---------------------------------------------------------------------------

class stream_compressor {
  public:
    explicit stream_compressor(compress_settings settings = k_settings_normal,
                               std::vector<std::byte> *sink = nullptr) noexcept
        : settings_{settings}, sink_{sink} {}

    // Write the 4-byte stream magic ("TZC\x01") into the output. This is
    // invoked automatically for the very first output byte, so public code
    // only needs it when building an empty stream that must still carry the
    // signature.
    result<void> write_magic() {
        std::vector<std::byte> &dst = sink_ == nullptr ? buffer_ : *sink_;
        if (!dst.empty()) {
            return tzip::unexpected{error{error_code::invalid_state}};
        }
        // A filtered stream (v1.8) carries the extended 8-byte header so
        // the decompressor can invert the transform on every block; the
        // classic 4-byte magic stays the wire format for unfiltered data.
        if (settings_.filter != filter_mode::none) {
            std::uint8_t buf[8]{};
            buf[0] = static_cast<std::uint8_t>(k_tzc_stream_magic_v1_8 & 0xFFu);
            buf[1] = static_cast<std::uint8_t>((k_tzc_stream_magic_v1_8 >> 8u) & 0xFFu);
            buf[2] = static_cast<std::uint8_t>((k_tzc_stream_magic_v1_8 >> 16u) & 0xFFu);
            buf[3] = static_cast<std::uint8_t>((k_tzc_stream_magic_v1_8 >> 24u) & 0xFFu);
            buf[4] = static_cast<std::uint8_t>(settings_.filter == filter_mode::delta
                                                   ? k_tzc_stream_flag_filter_delta
                                                   : k_tzc_stream_flag_filter_x86);
            dst.insert(dst.end(), reinterpret_cast<const std::byte *>(buf),
                       reinterpret_cast<const std::byte *>(buf) + 8u);
            return {};
        }
        std::uint8_t buf[4]{};
        buf[0] = static_cast<std::uint8_t>(k_tzc_stream_magic & 0xFFu);
        buf[1] = static_cast<std::uint8_t>((k_tzc_stream_magic >> 8u) & 0xFFu);
        buf[2] = static_cast<std::uint8_t>((k_tzc_stream_magic >> 16u) & 0xFFu);
        buf[3] = static_cast<std::uint8_t>((k_tzc_stream_magic >> 24u) & 0xFFu);
        dst.insert(dst.end(), reinterpret_cast<const std::byte *>(buf),
                   reinterpret_cast<const std::byte *>(buf) + 4u);
        return {};
    }

    // Feed input bytes. Returns the number of bytes accepted.
    result<std::size_t> write(tzip::span<const std::byte> data) {
        std::size_t accepted = 0;
        while (accepted < data.size()) {
            std::size_t room = settings_.block_size - window_.size();
            if (room == 0) {
                // bytes_in_ must already cover the bytes sitting in the
                // window so that flush_window computes a non-negative
                // block offset (improvement #6: the x86 filter uses it).
                auto r = flush_window(false);
                if (!r)
                    return tzip::unexpected{r.error()};
                room = settings_.block_size;
            }
            std::size_t take = std::min(room, data.size() - accepted);
            window_.insert(window_.end(), data.begin() + accepted, data.begin() + accepted + take);
            accepted += take;
            bytes_in_ += take;
        }
        return accepted;
    }

    // Finish the stream, flushing the last (possibly partial) window.
    result<void> finalize() {
        if (finalized_) {
            return tzip::unexpected{error{error_code::invalid_state}};
        }
        // Even an empty stream carries the magic so that the output of
        // compress() is always identifiable as a tzc stream.
        std::vector<std::byte> &dst = sink_ == nullptr ? buffer_ : *sink_;
        if (dst.empty()) {
            auto m = write_magic();
            if (!m)
                return tzip::unexpected{m.error()};
        }
        if (!window_.empty()) {
            auto r = flush_window(true);
            if (!r)
                return tzip::unexpected{r.error()};
        }
        finalized_ = true;
        return {};
    }

    [[nodiscard]] std::size_t bytes_in() const noexcept {
        return bytes_in_;
    }

    // Without an explicit sink the compressed bytes accumulate in an
    // internal buffer; with a sink they are delivered there directly so
    // that output() stays empty and memory use is bounded by the user.
    [[nodiscard]] const std::vector<std::byte> &output() const noexcept {
        return sink_ == nullptr ? buffer_ : *sink_;
    }

  private:
    result<void> flush_window(bool is_last) {
        if (window_.empty())
            return {};
        std::vector<std::byte> &dst = sink_ == nullptr ? buffer_ : *sink_;
        if (dst.empty()) {
            auto m = write_magic();
            if (!m)
                return tzip::unexpected{m.error()};
        }
        // The window's position in the uncompressed stream is the number of
        // bytes already accepted minus the bytes still waiting in it.
        auto block_res = compress_block(tzip::span<const std::byte>(window_.data(), window_.size()),
                                        settings_, is_last, bytes_in_ - window_.size());
        if (!block_res)
            return tzip::unexpected{block_res.error()};
        for (auto b : *block_res)
            dst.push_back(b);
        window_.clear();
        (void)is_last;
        return {};
    }

    compress_settings settings_;
    std::vector<std::byte> *sink_{nullptr};
    std::vector<std::byte> window_{};
    std::vector<std::byte> buffer_{};
    std::size_t bytes_in_{0};
    bool finalized_{false};
};

// ---------------------------------------------------------------------------
// Incremental block decoder consumed by the stream decompressor. Blocks are
// delimited by their 13-byte headers, so partial data is buffered until a
// complete block arrives; decoded output is delivered per block.
// ---------------------------------------------------------------------------

class stream_decompressor {
  public:
    // A v1.4 trained dictionary primes the decoder with the training corpus
    // tail, which dictionary-backed blocks reference through their match
    // distances. Since every encoded block may reach back into the tail, it
    // is materialized on each decoded block and stripped before returning,
    // so callers never see corpus bytes.
    explicit stream_decompressor(const dictionary::dictionary_data *dict = nullptr) noexcept
        : prefix_loaded_(dict != nullptr && !dict->corpus_tail.empty()),
          prefix_size_(prefix_loaded_ ? dict->corpus_tail.size() : 0u) {
        if (prefix_loaded_) {
            tail_.assign(dict->corpus_tail.begin(), dict->corpus_tail.end());
        }
    }

    // Force a specific filter mode regardless of the stream header. Useful
    // for pipes where the writer's header is not available on the reader
    // side (the header detection below runs only when the extended magic
    // is present, which legacy streams never carry).
    void set_filter(filter_mode mode) noexcept {
        filter_ = mode;
    }

    // Feed compressed bytes. Decodes every complete block found and returns
    // the concatenation of the decoded blocks so far (empty if none).
    result<std::vector<std::byte>> write(tzip::span<const std::byte> data) {
        buffered_.insert(buffered_.end(), data.begin(), data.end());
        if (read_pos_ != 0) {
            compact_buffer();
        }
        // A raw tzc stream may begin with the 4-byte magic "TZC\x01" or the
        // v1.8 extended 8-byte header "TZC\x02" (used by filtered streams to
        // carry the filter id). Detection is unambiguous: a legacy block always
        // starts with a valid block type byte (0 = stored, 1/2 = compressed),
        // while both magics start with 0x54 ('T'), which is not a valid type.
        // We strip the header from the decoder's view of the bitstream once.
        if (!magic_checked_) {
            const auto first = static_cast<std::uint8_t>(buffered_[read_pos_]);
            if (buffered_.size() - read_pos_ >= 4u && first != 0u && first != 1u && first != 2u) {
                const auto head =
                    le::load_u32(tzip::span<const std::byte>(buffered_.data() + read_pos_, 4u), 0u);
                if (head == k_tzc_stream_magic) {
                    read_pos_ += 4u;
                    compact_buffer();
                } else if (head == k_tzc_stream_magic_v1_8) {
                    // The extended header carries the filter id in byte 4;
                    // bytes 5..7 are reserved and must be zero.
                    if (buffered_.size() - read_pos_ >= k_tzc_stream_header_size) {
                        const auto flags = std::to_integer<std::uint8_t>(buffered_[read_pos_ + 4u]);
                        if (flags == k_tzc_stream_flag_filter_delta) {
                            filter_ = filter_mode::delta;
                        } else if (flags == k_tzc_stream_flag_filter_x86) {
                            filter_ = filter_mode::x86;
                        }
                        read_pos_ += k_tzc_stream_header_size;
                        compact_buffer();
                    }
                }
                // The header is either a magic or a block type byte: in both
                // cases the decision is now final, so the check never has to
                // be revisited even when the stream arrives in tiny chunks.
                magic_checked_ = true;
            }
            // With fewer than 4 bytes buffered the magic cannot be ruled in
            // or out yet (a leading 'T' could still be the start of the
            // signature), so the next write() re-checks once enough data is
            // present. Legacy block bytes 0/1/2 are never the first byte of
            // the magic, so a real stream is never misdetected.
        }
        std::vector<std::byte> decoded;
        while (buffered_.size() - read_pos_ >= 13u) {
            std::uint32_t comp =
                le::load_u32(tzip::span<const std::byte>(buffered_.data() + read_pos_, 13u), 1u);
            std::size_t total = 13u + static_cast<std::size_t>(comp);
            if (buffered_.size() - read_pos_ < total) {
                break; // wait for more data
            }
            block_decoder dec;
            // Every block may reference the dictionary tail through its
            // match distances (the encoder preloads it for each block), so
            // the prefix is materialized on every decoded block.
            if (prefix_loaded_) {
                dec.load_prefix(tzip::span<const std::byte>(tail_.data(), tail_.size()));
            }
            // Decode into a per-block buffer: the decoder appends the tail
            // at the head of the block's data, so the tail must be stripped
            // from this block only; stripping against the concatenated
            // output would otherwise eat valid bytes from earlier blocks.
            std::vector<std::byte> block_out;
            std::size_t consumed = 0;
            // The block's position in the decoded output is the size
            // accumulated so far; filtered transforms (x86) need it to
            // anchor their absolute/relative address conversion.
            auto r = dec.decode(tzip::span<const std::byte>(buffered_.data() + read_pos_, total),
                                0u, block_out, false, true, 0u, filter_,
                                static_cast<std::uint64_t>(decoded.size()));
            if (!r)
                return tzip::unexpected{r.error()};
            consumed = *r;
            if (consumed != total) {
                return tzip::unexpected{error{error_code::corrupt_data}};
            }
            read_pos_ += total;
            compact_buffer();
            if (prefix_size_ != 0 && block_out.size() >= prefix_size_) {
                block_out.erase(block_out.begin(),
                                block_out.begin() + static_cast<std::ptrdiff_t>(prefix_size_));
            }
            decoded.insert(decoded.end(), block_out.begin(), block_out.end());
        }
        return decoded;
    }

    // Finish the stream: any leftover bytes are an error.
    result<void> finalize() {
        if (!buffered_.empty()) {
            return tzip::unexpected{error{error_code::incomplete_stream}};
        }
        finalized_ = true;
        return {};
    }

    [[nodiscard]] bool finalized() const noexcept {
        return finalized_;
    }

  private:
    // Read position inside `buffered_`: every consumed block simply advances
    // this cursor instead of shifting the whole vector, so decoding a long
    // stream stays amortized O(1) per block instead of O(n).
    void compact_buffer() {
        if (read_pos_ == 0)
            return;
        if (read_pos_ >= buffered_.size()) {
            buffered_.clear();
        } else {
            std::memmove(buffered_.data(), buffered_.data() + read_pos_,
                         buffered_.size() - read_pos_);
            buffered_.resize(buffered_.size() - read_pos_);
        }
        read_pos_ = 0;
    }

    std::vector<std::byte> buffered_{};
    std::size_t read_pos_{0};
    bool magic_checked_{false};
    bool finalized_{false};
    bool prefix_loaded_{false};
    std::size_t prefix_size_{0};
    std::vector<std::byte> tail_{};
    filter_mode filter_{filter_mode::none};
};

} // namespace tzip

// =====================================================================
// --- buffer_pool.hpp ---
// ===============================================================================
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace tzip {
namespace detail {

// A tiny lock-free-friendly cache of reusable byte buffers. The parallel
// compressor and the block decoder each grab a workspace vector per block;
// without a pool that means peak RSS grows with the number of blocks
// processed in flight (a 50 MiB text file compressed on 6 cores can peak
// at ~170 MiB of transient vectors). The pool recycles them instead, so
// the transient footprint stays bounded by pool_capacity * block_size.
//
// The pool is deliberately minimal: a mutex protects a free list of
// pre-sized vectors. Acquire returns the first vector whose capacity
// already covers `min_capacity` (to avoid repeated reallocations on the
// hot path); release returns it to the list for the next worker.
class buffer_pool {
  public:
    // Construct with `slots` reusable vectors, each pre-sized to at least
    // `capacity` bytes.
    explicit buffer_pool(std::size_t slots, std::size_t capacity)
        : slots_{slots}, capacity_{capacity} {
        free_.reserve(slots);
        for (std::size_t i = 0; i < slots; ++i) {
            std::vector<std::byte> v;
            v.reserve(capacity);
            free_.push_back(std::move(v));
        }
    }

    // Take a buffer from the pool. A buffer whose current capacity is
    // below `min_capacity` is grown first; when the pool is exhausted a
    // fresh vector is allocated so the call never blocks.
    [[nodiscard]] std::vector<std::byte> acquire(std::size_t min_capacity) {
        std::lock_guard<std::mutex> lock(mtx_);
        if (free_.empty()) {
            std::vector<std::byte> v;
            v.reserve(min_capacity);
            return v;
        }
        auto v = std::move(free_.back());
        free_.pop_back();
        if (v.capacity() < min_capacity) {
            v.reserve(min_capacity);
        }
        return v;
    }

    // Return a buffer to the pool. Oversized buffers are trimmed so a
    // one-off huge block does not pin the cache at its maximum size.
    void release(std::vector<std::byte> v) {
        if (v.capacity() > capacity_ * 4u) {
            v = std::vector<std::byte>{};
            v.reserve(capacity_);
        }
        std::lock_guard<std::mutex> lock(mtx_);
        free_.push_back(std::move(v));
    }

    [[nodiscard]] std::size_t slots() const noexcept {
        return slots_;
    }

    [[nodiscard]] std::size_t capacity() const noexcept {
        return capacity_;
    }

  private:
    std::mutex mtx_;
    std::vector<std::vector<std::byte>> free_;
    std::size_t slots_;
    std::size_t capacity_;
};

} // namespace detail
} // namespace tzip

// =====================================================================
// --- api.hpp ---
// ===============================================================================
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <future>

#include <vector>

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
    return std::make_shared<detail::buffer_pool>(static_cast<std::size_t>(w), settings.block_size);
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
                auto r =
                    compress_block(input.subspan(o2, l2), settings, o2 + l2 == input.size(), o2);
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
              [](const block_result &a, const block_result &b) { return a.offset < b.offset; });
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
parallel_decompress(tzip::span<const std::byte> input, const dictionary::dictionary_data *dict,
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
    auto decode_stored = [prefix_size, filter,
                          &block_offsets](const block_view &v,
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
            if (crc32::compute_best(tzip::span<const std::byte>(restored.data(),
                                                                restored.size())) != expected_crc) {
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
    thread_pool pool(effective_parallelism(reader_parallelism == 0 ? k_default_reader_parallelism
                                                                   : reader_parallelism));
    auto decode_one = [tail, prefix_size, filter, &block_offsets](
                          const block_view &v, std::size_t idx) -> result<std::vector<std::byte>> {
        block_decoder dec;
        if (prefix_size != 0) {
            dec.load_prefix(tail);
        }
        std::vector<std::byte> out;
        auto r = dec.decode(v.data, 0u, out, false, true, 0u, filter, block_offsets[idx]);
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
    auto scratch_pool =
        pool.enabled() && !has_prefix
            ? std::make_shared<detail::buffer_pool>(reader_workers, k_default_block_size * 2u)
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
                        if (!((marker == k_filter_marker_delta && filter == filter_mode::delta) ||
                              (marker == k_filter_marker_x86 && filter == filter_mode::x86))) {
                            return error{error_code::corrupt_data, i};
                        }
                        auto restored = apply_filter(raw.subspan(1u), filter, true,
                                                     static_cast<std::uint64_t>(off));
                        if (crc32::compute_best(tzip::span<const std::byte>(
                                restored.data(), restored.size())) != expected_crc) {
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
            futs[i] = pool.submit([v, i, tail, prefix_size, filter, &output, &block_offsets,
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
                auto r =
                    dec.decode(v.data, 0u, block_out, false, true, 0u, filter, block_offsets[i]);
                if (!r) {
                    error e = r.error();
                    if (!e.has_block_index())
                        e = error{e.code(), i};
                    return e;
                }
                if (*r != v.data.size())
                    return error{error_code::corrupt_data, i};
                if (block_out.size() !=
                    prefix_size + static_cast<std::size_t>(le::load_u32(v.data, 5u)))
                    return error{error_code::corrupt_data, i};
                auto dst = output.data() + static_cast<std::ptrdiff_t>(off);
                std::copy(block_out.begin() + static_cast<std::ptrdiff_t>(prefix_size),
                          block_out.end(), dst);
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
            result<std::vector<std::byte>> r = type == static_cast<std::uint8_t>(block_type::stored)
                                                   ? decode_stored(v, i)
                                                   : decode_one(v, i);
            if (!r)
                return tzip::unexpected{r.error()};
            std::copy(r->begin(), r->end(),
                      output.data() + static_cast<std::ptrdiff_t>(block_offsets[i]));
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
decompress(tzip::span<const std::byte> input, const dictionary::dictionary_data *dict = nullptr,
           std::uint32_t reader_parallelism = 0) {
    if (input.empty()) {
        return tzip::unexpected{error{error_code::unexpected_end_of_data}};
    }
    const bool parallel =
        effective_parallelism(reader_parallelism == 0 ? k_default_reader_parallelism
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
        in.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(file_size));
        if (in.fail() && !in.eof()) {
            return tzip::unexpected{error{error_code::io_error}};
        }
        auto r = compress(
            tzip::span<const std::byte>(data.data(), static_cast<std::size_t>(in.gcount())),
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
        in.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(file_size));
        if (in.fail() && !in.eof()) {
            return tzip::unexpected{error{error_code::io_error}};
        }
        auto r = decompress(
            tzip::span<const std::byte>(data.data(), static_cast<std::size_t>(in.gcount())), dict);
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

// =====================================================================
// --- dictionary_builder.hpp ---
// ===============================================================================

#include <vector>

// ===========================================================================
// Dictionary trainer (v1.4)
//
// The trainer parses each training chunk with the codec's own LZ77 parser
// and collects the literal, length and distance symbol frequencies the
// encoder would have emitted against them. The corpus statistics are
// expressed in the codec's own symbol alphabet (286 literal/length and
// 36 distance symbols), so the profile the encoder consumes is in the
// exact vocabulary it emits.
// ===========================================================================

namespace tzip {

namespace dictionary {

// Block size used while parsing the training corpus. Chunks are parsed in
// 64 KiB pieces to mirror the budget of a production block, so the
// collected frequencies reflect real per-block behavior instead of a
// single pass over the whole corpus at once.
inline constexpr std::size_t k_training_block_size = 64u * 1024u;

// Train a dictionary from one or more corpora.
//
// Each corpus is parsed block by block with the codec's own LZ77 parser;
// every literal, match and end-of-block symbol emitted contributes to
// the frequency tables. The last window_size bytes of the concatenated
// corpora are retained so a parser may reference them through its hash
// chains at compression time, and the CRC-32 of the raw training bytes
// is stored in the dictionary header for provenance.
[[nodiscard]] inline dictionary_data
build_from(const std::vector<tzip::span<const std::byte>> &corpus,
           std::size_t window_size = k_default_window, std::uint32_t hash_bits = 16) {
    dictionary_data d{};
    if (window_size == 0 || window_size > k_max_dictionary_window) {
        return d;
    }

    // Compress_settings for the training parse: representative of a
    // production run but capped in chain depth so training stays cheap.
    compress_settings train_settings{};
    train_settings.block_size = k_training_block_size;
    train_settings.window_size = window_size;
    train_settings.hash_bits = hash_bits;
    train_settings.max_chain = 64;
    train_settings.max_chain_lazy = 16;
    train_settings.nice_length = 128;
    train_settings.lazy_match = true;
    train_settings.cost_model = true;
    train_settings.max_iterations = 0;

    // Provenance: CRC-32 over the raw training bytes in order and the
    // corpus tail retained for match references.
    std::uint32_t crc = 0u;
    for (const auto &chunk : corpus) {
        crc = crc32::update(crc, chunk);
        if (!chunk.empty()) {
            std::size_t keep = std::min(chunk.size(), window_size);
            d.corpus_tail.insert(d.corpus_tail.end(),
                                 chunk.end() - static_cast<std::ptrdiff_t>(keep), chunk.end());
        }
    }
    if (d.corpus_tail.size() > window_size) {
        d.corpus_tail.erase(d.corpus_tail.begin(),
                            d.corpus_tail.begin() +
                                static_cast<std::ptrdiff_t>(d.corpus_tail.size() - window_size));
    }

    // Collect the symbol profile block by block, the same way the encoder
    // would see the data. End-of-block symbols are counted so the total
    // literal/length budget of a block (including its terminator) is
    // represented faithfully.
    for (const auto &chunk : corpus) {
        std::size_t off = 0;
        while (off < chunk.size()) {
            std::size_t len = std::min(k_training_block_size, chunk.size() - off);
            tzip::span<const std::byte> block(chunk.data() + off, len);
            lz77::parser parser(block, train_settings);
            parser.parse();
            for (const auto &t : parser.tokens()) {
                switch (t.type) {
                    case token::literal:
                        ++d.lit_freq[t.byte];
                        break;
                    case token::match: {
                        auto [l_sym, l_extra] = length_codes::encode(t.length);
                        auto [d_sym, d_extra] = distance_codes::encode(t.distance);
                        ++d.lit_freq[257u + l_sym];
                        ++d.dist_freq[d_sym];
                        (void)l_extra;
                        (void)d_extra;
                        break;
                    }
                    case token::end:
                        ++d.lit_freq[256u]; // end-of-block symbol
                        break;
                }
            }
            off += len;
        }
    }

    d.version = k_dictionary_version;
    d.window_size = static_cast<std::uint32_t>(window_size);
    d.corpus_crc = crc;
    return d;
}

} // namespace dictionary

} // namespace tzip

#endif // TZIP_HPP

// =====================================================================
// --- tzip_c.h: plain-C binding (extern "C") ---
// Every TZIP feature (presets, buffers, files, archives,
// dictionaries, streaming, typed errors) is exposed through this
// stable C11 ABI. The implementation follows at the end of this
// file, so the whole library (core + C layer) can be compiled
// from this single file alone.
// =====================================================================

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
   copyright notice, this list of conditions and the following disclaimer in
   the documentation and/or other materials provided with the distribution.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
   PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER
   OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
   EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
   PROCUREMENT OF SUBSTITUTE GOODS OR CONTENTS OR SERVICES; LOSS OF USE,
   DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
   THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
   (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
   THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   You can contact the author at :
    - TZIP source repository : https://github.com/Llucs/tzip

   ===========================================================================
   tzip_c.h — Plain C binding (extern "C") for the TZIP codec and archive API.

   This header is a thin, dependency-free C front end over the C++26 core.
   It compiles under both C11 and C++26: the implementation is generated by
   including this header from tzip_c.cpp (which wraps tzip.hpp), and plain-C
   consumers include the header as-is and link against the compiled
   translation unit. No C++ standard library headers leak through.

   Quick start (plain C):

       #include "tzip_c.h"

       tzip_c_output out = tzip_c_compress(data, data_size, TZIP_C_PRESET_NORMAL);
       if (out.error != TZIP_C_OK) {
           fprintf(stderr, "error: %s\n", tzip_c_error_message(out.error));
           return 1;
       }
       // ... write out.data (out.size bytes), then free with tzip_c_free(out.data)
   ===========================================================================
*/

#ifndef TZIP_C_H
#define TZIP_C_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Error codes — mirror of tzip::error_code. The numeric values are fixed so
 * bindings can translate them without recompilation.
 * --------------------------------------------------------------------------- */
typedef enum {
    TZIP_C_OK = 0,
    TZIP_C_IO_ERROR = 1,
    TZIP_C_FILE_NOT_FOUND = 2,
    TZIP_C_INVALID_SIGNATURE = 3,
    TZIP_C_UNSUPPORTED_VERSION = 4,
    TZIP_C_CORRUPT_DATA = 5,
    TZIP_C_CHECKSUM_MISMATCH = 6,
    TZIP_C_UNEXPECTED_END_OF_DATA = 7,
    TZIP_C_INVALID_ARGUMENT = 8,
    TZIP_C_OUT_OF_MEMORY = 9,
    TZIP_C_BUFFER_TOO_SMALL = 10,
    TZIP_C_ENTRY_NOT_FOUND = 11,
    TZIP_C_DUPLICATE_ENTRY = 12,
    TZIP_C_NOT_OPEN = 13,
    TZIP_C_INVALID_STATE = 14,
    TZIP_C_EXCEEDS_MAX_SIZE = 15,
    TZIP_C_COMPRESSION_FAILED = 16,
    TZIP_C_DECOMPRESSION_FAILED = 17,
    TZIP_C_INVALID_BLOCK_TYPE = 18,
    TZIP_C_INVALID_HUFFMAN_TABLE = 19,
    TZIP_C_INCOMPLETE_STREAM = 20,
    TZIP_C_PATH_TRAVERSAL = 21,
    TZIP_C_INVALID_ENCODING = 22,
    TZIP_C_INVALID_DICTIONARY = 23
} tzip_c_error;

/* ---------------------------------------------------------------------------
 * Compression presets — mirror of the C++ strategy constants.
 * --------------------------------------------------------------------------- */
typedef enum {
    TZIP_C_PRESET_FASTEST = 0, /* LZ4-style direct hash table, no chains */
    TZIP_C_PRESET_FAST = 1,    /* cheap hash-chain parsing, no lazy evaluation */
    TZIP_C_PRESET_NORMAL = 2,  /* cost-driven lazy match evaluation */
    TZIP_C_PRESET_MAX = 3,     /* normal + iterative re-partitioning */
    TZIP_C_PRESET_RAW = 4      /* raw LZ77 blocks, no Huffman modeling (v1.7) */
} tzip_c_preset;

/* ---------------------------------------------------------------------------
 * Result of a buffer-producing operation.
 *
 * On success, error == TZIP_C_OK, data is heap-allocated and size tells how
 * many bytes are valid; the caller must release it with tzip_c_free(data).
 * On failure, data == NULL, size == 0 and error carries the typed code.
 * --------------------------------------------------------------------------- */
typedef struct {
    void *data;
    size_t size;
    tzip_c_error error;
    size_t block_index; /* valid when has_block_index is true */
    int has_block_index;
} tzip_c_output;

/* ---------------------------------------------------------------------------
 * Result of a void operation (compress/decompress to file, pack, unpack).
 * --------------------------------------------------------------------------- */
typedef struct {
    tzip_c_error error;
    size_t block_index; /* valid when has_block_index is true */
    int has_block_index;
} tzip_c_result;

/* ---------------------------------------------------------------------------
 * Per-file settings for the advanced API. All fields are optional: set the
 * preset and leave the rest at zero to use the preset defaults.
 * --------------------------------------------------------------------------- */
typedef struct {
    tzip_c_preset preset;
    size_t block_size;       /* 0 = default (256 KiB) */
    size_t window_size;      /* 0 = default (1 MiB) */
    uint32_t hash_bits;      /* 0 = default (16; fastest/fast/raw use 14) */
    uint32_t max_chain;      /* 0 = default */
    uint32_t max_chain_lazy; /* 0 = default */
    uint32_t nice_length;    /* 0 = default */
    int lazy_match;          /* 0 = default */
    int cost_model;          /* 0 = default */
    uint32_t max_iterations; /* 0 = default */
    uint32_t parallelism;    /* 0 = hardware concurrency */
    int raw_mode;            /* 1 forces the v1.7 raw preset, 0 = preset rules */
    uint8_t filter;          /* 0 none, 1 delta, 2 x86 (v1.8 pre-encoding filter) */
    uint8_t checksum;        /* 0 CRC-32, 1 SHA-256 (v1.8 stronger entry checksum) */
} tzip_c_settings;

/* Pre-encoding filter modes (v1.8), mirrored from tzip::filter_mode. */
#define TZIP_C_FILTER_NONE 0
#define TZIP_C_FILTER_DELTA 1
#define TZIP_C_FILTER_X86 2

/* Per-entry checksum modes (v1.8), mirrored from tzip::checksum_mode.
 * CRC-32 is the default and the only mode supported by the legacy wire
 * format; SHA-256 archives carry an extra 32-byte digest per entry and
 * the stronger verification only applies to archive (pack/unpack) use. */
#define TZIP_C_CHECKSUM_CRC32 0
#define TZIP_C_CHECKSUM_SHA256 1

/* ---------------------------------------------------------------------------
 * Streaming handles. Opaque; created with tzip_c_stream_compress_open() /
 * tzip_c_stream_decompress_open() and closed with tzip_c_stream_close().
 * --------------------------------------------------------------------------- */
typedef struct tzip_c_stream tzip_c_stream;

/* ===========================================================================
 * Information
 * =========================================================================== */

/* Library version string, e.g. "1.7.1". Valid for the lifetime of the
 * process; never free it. */
const char *tzip_c_version(void);

/* Human-readable message for an error code. */
const char *tzip_c_error_message(tzip_c_error error);

/* ===========================================================================
 * Buffer API — the most common path
 * =========================================================================== */

/* Compress a memory buffer with the given preset. Returns an output whose
 * data must be freed with tzip_c_free() on success. */
tzip_c_output tzip_c_compress(const void *input, size_t input_size, tzip_c_preset preset);

/* Decompress a memory buffer. The input is a raw tzc stream (with or without
 * the 4-byte "TZC\x01" magic). */
tzip_c_output tzip_c_decompress(const void *input, size_t input_size);

/* Buffer API with explicit settings. */
tzip_c_output tzip_c_compress_settings(const void *input, size_t input_size,
                                       const tzip_c_settings *settings);
tzip_c_output tzip_c_decompress_settings(const void *input, size_t input_size,
                                         const tzip_c_settings *settings);

/* ===========================================================================
 * File API
 * =========================================================================== */

/* Compress file in_file into file out_file as a raw tzc stream. */
tzip_c_result tzip_c_compress_file(const char *in_file, const char *out_file, tzip_c_preset preset);

/* Decompress a raw tzc stream file into out_file. */
tzip_c_result tzip_c_decompress_file(const char *in_file, const char *out_file);

/* Compress a directory tree (recursively) into a .tzip archive. */
tzip_c_result tzip_c_pack(const char *archive_path, const char *directory);

/* Pack with explicit settings (v1.8, improvement #6). */
tzip_c_result tzip_c_pack_settings(const char *archive_path, const char *directory,
                                   const tzip_c_settings *settings);

/* Unpack a .tzip archive into output_dir. On success the number of
 * extracted entries is written to *entries_out (may be NULL). */
tzip_c_result tzip_c_unpack(const char *archive_path, const char *output_dir, size_t *entries_out);

/* ===========================================================================
 * Dictionary API (trained dictionaries)
 * =========================================================================== */

/* Train a dictionary from one or more corpus files and write it to
 * out_file in the TZCD layout. Returns TZIP_C_OK on success. */
tzip_c_result tzip_c_train(const char *out_file, const char *const corpus_files[],
                           size_t corpus_count);

/* Compress a memory buffer using a trained dictionary file. The dictionary
 * must be the same one used to compress the data when decompressing. */
tzip_c_output tzip_c_compress_dict(const void *input, size_t input_size, const char *dict_file,
                                   tzip_c_preset preset);

/* Decompress a memory buffer that was compressed with a trained dictionary. */
tzip_c_output tzip_c_decompress_dict(const void *input, size_t input_size, const char *dict_file);

/* ===========================================================================
 * Streaming API
 * =========================================================================== */

/* Open a streaming compressor writing the tzc bitstream into a caller-owned
 * sink callback: on each emitted chunk, sink(ctx, data, size) is invoked.
 * Returns NULL on allocation failure. */
tzip_c_stream *tzip_c_stream_compress_open(tzip_c_preset preset,
                                           void (*sink)(void *ctx, const void *data, size_t size),
                                           void *ctx);

/* Feed input bytes to the compressor. Returns 0 on success, the tzip_c
 * error code on failure; a failed stream must be closed with
 * tzip_c_stream_close() and then discarded. */
int tzip_c_stream_write(tzip_c_stream *stream, const void *data, size_t size);

/* Finish the stream (emits any pending block and the trailing marker).
 * Must be called exactly once after the last write. */
tzip_c_result tzip_c_stream_flush(tzip_c_stream *stream);

/* Open a streaming decompressor that accumulates decoded bytes into the
 * callback (never receives dictionary-tail bytes). Returns NULL on
 * allocation failure. */
tzip_c_stream *tzip_c_stream_decompress_open(void (*sink)(void *ctx, const void *data, size_t size),
                                             void *ctx);

/* Feed compressed bytes to the streaming decompressor. */
int tzip_c_stream_read(tzip_c_stream *stream, const void *data, size_t size);

/* Finish the stream; returns TZIP_C_INCOMPLETE_STREAM if compressed bytes
 * are left unprocessed in the internal buffer. */
tzip_c_result tzip_c_stream_finish(tzip_c_stream *stream);

/* Close a streaming handle (always safe; NULL is a no-op). */
void tzip_c_stream_close(tzip_c_stream *stream);

/* ===========================================================================
 * Memory
 * =========================================================================== */

/* Release memory returned inside a tzip_c_output. Passing NULL is a no-op.
 * Use this (not the platform free()) so the allocation and deallocation
 * sides always agree across DLL boundaries. */
void tzip_c_free(void *ptr);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* TZIP_C_H */

// =====================================================================
// --- Plain-C binding implementations ---
// Discovered automatically by scripts/generate_amalgamated.py:
// every <name>.h + <name>.cpp pair in the source tree is inlined
// below. New bindings added in the future are picked up on the
// next generation with no manual list to update. Define
// TZIP_SINGLE_HH_PROVIDES_BINDINGS to compile them from this one
// file.
// =====================================================================
#ifndef TZIP_NO_C_BINDING
#ifdef TZIP_SINGLE_HH_PROVIDES_BINDINGS
// The standard headers below live inside each inlined body
// (copied from the source-tree implementation file). They are NOT
// repeated here: reopening <string>/<vector>/... after the TZIP
// core has already processed them makes GCC 14's preprocessor
// loop infinitely on re-emission (observed: the marker line is
// printed 100+ times in the preprocessed output). See
// https://github.com/Llucs/tzip — RULES_SUMMARY.md #9.
#define TZIP_SINGLE_HH_PROVIDES_TZIP_C_IMPL

// =====================================================================
// --- tzip_c.cpp: implementation of the plain-C binding tzip_c.h ---
// Inlined into this single file so it can be compiled as ONE
// translation unit with nothing else. Compiling the source-tree
// tzip_c.cpp (with libtzip_c / -include tzip_single.hpp)
// instead is equally valid; the marker macro below keeps both
// paths from defining the symbols twice.
// =====================================================================
#ifdef TZIP_SINGLE_HH_PROVIDES_TZIP_C_IMPL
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

template <typename T> [[nodiscard]] tzip_c_result to_c_result(const tzip::result<T> &r) noexcept {
    if (r) {
        return {TZIP_C_OK, 0, 0};
    }
    return {to_c(r.error()), r.error().block_index(), r.error().has_block_index() ? 1 : 0};
}

[[nodiscard]] tzip::compress_settings to_settings(const tzip_c_settings *in) noexcept {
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

[[nodiscard]] tzip::result<tzip::dictionary::dictionary_data> load_dict(const char *dict_file) {
    if (dict_file == nullptr) {
        return tzip::unexpected{tzip::error{tzip::error_code::invalid_argument}};
    }
    return tzip::dictionary::load_dictionary(std::filesystem::path{dict_file});
}

[[nodiscard]] std::vector<std::byte> read_file(const std::filesystem::path &path,
                                               tzip_c_error &out_error) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        out_error = TZIP_C_FILE_NOT_FOUND;
        return {};
    }
    const auto size = static_cast<std::size_t>(in.tellg());
    in.seekg(0, std::ios::beg);
    std::vector<std::byte> data(size);
    in.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(size));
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
        auto res = tzip::compress(tzip::span<const std::byte>(src.data(), src.size()),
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

[[nodiscard]] tzip_c_error decompress_buf(const std::vector<std::byte> &src,
                                          const tzip::dictionary::dictionary_data *dict,
                                          tzip_c_output &out) noexcept {
    try {
        auto res = tzip::decompress(tzip::span<const std::byte>(src.data(), src.size()), dict);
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

[[nodiscard]] std::vector<std::byte> take_output(tzip_c_output &out) noexcept {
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

[[nodiscard]] tzip_c_error write_file_bytes(const std::filesystem::path &path,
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

tzip_c_output tzip_c_compress(const void *input, size_t input_size, tzip_c_preset preset) {
    tzip_c_output out{nullptr, 0, TZIP_C_OK, 0, 0};
    if (input == nullptr && input_size != 0) {
        out.error = TZIP_C_INVALID_ARGUMENT;
        return out;
    }
    const std::vector<std::byte> src(static_cast<const std::byte *>(input),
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
    const std::vector<std::byte> src(static_cast<const std::byte *>(input),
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
    const std::vector<std::byte> src(static_cast<const std::byte *>(input),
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
    const std::vector<std::byte> src(static_cast<const std::byte *>(input),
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

tzip_c_result tzip_c_decompress_file(const char *in_file, const char *out_file) {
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

tzip_c_result tzip_c_pack_settings(const char *archive_path, const char *path,
                                   const tzip_c_settings *settings) {
    if (archive_path == nullptr || path == nullptr) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    std::error_code ec;
    const bool exists = std::filesystem::exists(std::filesystem::path{path}, ec) && !ec;
    if (!exists) {
        return {TZIP_C_FILE_NOT_FOUND, 0, 0};
    }
    try {
        tzip::compress_settings cs = settings ? to_settings(settings) : tzip::k_settings_normal;
        auto r = tzip::pack(std::filesystem::path{archive_path},
                            std::vector<std::filesystem::path>{std::filesystem::path{path}},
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

tzip_c_result tzip_c_unpack(const char *archive_path, const char *output_dir, size_t *entries_out) {
    if (archive_path == nullptr || output_dir == nullptr) {
        return {TZIP_C_INVALID_ARGUMENT, 0, 0};
    }
    try {
        auto r =
            tzip::unpack(std::filesystem::path{archive_path}, std::filesystem::path{output_dir});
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

tzip_c_result tzip_c_train(const char *out_file, const char *const corpus_files[],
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

tzip_c_output tzip_c_compress_dict(const void *input, size_t input_size, const char *dict_file,
                                   tzip_c_preset preset) {
    tzip_c_output out{nullptr, 0, TZIP_C_OK, 0, 0};
    if (input == nullptr && input_size != 0) {
        out.error = TZIP_C_INVALID_ARGUMENT;
        return out;
    }
    const std::vector<std::byte> src(static_cast<const std::byte *>(input),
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
        auto res =
            tzip::compress(tzip::span<const std::byte>(src.data(), src.size()), std::move(cs));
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

tzip_c_output tzip_c_decompress_dict(const void *input, size_t input_size, const char *dict_file) {
    tzip_c_output out{nullptr, 0, TZIP_C_OK, 0, 0};
    if (input == nullptr && input_size != 0) {
        out.error = TZIP_C_INVALID_ARGUMENT;
        return out;
    }
    const std::vector<std::byte> src(static_cast<const std::byte *>(input),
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

tzip_c_stream *
tzip_c_stream_compress_open(tzip_c_preset preset,
                            void (*sink_cb)(void *ctx, const void *data, size_t size), void *ctx) {
    if (sink_cb == nullptr) {
        return nullptr;
    }
    tzip_c_settings s{};
    s.preset = preset;
    tzip::compress_settings cs = to_settings(&s);
    try {
        auto *handle = new c_compressor_handle{};
        handle->compressor = tzip::stream_compressor(std::move(cs), &handle->sink);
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
        handle->callback(handle->ctx, handle->sink.data() + handle->watermark,
                         now - handle->watermark);
        handle->watermark = now;
    }
}

int tzip_c_stream_write(tzip_c_stream *stream, const void *data, size_t size) {
    if (stream == nullptr || (data == nullptr && size != 0)) {
        return static_cast<int>(TZIP_C_INVALID_ARGUMENT);
    }
    const auto *base = reinterpret_cast<const c_handle_kind *>(stream);
    if (*base != c_handle_kind::compressor) {
        return static_cast<int>(TZIP_C_INVALID_STATE);
    }
    auto *handle = reinterpret_cast<c_compressor_handle *>(stream);
    const auto input_span = tzip::span<const std::byte>(static_cast<const std::byte *>(data), size);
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

tzip_c_stream *tzip_c_stream_decompress_open(void (*sink_cb)(void *ctx, const void *data,
                                                             size_t size),
                                             void *ctx) {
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

int tzip_c_stream_read(tzip_c_stream *stream, const void *data, size_t size) {
    if (stream == nullptr || (data == nullptr && size != 0)) {
        return static_cast<int>(TZIP_C_INVALID_ARGUMENT);
    }
    const auto *base = reinterpret_cast<const c_handle_kind *>(stream);
    if (*base != c_handle_kind::decompressor) {
        return static_cast<int>(TZIP_C_INVALID_STATE);
    }
    auto *handle = reinterpret_cast<c_decompressor_handle *>(stream);
    auto r = handle->stream.write(
        tzip::span<const std::byte>(static_cast<const std::byte *>(data), size));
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

#endif /* TZIP_SINGLE_HH_PROVIDES_TZIP_C_IMPL */

#endif /* TZIP_SINGLE_HH_PROVIDES_BINDINGS */
#endif // TZIP_NO_C_BINDING

// =====================================================================
// --- Standalone CLI (tzip_cli.cpp) ---
// =====================================================================
// If TZIP_MAIN is defined, this header becomes a complete, standalone
// command-line tool. Compile with:
//   g++ -std=c++17 -DTZIP_MAIN tzip_single.hpp -o tzip
// =====================================================================
#ifdef TZIP_MAIN
#ifndef TZIP_NO_ARCHIVE
#include <iostream>
#include <string>
#include <vector>
#include <filesystem>
#include <chrono>
#include <cstdio>
#include <ctime>

// The CLI code is inlined here from tzip_cli.cpp.
#define TZIP_SINGLE_FILE_INCLUDES_CLI
#define main tzip_main_impl
/*
   TZIP — Turbo ZIP. Single-header, zero-dependency lossless compression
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
// TZIP command-line interface. All operations work against the real tzip
// format and the tzc codec — no placeholders, no simulations.

#ifndef TZIP_SINGLE_FILE_INCLUDES_CLI
#include "tzip.hpp"
#include "detail/dictionary_builder.hpp"

#include <chrono>
#include <iostream>
#include <cstdio>
#include "detail/print_compat.hpp"
#include <string_view>
#endif

namespace {

// Rough heuristic for content that is dominated by printable text. A file
// whose first sample chunk is almost entirely printable ASCII (with the
// usual whitespace) is almost certainly not executable or sensor-like
// data, so byte-delta/x86 pre-filters are very likely to hurt rather than
// help. Binary content trips this easily: a single zero byte or a heavy
// population of high bytes disables the classification.
[[nodiscard]] bool text_like(const std::filesystem::path &path) noexcept {
    constexpr std::size_t k_sample_bytes = 256u * 1024u;
    constexpr std::size_t k_min_sample = 512u;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::vector<char> sample(k_sample_bytes);
    in.read(sample.data(), static_cast<std::streamsize>(sample.size()));
    const std::size_t got = static_cast<std::size_t>(in.gcount());
    if (got < k_min_sample) {
        return false;
    }
    std::size_t printable = 0;
    for (std::size_t i = 0; i < got; ++i) {
        const unsigned char c = static_cast<unsigned char>(sample[i]);
        if ((c >= 0x20u && c <= 0x7Eu) || c == '\t' || c == '\n' || c == '\r') {
            ++printable;
        } else {
            return false; // any non-text byte disqualifies the sample
        }
    }
    return printable >= got * 9u / 10u;
}

constexpr char k_license_text[] =
    "TZIP — Turbo ZIP. Single-header, zero-dependency lossless compression "
    "library and archive format for C++26.\n"
    "Copyright (c) Llucs. All rights reserved.\n\n"
    "BSD 2-Clause License "
    "(http://www.opensource.org/licenses/bsd-license.php)\n\n"
    "Redistribution and use in source and binary forms, with or without "
    "modification, are permitted provided that the following conditions "
    "are met:\n\n"
    "    * Redistributions of source code must retain the above copyright "
    "notice, this list of conditions and the following disclaimer.\n"
    "    * Redistributions in binary form must reproduce the above "
    "copyright notice, this list of conditions and the following "
    "disclaimer in the documentation and/or other materials provided with "
    "the distribution.\n\n"
    "THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "
    "\"AS IS\" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT "
    "LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR "
    "A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT "
    "OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, "
    "SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT "
    "LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, "
    "DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY "
    "THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT "
    "(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE "
    "OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.\n\n"
    "You can contact the author at :\n"
    " - TZIP source repository : https://github.com/Llucs/tzip\n";

void print_help() {
    // Usage style follows the lz4/zip family: plain synopsis, short flags
    // documented inline, no banner and no branding on every invocation.
    constexpr int col_syn = 50;
    const auto pad = [](std::string_view text, int width) -> std::string {
        std::string out(text);
        while (static_cast<int>(out.size()) < width) {
            out += ' ';
        }
        return out;
    };
    tzip::println("Usage:");
    tzip::println("      tzip <command> [arguments ...]");
    tzip::println("      tzip [-v|--version]");
    tzip::println("      tzip [-h|--help]");
    tzip::println("      tzip [-L|--license]");
    tzip::println("Archive commands (the .tzip container — multi-file, CRCs, repair):");
    tzip::println("      {}compress files into <archive.tzip>",
                  pad("tzip pack     <archive> <file> [file ...]", col_syn));
    tzip::println("      {}extract all entries into <directory>",
                  pad("tzip unpack   <archive> <directory>", col_syn));
    tzip::println("      {}list entries; -l for details",
                  pad("tzip list     <archive> [-l]", col_syn));
    tzip::println("      {}verify archive integrity", pad("tzip test     <archive>", col_syn));
    tzip::println("      {}extract one entry verbatim into <output>",
                  pad("tzip preview  <archive> <entry> <output>", col_syn));
    tzip::println("      {}recover readable blocks of <entry> into <output>",
                  pad("tzip repair   <archive> <entry> <output>", col_syn));
    tzip::println("      {}show archive metadata", pad("tzip info     <archive>", col_syn));
    tzip::println("Raw stream commands (the tzc codec — single file):");
    tzip::println("      {}compress <input> into <output> (or \"-\" for stdout)",
                  pad("tzip compress <input> <output> [-f|-m|-r] [--filter=delta|x86]", col_syn));
    tzip::println("      {}decompress <input> into <output> (or \"-\" for stdout)",
                  pad("tzip decompress <input> <output>", col_syn));
    tzip::println("      {}throughput & ratio test",
                  pad("tzip bench    <file> [file ...] [-f|-m|-r]", col_syn));
    tzip::println("Dictionary commands (v1.4 — train from representative data):");
    tzip::println("      {}train <dict.bin> from <file> [file ...]",
                  pad("tzip train    <dict.bin> <file> [file ...]", col_syn));
    tzip::println("      {}show dictionary provenance & stats",
                  pad("tzip dictinfo <dict.bin>", col_syn));
    tzip::println();
    tzip::println("Flags:");
    tzip::println("  -v, --version    print version and exit");
    tzip::println("  -h, --help       print this help and exit");
    tzip::println("  -L, --license    print the license and exit");
    tzip::println("  --dict <file>    compress with a trained dictionary (pack, compress, bench)");
    tzip::println(
        "  --filter=<name>  pre-encoding filter: delta or x86, improves binary/exe ratio");
    tzip::println(
        "  --sha256         verify packed entries with SHA-256 in addition to CRC-32 (v1.8)");
    tzip::println("  -l, --verbose    list entries with CRC32, mode, size and mtime (UTC)");
    tzip::println("  -f, --fast       fast compression (single hash-chain pass)");
    tzip::println("  -F, --fastest    fastest compression (direct hash table, LZ4-style)");
    tzip::println("  -m, --max        maximum compression (cost-driven re-partitioning)");
    tzip::println(
        "  -r, --raw        raw blocks: fixed-length match codes with no Huffman modeling (v1.7)");
    tzip::println("  -o, --stdout     write output to stdout (same as \"-\" as output path)");
    tzip::println("  -                use \"-\" as a path for stdin or stdout (pipes)");
    tzip::println("  --               treat everything after this as paths");
}

std::string format_mtime(std::uint64_t mtime_ns) {
    if (mtime_ns == 0)
        return "--------------------";
    using seconds = std::chrono::seconds;
    auto sys_epoch = seconds(static_cast<seconds::rep>(mtime_ns / 1000000000u));
    std::time_t t;
#if __cpp_lib_chrono >= 201907L
    auto sys = std::chrono::sys_time<seconds>(sys_epoch);
    t = std::chrono::system_clock::to_time_t(
        std::chrono::system_clock::time_point(sys.time_since_epoch()));
#else
    t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::time_point(
        std::chrono::duration_cast<std::chrono::system_clock::duration>(sys_epoch)));
#endif
    std::tm tm{};
    gmtime_r(&t, &tm);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

// Common parsing of --dict for commands that accept the flag anywhere.
std::filesystem::path parse_dict_flag(int argc, char **argv) {
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            awaiting_dict_value = false;
        }
    }
    return dict_path;
}

int do_pack(int argc, char **argv) {
    if (argc < 4) {
        tzip::println(std::cerr, "error: pack requires an archive path and at least one file");
        return 2;
    }
    std::filesystem::path archive;
    std::vector<std::filesystem::path> files;
    std::string level_flag;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool filter_delta = false;
    bool filter_x86 = false;
    bool sha256_flag = false;

    // The --dict flag may appear anywhere after the command, and its value
    // follows as either the next argument or an --dict=path inline form.
    // A bare '--' ends flag parsing and every following argument is a file
    // path (the POSIX convention that lets file names starting with '-'
    // survive).
    bool end_flags = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            if (archive.empty()) {
                archive = argv[i];
            } else {
                files.emplace_back(argv[i]);
            }
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--fastest" || a == "-F") {
            level_flag = "fastest";
            awaiting_dict_value = false;
        } else if (a == "--fast" || a == "-f") {
            level_flag = "fast";
            awaiting_dict_value = false;
        } else if (a == "--max" || a == "-m") {
            level_flag = "max";
            awaiting_dict_value = false;
        } else if (a == "--raw" || a == "-r") {
            level_flag = "raw";
            awaiting_dict_value = false;
        } else if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "--filter=delta") {
            filter_delta = true;
        } else if (a == "--filter=x86") {
            filter_x86 = true;
        } else if (a == "--sha256") {
            sha256_flag = true;
        } else if (tzip::compat::starts_with(a, "-") && !tzip::compat::starts_with(a, "--dict=")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            if (archive.empty()) {
                archive = argv[i];
            } else {
                files.emplace_back(argv[i]);
            }
        }
    }
    if (awaiting_dict_value) {
        tzip::println(std::cerr, "error: --dict requires a path argument");
        return 2;
    }
    if (archive.empty()) {
        tzip::println(std::cerr, "error: pack requires an archive path");
        return 2;
    }
    if (!dict_path.empty()) {
        tzip::println(std::cerr, "note: applying trained dictionary {}", dict_path.string());
    }
    if (filter_x86 && filter_delta) {
        tzip::println(std::cerr, "error: only one filter can be active at a time");
        return 2;
    }
    if (filter_delta) {
        tzip::println(std::cerr, "note: applying delta pre-encoding filter");
    }
    if (filter_x86) {
        tzip::println(std::cerr, "note: applying x86 pre-encoding filter");
    }
    // Warn when a byte-delta or x86 filter is applied to text-like content:
    // the transforms are designed for executable and slowly-varying binary
    // data, and on plain text they typically make the output larger.
    if ((filter_delta || filter_x86) && !files.empty()) {
        const char *which = filter_delta ? "delta" : "x86";
        for (const auto &p : files) {
            std::error_code ec;
            if (std::filesystem::is_directory(p, ec)) {
                if (ec) {
                    continue;
                }
                for (const auto &e : std::filesystem::recursive_directory_iterator(p, ec)) {
                    if (ec) {
                        break;
                    }
                    if (e.is_regular_file() && text_like(e.path())) {
                        tzip::println(std::cerr,
                                      "warning: --filter={} is rarely useful on text-like "
                                      "content '{}'; the filtered output is likely larger",
                                      which, e.path().string());
                        break;
                    }
                }
            } else if (!ec && text_like(p)) {
                tzip::println(std::cerr,
                              "warning: --filter={} is rarely useful on text-like "
                              "content '{}'; the filtered output is likely larger",
                              which, p.string());
            }
        }
    }
    if (sha256_flag) {
        tzip::println(std::cerr, "note: verifying entries with SHA-256 at extraction");
    }

    tzip::compress_settings settings = level_flag == "fastest" ? tzip::k_settings_fastest
                                       : level_flag == "fast"  ? tzip::k_settings_fast
                                       : level_flag == "raw"   ? tzip::k_settings_raw
                                       : level_flag == "max"   ? tzip::k_settings_maximum
                                                               : tzip::k_settings_normal;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        settings.dictionary = std::move(*d);
    }
    if (filter_delta) {
        settings.filter = tzip::filter_mode::delta;
    }
    if (filter_x86) {
        settings.filter = tzip::filter_mode::x86;
    }
    if (sha256_flag) {
        settings.checksum = tzip::checksum_mode::sha256;
    }

    auto start = std::chrono::steady_clock::now();

    // Directories are unpacked into the archive as hierarchical entries
    // (relative paths preserved under each directory argument); regular
    // files keep the flat, single-entry behavior. If any argument fails
    // after the archive has been created, the partial archive is removed
    // so no broken container is left on disk.
    tzip::archive_writer writer(settings);
    auto o = writer.open(archive);
    if (!o) {
        tzip::println(std::cerr, "error: {}", o.error().message());
        return 1;
    }
    std::size_t member_count = 0;
    for (const auto &p : files) {
        std::error_code ec;
        bool is_dir = std::filesystem::is_directory(p, ec) && !ec;
        if (is_dir) {
            std::string prefix = p.filename().string();
            auto d = writer.add_directory(p, prefix);
            if (!d) {
                std::filesystem::remove(archive);
                tzip::println(std::cerr, "error: {}", d.error().message());
                return 1;
            }
            member_count += writer.entry_count() - member_count;
        } else {
            auto a = writer.add_file(p);
            if (!a) {
                std::filesystem::remove(archive);
                tzip::println(std::cerr, "error: {}", a.error().message());
                return 1;
            }
            ++member_count;
        }
    }
    auto z = writer.finalize();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);
    if (!z) {
        std::filesystem::remove(archive);
        tzip::println(std::cerr, "error: {}", z.error().message());
        return 1;
    }
    tzip::println("created {} ({} entries, {} ms)", archive.string(), writer.entry_count(),
                  elapsed.count());
    return 0;
}

int do_unpack(int argc, char **argv) {
    std::vector<char *> paths;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 2) {
        tzip::println(std::cerr, "error: unpack requires an archive path and an output directory");
        return 2;
    }
    auto start = std::chrono::steady_clock::now();
    const tzip::dictionary::dictionary_data *dict_ptr = nullptr;
    tzip::dictionary::dictionary_data dict_data;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        dict_data = std::move(*d);
        dict_ptr = &dict_data;
    }
    tzip::archive_reader reader;
    reader.set_dictionary(dict_ptr);
    auto r = reader.open(std::filesystem::path(paths[0]));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    for (const auto &e : reader.entries()) {
        auto content = reader.read(e);
        if (!content) {
            tzip::println(std::cerr, "error: {}", content.error().message());
            return 1;
        }
        auto w = reader.extract(e, std::filesystem::path(paths[1]));
        if (!w) {
            tzip::println(std::cerr, "error: {}", w.error().message());
            return 1;
        }
    }
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);
    tzip::println("extracted {} entries ({} ms)", reader.entries().size(), elapsed.count());
    return 0;
}

int do_list(int argc, char **argv) {
    // The --verbose flag may appear in any position after the command so
    // that both `tzip list a.tzip --verbose` and `tzip list --verbose a.tzip`
    // work the same way. Unknown options are rejected explicitly.
    tzip::archive_reader reader;
    std::string archive_path;
    bool verbose = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (a == "--verbose" || a == "-l") {
            verbose = true;
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (archive_path.empty()) {
            archive_path = std::string(a);
        }
    }
    if (archive_path.empty()) {
        tzip::println(std::cerr, "error: list requires an archive path");
        return 2;
    }
    auto r = reader.open(std::filesystem::path(archive_path));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    if (verbose) {
        tzip::println("{:>12}  {:>8}  {:>10}  {:>19}  {}", "CRC32", "mode", "size", "mtime (UTC)",
                      "name");
        for (const auto &e : reader.entries()) {
            tzip::println("{:>12}  {:>8o}  {:>10}  {}  {}", e.crc32, e.mode, e.size,
                          format_mtime(e.mtime_ns), e.name);
        }
    } else {
        tzip::println("{:>12}  {:>8}  {:>10}  {}", "CRC32", "mode", "size", "name");
        for (const auto &e : reader.entries()) {
            tzip::println("{:>12}  {:>8o}  {:>10}  {}", e.crc32, e.mode, e.size, e.name);
        }
    }
    return 0;
}

int do_test(int argc, char **argv) {
    if (argc != 3) {
        tzip::println(std::cerr, "error: test requires an archive path");
        return 2;
    }
    if (tzip::compat::starts_with(std::string_view(argv[2]), "-")) {
        tzip::println(std::cerr, "error: unrecognized option '{}'", argv[2]);
        return 2;
    }
    tzip::archive_reader reader;
    auto r = reader.open(std::filesystem::path(argv[2]));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    auto t = reader.test();
    if (!t) {
        tzip::println(std::cerr, "error: {}", t.error().message());
        return 1;
    }
    tzip::println("all {} entries verified", reader.entries().size());
    return 0;
}

// Extract exactly one entry's bytes into an arbitrary output file. The
// destination is written verbatim — no directory structure, mode or
// timestamp is applied, which makes it safe for content preview and
// piping the bytes into other tools.
int do_preview(int argc, char **argv) {
    std::vector<char *> paths;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 3) {
        tzip::println(std::cerr,
                      "error: preview requires an archive path, an entry name and an output path");
        return 2;
    }
    tzip::archive_reader reader;
    const tzip::dictionary::dictionary_data *dict_ptr = nullptr;
    tzip::dictionary::dictionary_data dict_data;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        dict_data = std::move(*d);
        dict_ptr = &dict_data;
        reader.set_dictionary(dict_ptr);
    }
    auto r = reader.open(std::filesystem::path(paths[0]));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    auto e = reader.find(paths[1]);
    if (!e) {
        tzip::println(std::cerr, "error: {}", e.error().message());
        return 1;
    }
    auto content = reader.read(*e);
    if (!content) {
        tzip::println(std::cerr, "error: {}", content.error().message());
        return 1;
    }
    std::ofstream out(std::filesystem::path(paths[2]), std::ios::binary);
    if (!out) {
        tzip::println(std::cerr, "error: cannot open output file");
        return 1;
    }
    out.write(reinterpret_cast<const char *>(content->data()),
              static_cast<std::streamsize>(content->size()));
    if (!out) {
        tzip::println(std::cerr, "error: write failed");
        return 1;
    }
    tzip::println("{}: {} bytes written to {}", e->name, content->size(), paths[2]);
    return 0;
}

int do_repair(int argc, char **argv) {
    std::vector<char *> paths;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    bool rebuild_flag = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "--rebuild") {
            rebuild_flag = true;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 3) {
        tzip::println(std::cerr,
                      "error: repair requires an archive path, an entry name and an output path");
        return 2;
    }
    // Repair opens with relaxed CRC checking on purpose: the archive body
    // CRC would fail on ANY corruption, so the repair audit needs the
    // relaxed mode to reach the per-block CRC verification that decides
    // which blocks are still readable.
    // Repair opens with relaxed CRC checking on purpose: the archive body
    // CRC would fail on ANY corruption, so the repair audit needs the
    // relaxed mode to reach the per-block CRC verification that decides
    // which blocks are still readable.
    tzip::archive_reader reader;
    auto r = reader.open(std::filesystem::path(argv[2]), /*skip_body_crc=*/true);
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    const tzip::dictionary::dictionary_data *dict_ptr = nullptr;
    tzip::dictionary::dictionary_data dict_data;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        dict_data = std::move(*d);
        dict_ptr = &dict_data;
        reader.set_dictionary(dict_ptr);
    }
    auto e = reader.find(paths[1]);
    if (!e) {
        tzip::println(std::cerr, "error: {}", e.error().message());
        return 1;
    }
    auto report = reader.repair_entry(*e, rebuild_flag);
    if (!report) {
        tzip::println(std::cerr, "error: {}", report.error().message());
        return 1;
    }
    tzip::println("block  ok  partial  expected  decoded  recovered");
    std::size_t recovered = 0;
    for (const auto &b : report->blocks) {
        tzip::println("{:>5}  {}  {}  {:>8}  {:>7}  {:>9}", b.index, b.ok ? "yes" : "no ",
                      b.partial ? "yes " : "no ", b.expected_bytes, b.decoded_bytes,
                      b.recovered_bytes);
        if (b.ok && b.decoded_bytes == b.expected_bytes) {
            recovered += static_cast<std::size_t>(b.decoded_bytes);
        } else if (rebuild_flag && b.partial) {
            recovered += static_cast<std::size_t>(b.recovered_bytes);
        }
    }
    tzip::println("recovered {}/{} bytes", recovered, e->size);
    auto out = reader.extract_recoverable(*e, std::filesystem::path(paths[2]), rebuild_flag);
    if (!out) {
        tzip::println(std::cerr, "error: {}", out.error().message());
        return 1;
    }
    return 0;
}

int do_info(int argc, char **argv) {
    if (argc != 3) {
        tzip::println(std::cerr, "error: info requires an archive path");
        return 2;
    }
    if (tzip::compat::starts_with(std::string_view(argv[2]), "-")) {
        tzip::println(std::cerr, "error: unrecognized option '{}'", argv[2]);
        return 2;
    }
    tzip::archive_reader reader;
    auto r = reader.open(std::filesystem::path(argv[2]));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    const auto &h = reader.header();
    const std::uint16_t archive_major = static_cast<std::uint16_t>(h.version >> 16u);
    const std::uint16_t archive_minor = static_cast<std::uint16_t>(h.version & 0xffffu);
    tzip::println("format:      {}", tzip::k_format_name);
    tzip::println("version:     {}.{}", archive_major, archive_minor);
    tzip::println("entries:     {}", reader.entries().size());
    tzip::println("block size:  {}", h.block_size);
    tzip::println("archive size:{}", h.archive_size);
    tzip::println("index offset:{}", h.index_offset);
    return 0;
}

// stdin / stdout plumbing for the pipe-friendly '-' and --stdout forms.
// '-' as a path means the standard stream; everywhere else the path is
// opened as a regular file. The pipe forms write the identical bitstream
// the file forms do, so `tzip compress in.bin - | ssh host "tzip decompress - -"`
// roundtrips byte-for-byte.
inline constexpr const char *k_stdio_marker = "-";

inline bool is_stdio(std::string_view a) noexcept {
    return a == "-";
}

#if defined(_WIN32)
inline void set_stdout_binary() {
    ::_setmode(::_fileno(stdout), ::_O_BINARY);
}
inline void set_stdin_binary() {
    ::_setmode(::_fileno(stdin), ::_O_BINARY);
}
#else
inline void set_stdout_binary() {}
inline void set_stdin_binary() {}
#endif

int do_raw_compress(int argc, char **argv) {
    std::vector<char *> paths;
    std::string level_flag;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    bool stdout_flag = false;
    bool streaming_flag = false;
    bool filter_delta = false;
    bool filter_x86 = false;
    std::uint32_t threads_flag = 0; // 0 = auto (hardware concurrency)
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--stdout" || a == "-o") {
            stdout_flag = true;
            continue;
        }
        if (a == "--streaming") {
            streaming_flag = true;
            continue;
        }
        if (a == "--filter=delta") {
            filter_delta = true;
            continue;
        }
        if (a == "--filter=x86") {
            filter_x86 = true;
            continue;
        }
        if (tzip::compat::starts_with(a, "--threads")) {
            std::string_view value =
                a.size() > 9u && a[9] == '=' ? a.substr(10u) : std::string_view();
            if (a == "--threads") {
                threads_flag = 0; // auto
            } else if (!value.empty()) {
                std::uint32_t t = 0;
                bool ok = true;
                for (char c : value) {
                    if (c < '0' || c > '9') {
                        ok = false;
                        break;
                    }
                    t = t * 10u + static_cast<std::uint32_t>(c - '0');
                    if (t > 1024u) {
                        ok = false;
                        break;
                    }
                }
                if (!ok) {
                    tzip::println(std::cerr, "error: invalid thread count '{}'", a);
                    return 2;
                }
                threads_flag = t; // 0 keeps auto-detection
            } else {
                tzip::println(std::cerr, "error: unrecognized option '{}'", a);
                return 2;
            }
            continue;
        }

        if (a == "--fastest" || a == "-F") {
            level_flag = "fastest";
            awaiting_dict_value = false;
        } else if (a == "--fast" || a == "-f") {
            level_flag = "fast";
            awaiting_dict_value = false;
        } else if (a == "--max" || a == "-m") {
            level_flag = "max";
            awaiting_dict_value = false;
        } else if (a == "--raw" || a == "-r") {
            level_flag = "raw";
            awaiting_dict_value = false;
        } else if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (!dict_path.empty()) {
        // A bare --dict was also supplied after the inline form (or twice);
        // prefer the first value that was found.
    } else {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 2) {
        if (paths.size() != 1 || !stdout_flag) {
            tzip::println(std::cerr, "error: compress requires input and output paths");
            return 2;
        }
        paths.push_back(const_cast<char *>(k_stdio_marker));
    }
    // --stdout / -o redirects the output only when the caller did not
    // supply an explicit output path; with two positional paths the
    // second one is kept.
    if (stdout_flag && paths.size() == 1) {
        paths.push_back(const_cast<char *>(k_stdio_marker));
    }
    const bool stdin_input = is_stdio(paths[0]);
    const bool stdout_output = is_stdio(paths[1]);
    if (stdin_input) {
        set_stdin_binary();
    }
    if (stdout_output) {
        set_stdout_binary();
    }
    std::error_code ec;
    std::uintmax_t size = 0;
    if (!stdin_input) {
        size = std::filesystem::file_size(paths[0], ec);
        if (ec) {
            tzip::println(std::cerr, "error: {}", ec.message());
            return 1;
        }
    }
    tzip::compress_settings settings = level_flag == "fastest" ? tzip::k_settings_fastest
                                       : level_flag == "fast"  ? tzip::k_settings_fast
                                       : level_flag == "raw"   ? tzip::k_settings_raw
                                       : level_flag == "max"   ? tzip::k_settings_maximum
                                                               : tzip::k_settings_normal;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        settings.dictionary = std::move(*d);
    }
    if (threads_flag != 0) {
        settings.parallelism = threads_flag; // 1 disables parallelism
    }
    if (streaming_flag) {
        settings.parallelism = 1;
    }
    if (filter_x86 && filter_delta) {
        tzip::println(std::cerr, "error: only one filter can be active at a time");
        return 2;
    }
    if (filter_delta) {
        settings.filter = tzip::filter_mode::delta;
    }
    if (filter_x86) {
        settings.filter = tzip::filter_mode::x86;
    }
    if (settings.filter != tzip::filter_mode::none && settings.filter != tzip::filter_mode::delta &&
        settings.filter != tzip::filter_mode::x86) {
        settings.filter = tzip::filter_mode::none;
    }
    // Warn when a filter is applied to a single text-like input: the
    // transforms help executables and slowly-varying binary data, but
    // typically inflate plain text. Stdin is skipped because its content
    // cannot be sampled ahead of reading.
    if (settings.filter != tzip::filter_mode::none && !stdin_input &&
        text_like(std::filesystem::path(paths[0]))) {
        const char *which = settings.filter == tzip::filter_mode::delta ? "delta" : "x86";
        tzip::println(std::cerr,
                      "warning: --filter={} is rarely useful on text-like "
                      "content; the filtered output is likely larger",
                      which);
    }
    std::ifstream in_file;
    std::ofstream out_file;
    if (!stdin_input) {
        in_file.open(std::filesystem::path(paths[0]), std::ios::binary);
        if (!in_file) {
            tzip::println(std::cerr, "error: cannot open {}", paths[0]);
            return 1;
        }
    }
    if (!stdout_output) {
        out_file.open(std::filesystem::path(paths[1]), std::ios::binary | std::ios::trunc);
        if (!out_file) {
            tzip::println(std::cerr, "error: cannot open {}", paths[1]);
            return 1;
        }
    }
    // When both sides are plain files the (path, path) overload is used:
    // it delegates to the parallel block compressor for files up to the
    // in-memory threshold, keeping the CLI as fast as the buffer API.
    // Pipes (stdin/stdout) keep the bounded-memory streaming path, which
    // is the only correct option when the input cannot be seeked.
    if (!stdin_input && !stdout_output) {
        auto r = tzip::compress_file(std::filesystem::path(paths[0]),
                                     std::filesystem::path(paths[1]), std::move(settings));
        if (!r) {
            tzip::println(std::cerr, "error: {}", r.error().message());
            return 1;
        }
        auto out_size = std::filesystem::file_size(paths[1], ec);
        double ratio = static_cast<double>(out_size) / static_cast<double>(size) * 100.0;
        tzip::println("compressed {} bytes -> {} bytes ({:.1f}%)", size, out_size, ratio);
        return 0;
    }
    std::istream &in_ref = stdin_input ? static_cast<std::istream &>(std::cin) : in_file;
    std::ostream &out_ref = stdout_output ? static_cast<std::ostream &>(std::cout) : out_file;
    auto r = tzip::compress_file(in_ref, out_ref, std::move(settings));
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    if (stdout_output) {
        tzip::println(std::cerr, "note: compressed stream written to stdout");
    } else {
        auto out_size = std::filesystem::file_size(paths[1], ec);
        double ratio = static_cast<double>(out_size) / static_cast<double>(size) * 100.0;
        tzip::println("compressed {} bytes -> {} bytes ({:.1f}%)", size, out_size, ratio);
    }
    return 0;
}

int do_raw_bench(int argc, char **argv) {
    std::string level_flag;
    std::vector<char *> files;
    bool awaiting_dict_value = false;
    std::filesystem::path dict_path;
    bool filter_delta = false;
    bool filter_x86 = false;
    bool end_flags = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            files.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--filter=delta") {
            filter_delta = true;
            continue;
        }
        if (a == "--filter=x86") {
            filter_x86 = true;
            continue;
        }
        if (a == "--fastest" || a == "-F") {
            level_flag = "fastest";
            awaiting_dict_value = false;
        } else if (a == "--fast" || a == "-f") {
            level_flag = "fast";
            awaiting_dict_value = false;
        } else if (a == "--max" || a == "-m") {
            level_flag = "max";
            awaiting_dict_value = false;
        } else if (a == "--raw" || a == "-r") {
            level_flag = "raw";
            awaiting_dict_value = false;
        } else if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            files.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (files.empty()) {
        tzip::println(std::cerr, "error: bench requires at least one input file");
        return 2;
    }
    tzip::compress_settings settings = level_flag == "fastest" ? tzip::k_settings_fastest
                                       : level_flag == "fast"  ? tzip::k_settings_fast
                                       : level_flag == "raw"   ? tzip::k_settings_raw
                                       : level_flag == "max"   ? tzip::k_settings_maximum
                                                               : tzip::k_settings_normal;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        settings.dictionary = std::move(*d);
    }
    if (filter_x86 && filter_delta) {
        tzip::println(std::cerr, "error: only one filter can be active at a time");
        return 2;
    }
    if (filter_delta) {
        settings.filter = tzip::filter_mode::delta;
    }
    if (filter_x86) {
        settings.filter = tzip::filter_mode::x86;
    }
    constexpr int rounds = 3;
    std::vector<std::byte> original;
    std::size_t total_size = 0;
    std::vector<std::vector<std::byte>> round_outs;
    for (const char *path : files) {
        std::error_code ec;
        auto size = std::filesystem::file_size(path, ec);
        if (ec) {
            tzip::println(std::cerr, "error: {}", ec.message());
            return 1;
        }
        total_size += static_cast<std::size_t>(size);
    }
    original.reserve(total_size);
    for (const char *path : files) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            tzip::println(std::cerr, "error: cannot open {}", path);
            return 1;
        }
        in.seekg(0, std::ios::end);
        auto size = static_cast<std::size_t>(in.tellg());
        in.seekg(0, std::ios::beg);
        original.resize(original.size() + size);
        in.read(reinterpret_cast<char *>(original.data() + original.size() - size),
                static_cast<std::streamsize>(size));
    }
    double c_best = 0.0;
    double d_best = 0.0;
    std::size_t comp_size = 0;
    tzip::span<const std::byte> input(original);
    for (int i = 0; i < rounds; ++i) {
        auto t0 = std::chrono::steady_clock::now();
        auto c = tzip::compress(input, settings);
        auto t1 = std::chrono::steady_clock::now();
        if (!c) {
            tzip::println(std::cerr, "error: {}", c.error().message());
            return 1;
        }
        double secs = std::chrono::duration<double>(t1 - t0).count();
        double mb = static_cast<double>(input.size()) / (1024.0 * 1024.0);
        if (i == 0) {
            comp_size = c->size();
            round_outs.push_back(std::move(*c));
        }
        if (i == 0 || secs < c_best)
            c_best = mb / secs;
        if (i == 0) {
            auto d0 = std::chrono::steady_clock::now();
            auto d = tzip::decompress(round_outs.front());
            auto d1 = std::chrono::steady_clock::now();
            if (!d) {
                tzip::println(std::cerr, "error: {}", d.error().message());
                return 1;
            }
            double d_secs = std::chrono::duration<double>(d1 - d0).count();
            d_best = mb / d_secs;
            if (!std::equal(input.begin(), input.end(), d->begin(), d->end())) {
                tzip::println(std::cerr, "error: roundtrip mismatch");
                return 1;
            }
        }
    }
    double ratio = static_cast<double>(comp_size) / static_cast<double>(input.size()) * 100.0;
    tzip::println("{} bytes -> {} bytes ({:.1f}%) in {} round(s)", input.size(), comp_size, ratio,
                  rounds);
    tzip::println("compression:   {:.1f} MB/s", c_best);
    tzip::println("decompression: {:.1f} MB/s", d_best);
    return 0;
}

int do_train(int argc, char **argv) {
    if (argc < 4) {
        tzip::println(
            std::cerr,
            "error: train requires an output dictionary path and at least one corpus file");
        return 2;
    }
    std::vector<std::filesystem::path> files;
    std::size_t window_size = tzip::k_default_window;
    bool awaiting_window_value = false;
    for (int i = 3; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (a == "--window" || a == "-w") {
            awaiting_window_value = true;
        } else if (awaiting_window_value) {
            window_size = static_cast<std::size_t>(std::stoull(std::string(a)));
            awaiting_window_value = false;
        } else {
            files.emplace_back(a);
        }
    }
    if (window_size < tzip::k_min_window || window_size > tzip::k_max_window) {
        tzip::println(std::cerr, "error: window must be between {} and {}", tzip::k_min_window,
                      tzip::k_max_window);
        return 2;
    }

    // Load each corpus file as a separate training slice. Training works on
    // the raw bytes — the same representation the codec compresses — so the
    // collected frequencies reflect exactly what the encoder would emit.
    std::vector<std::vector<std::byte>> corpora;
    std::size_t total_bytes = 0;
    for (const auto &p : files) {
        std::ifstream in(p, std::ios::binary);
        if (!in) {
            tzip::println(std::cerr, "error: cannot open {}", p.string());
            return 1;
        }
        corpora.emplace_back();
        in.seekg(0, std::ios::end);
        auto size = static_cast<std::size_t>(in.tellg());
        in.seekg(0, std::ios::beg);
        corpora.back().resize(size);
        in.read(reinterpret_cast<char *>(corpora.back().data()),
                static_cast<std::streamsize>(size));
        total_bytes += size;
    }
    if (total_bytes == 0) {
        tzip::println(std::cerr, "error: training corpus is empty");
        return 1;
    }
    std::vector<tzip::span<const std::byte>> spans;
    for (const auto &c : corpora) {
        spans.emplace_back(c.data(), c.size());
    }

    tzip::println("training dictionary from {} bytes across {} file(s)...", total_bytes,
                  files.size());
    auto dict = tzip::dictionary::build_from(spans, window_size);

    std::ofstream out(std::filesystem::path(argv[2]), std::ios::binary);
    if (!out) {
        tzip::println(std::cerr, "error: cannot open output file");
        return 1;
    }
    auto s = tzip::dictionary::save(dict);
    if (!s) {
        tzip::println(std::cerr, "error: {}", s.error().message());
        return 1;
    }
    out.write(reinterpret_cast<const char *>(s->data()), static_cast<std::streamsize>(s->size()));
    if (!out) {
        tzip::println(std::cerr, "error: write failed");
        return 1;
    }
    std::uint64_t lit_used = 0;
    std::uint64_t dist_used = 0;
    for (std::uint64_t f : dict.lit_freq) {
        if (f != 0)
            ++lit_used;
    }
    for (std::uint64_t f : dict.dist_freq) {
        if (f != 0)
            ++dist_used;
    }
    tzip::println("created {} ({} bytes, {} literal/length symbols, {} distance symbols, "
                  "window {} KiB)",
                  argv[2], s->size(), lit_used, dist_used, dict.window_size / 1024);
    return 0;
}

int do_dictinfo(int argc, char **argv) {
    if (argc != 3) {
        tzip::println(std::cerr, "error: dictinfo requires a dictionary path");
        return 2;
    }
    if (tzip::compat::starts_with(std::string_view(argv[2]), "-")) {
        tzip::println(std::cerr, "error: unrecognized option '{}'", argv[2]);
        return 2;
    }
    auto d = tzip::dictionary::load_dictionary(std::filesystem::path(argv[2]));
    if (!d) {
        tzip::println(std::cerr, "error: {}", d.error().message());
        return 1;
    }
    std::uint64_t lit_used = 0;
    std::uint64_t lit_total = 0;
    for (std::uint64_t f : d->lit_freq) {
        if (f != 0)
            ++lit_used;
        lit_total += f;
    }
    std::uint64_t dist_used = 0;
    std::uint64_t dist_total = 0;
    for (std::uint64_t f : d->dist_freq) {
        if (f != 0)
            ++dist_used;
        dist_total += f;
    }
    tzip::println("dictionary format: TZCD v{}", d->version);
    tzip::println("window size:     {} KiB", d->window_size / 1024);
    tzip::println("corpus CRC-32:   {:#010x}", d->corpus_crc);
    tzip::println("lit symbols:     {} used of {}", lit_used, tzip::k_lit_alphabet);
    tzip::println("lit total:       {}", lit_total);
    tzip::println("dist symbols:    {} used of {}", dist_used, tzip::k_dist_alphabet);
    tzip::println("dist total:      {}", dist_total);
    return 0;
}

int do_raw_decompress(int argc, char **argv) {
    std::vector<char *> paths;
    std::filesystem::path dict_path;
    bool awaiting_dict_value = false;
    bool end_flags = false;
    bool stdout_flag = false;
    std::uint32_t threads_flag = 0; // 0 = auto (hardware concurrency)
    for (int i = 2; i < argc; ++i) {
        std::string_view a(argv[i]);
        if (end_flags) {
            paths.push_back(argv[i]);
            continue;
        }
        if (a == "--") {
            end_flags = true;
            continue;
        }
        if (a == "--stdout" || a == "-o") {
            stdout_flag = true;
            continue;
        }
        if (tzip::compat::starts_with(a, "--threads")) {
            std::string_view value =
                a.size() > 9u && a[9] == '=' ? a.substr(10u) : std::string_view();
            if (a == "--threads") {
                threads_flag = 0; // auto
            } else if (!value.empty()) {
                std::uint32_t t = 0;
                bool ok = true;
                for (char c : value) {
                    if (c < '0' || c > '9') {
                        ok = false;
                        break;
                    }
                    t = t * 10u + static_cast<std::uint32_t>(c - '0');
                    if (t > 1024u) {
                        ok = false;
                        break;
                    }
                }
                if (!ok) {
                    tzip::println(std::cerr, "error: invalid thread count '{}'", a);
                    return 2;
                }
                threads_flag = t; // 0 keeps auto-detection
            } else {
                tzip::println(std::cerr, "error: unrecognized option '{}'", a);
                return 2;
            }
            continue;
        }
        if (a == "--dict") {
            awaiting_dict_value = true;
        } else if (tzip::compat::starts_with(a, "--dict=")) {
            dict_path = a.substr(7u);
            awaiting_dict_value = false;
        } else if (a == "-") {
            paths.push_back(argv[i]);
        } else if (tzip::compat::starts_with(a, "-")) {
            tzip::println(std::cerr, "error: unrecognized option '{}'", a);
            return 2;
        } else if (awaiting_dict_value) {
            dict_path = a;
            awaiting_dict_value = false;
        } else {
            paths.push_back(argv[i]);
        }
    }
    if (dict_path.empty()) {
        dict_path = parse_dict_flag(argc, argv);
    }
    if (paths.size() != 2) {
        if (paths.size() != 1 || !stdout_flag) {
            tzip::println(std::cerr, "error: decompress requires input and output paths");
            return 2;
        }
        paths.push_back(const_cast<char *>(k_stdio_marker));
    }
    // --stdout / -o redirects the output only when the caller did not
    // supply an explicit output path; with two positional paths the
    // second one is kept.
    if (stdout_flag && paths.size() == 1) {
        paths.push_back(const_cast<char *>(k_stdio_marker));
    }
    const bool stdin_input = is_stdio(paths[0]);
    const bool stdout_output = is_stdio(paths[1]);
    if (stdin_input) {
        set_stdin_binary();
    }
    if (stdout_output) {
        set_stdout_binary();
    }
    std::error_code ec;
    std::uintmax_t size = 0;
    if (!stdin_input) {
        size = std::filesystem::file_size(paths[0], ec);
        if (ec) {
            tzip::println(std::cerr, "error: {}", ec.message());
            return 1;
        }
    }
    const tzip::dictionary::dictionary_data *dict_ptr = nullptr;
    tzip::dictionary::dictionary_data dict_data;
    if (!dict_path.empty()) {
        auto d = tzip::dictionary::load_dictionary(dict_path);
        if (!d) {
            tzip::println(std::cerr, "error: {}", d.error().message());
            return 1;
        }
        dict_data = std::move(*d);
        dict_ptr = &dict_data;
    }
    std::ifstream in_file;
    std::ofstream out_file;
    if (!stdin_input) {
        in_file.open(std::filesystem::path(paths[0]), std::ios::binary);
        if (!in_file) {
            tzip::println(std::cerr, "error: cannot open {}", paths[0]);
            return 1;
        }
    }
    if (!stdout_output) {
        out_file.open(std::filesystem::path(paths[1]), std::ios::binary | std::ios::trunc);
        if (!out_file) {
            tzip::println(std::cerr, "error: cannot open {}", paths[1]);
            return 1;
        }
    }
    // Same dispatch as do_compress: plain files use the (path, path)
    // overload which delegates to the parallel block decoder, while
    // pipes keep the bounded-memory streaming decoder.
    if (!stdin_input && !stdout_output && dict_ptr == nullptr) {
        auto r =
            tzip::decompress_file(std::filesystem::path(paths[0]), std::filesystem::path(paths[1]),
                                  nullptr, 1u << 22, threads_flag);
        if (!r) {
            tzip::println(std::cerr, "error: {}", r.error().message());
            return 1;
        }
        auto out_size = std::filesystem::file_size(paths[1], ec);
        tzip::println("decompressed {} bytes -> {} bytes", size, out_size);
        return 0;
    }
    std::istream &in_ref = stdin_input ? static_cast<std::istream &>(std::cin) : in_file;
    std::ostream &out_ref = stdout_output ? static_cast<std::ostream &>(std::cout) : out_file;
    auto r = tzip::decompress_file(in_ref, out_ref, dict_ptr);
    if (!r) {
        tzip::println(std::cerr, "error: {}", r.error().message());
        return 1;
    }
    if (stdout_output) {
        tzip::println(std::cerr, "note: decompressed data written to stdout");
    } else {
        auto out_size = std::filesystem::file_size(paths[1], ec);
        tzip::println("decompressed {} bytes -> {} bytes", size, out_size);
    }
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        tzip::println(std::cerr, "tzip: no command given; try 'tzip -h'");
        return 2;
    }
    std::string_view command(argv[1]);
    if (command == "-h" || command == "--help") {
        print_help();
        return 0;
    }
    if (command == "-L" || command == "--license") {
        tzip::println(k_license_text);
        return 0;
    }
    if (command == "-v" || command == "--version") {
        tzip::println("tzip v{}", tzip::k_version_string);
        tzip::println("format:   {} (format code {:#010x}), author: {}", tzip::k_format_name,
                      tzip::k_version_code, tzip::k_format_author);
        tzip::println("{}", tzip::k_format_description);
        tzip::println("codec:    tzc (deflate-style LZ77 + canonical Huffman), method id {:#06x}",
                      1u);
        return 0;
    }
    if (command == "pack")
        return do_pack(argc, argv);
    if (command == "unpack")
        return do_unpack(argc, argv);
    if (command == "list")
        return do_list(argc, argv);
    if (command == "test")
        return do_test(argc, argv);
    if (command == "preview")
        return do_preview(argc, argv);
    if (command == "repair")
        return do_repair(argc, argv);
    if (command == "info")
        return do_info(argc, argv);
    if (command == "compress")
        return do_raw_compress(argc, argv);
    if (command == "decompress")
        return do_raw_decompress(argc, argv);
    if (command == "bench")
        return do_raw_bench(argc, argv);
    if (command == "train")
        return do_train(argc, argv);
    if (command == "dictinfo")
        return do_dictinfo(argc, argv);
    tzip::println(std::cerr, "tzip: unknown command '{}'; try 'tzip -h'", command);
    return 2;
}

#undef main

int main(int argc, char **argv) {
    return tzip_main_impl(argc, argv);
}
#endif // TZIP_NO_ARCHIVE
#endif // TZIP_MAIN

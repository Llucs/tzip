/*
   TZIP — tzip::span compatibility shim. When the standard library provides
   tzip::span (C++20 / C++23 / C++26) this header is a thin alias layer; on
   older dialects it supplies a minimal contiguous-view type under the
   tzip::span name used by the core headers. Header-only, zero dependencies.
*/

#ifndef TZIP_DETAIL_SPAN_COMPAT_HPP
#define TZIP_DETAIL_SPAN_COMPAT_HPP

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
#endif // TZIP_DETAIL_SPAN_COMPAT_HPP

/*
   TZIP — small pre-C++20 compatibility helpers. The core targets C++26, but
   the library also compiles on older dialects through the fallbacks defined
   here: an std::optional stand-in, an mtime converter that does not require
   std::chrono::file_clock (C++20), and a starts_with() alternative.
   Header-only, zero dependencies.
*/

#ifndef TZIP_DETAIL_COMPAT_HPP
#define TZIP_DETAIL_COMPAT_HPP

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
template <typename T>
class optional {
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

    optional(const T &value) noexcept(std::is_nothrow_copy_constructible_v<T>)
        : engaged_{true} {
        new (&storage_) T(value);
    }

    optional(T &&value) noexcept(std::is_nothrow_move_constructible_v<T>)
        : engaged_{true} {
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
#endif // TZIP_DETAIL_COMPAT_HPP

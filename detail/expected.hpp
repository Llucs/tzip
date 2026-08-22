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

#ifndef TZIP_DETAIL_EXPECTED_HPP
#define TZIP_DETAIL_EXPECTED_HPP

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
#endif // TZIP_DETAIL_EXPECTED_HPP

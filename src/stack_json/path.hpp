#pragma once

#include <compare>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

namespace sjson {

/**
 * @brief Runtime path view used in parser callbacks.
 *
 * @details Represents a non-owning contiguous view over an array of
 * `std::string_view` key segments, modeling a standard C++26 contiguous
 * borrowed range/view (`std::ranges::contiguous_range`,
 * `std::ranges::borrowed_range`, `std::ranges::view`). Users encounter
 * `const PathBase&` in `bind_unknown()` / catch-all parser callbacks to
 * inspect the full key path of an unmatched JSON property.
 */
class PathBase {
 protected:
  const std::string_view* data_ = nullptr;  ///< Pointer to path segment array.
  std::size_t size_ = 0;                    ///< Number of segments in the path.

 public:
  using value_type = std::string_view;
  using element_type = const std::string_view;
  using size_type = std::size_t;
  using difference_type = std::ptrdiff_t;
  using pointer = const std::string_view*;
  using const_pointer = const std::string_view*;
  using reference = const std::string_view&;
  using const_reference = const std::string_view&;
  using iterator = const std::string_view*;
  using const_iterator = const std::string_view*;
  using reverse_iterator = std::reverse_iterator<const_iterator>;
  using const_reverse_iterator = std::reverse_iterator<const_iterator>;

  constexpr PathBase() noexcept = default;

  /// @brief Constructs a `PathBase` over @p data with @p size segments.
  constexpr PathBase(const std::string_view* data, std::size_t size) noexcept
      : data_(data), size_(size) {}

  /// @brief Constructs a `PathBase` over a contiguous span of key segments.
  explicit constexpr PathBase(std::span<const std::string_view> segments) noexcept
      : data_(segments.data()), size_(segments.size()) {}

  // --- Capacity ---

  /// @brief Returns the number of segments in the path.
  constexpr size_type size() const noexcept { return size_; }

  /// @brief Alias for `size()`: returns the number of segments in the path.
  constexpr std::size_t depth() const noexcept { return size_; }

  /// @brief Returns `true` if the path contains no segments.
  [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0; }

  // --- Element access ---

  /// @brief Returns the key segment at @p index (0-based, root to leaf).
  constexpr const_reference operator[](size_type index) const noexcept { return data_[index]; }

  /// @brief Returns the first (root) key segment. Precondition: `!empty()`.
  constexpr const_reference front() const noexcept { return data_[0]; }

  /// @brief Returns the last (leaf) key segment. Precondition: `!empty()`.
  constexpr const_reference back() const noexcept { return data_[size_ - 1]; }

  /// @brief Returns a pointer to the underlying array of key segments.
  constexpr const_pointer data() const noexcept { return data_; }

  /// @brief Alias for `operator[]`: returns the key segment at @p index (0-based, root to leaf).
  constexpr std::string_view get_element(std::size_t index) const noexcept { return data_[index]; }

  // --- Iterators ---

  constexpr const_iterator begin() const noexcept { return data_; }
  constexpr const_iterator end() const noexcept { return data_ + size_; }
  constexpr const_iterator cbegin() const noexcept { return data_; }
  constexpr const_iterator cend() const noexcept { return data_ + size_; }
  constexpr const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(end()); }
  constexpr const_reverse_iterator rend() const noexcept { return const_reverse_iterator(begin()); }
  constexpr const_reverse_iterator crbegin() const noexcept {
    return const_reverse_iterator(end());
  }
  constexpr const_reverse_iterator crend() const noexcept {
    return const_reverse_iterator(begin());
  }

  // --- Subviews ---

  /// @brief Returns a view of the first @p count segments. Precondition: `count <= size()`.
  constexpr PathBase first(size_type count) const noexcept { return PathBase(data_, count); }

  /// @brief Returns a view of the last @p count segments. Precondition: `count <= size()`.
  constexpr PathBase last(size_type count) const noexcept {
    return PathBase(data_ + (size_ - count), count);
  }

  /// @brief Returns a sub-view starting at @p offset with @p count segments (or to the end).
  constexpr PathBase subspan(size_type offset,
                             size_type count = std::dynamic_extent) const noexcept {
    return PathBase(data_ + offset, count == std::dynamic_extent ? size_ - offset : count);
  }

  /// @brief Returns the parent path (all segments except the last), or an empty path if empty.
  constexpr PathBase parent() const noexcept { return size_ > 0 ? first(size_ - 1) : PathBase{}; }

  // --- Path matching & comparisons ---

  /**
   * @brief Returns `true` if this path starts with all segments of @p parent.
   *
   * @param parent Prefix path to test against.
   * @return `true` if `size() >= parent.size()` and all leading segments match.
   */
  constexpr bool matches_parent(const PathBase& parent) const noexcept {
    if (size_ < parent.size_) return false;
    for (std::size_t i = 0; i < parent.size_; ++i) {
      if (data_[i] != parent.data_[i]) return false;
    }
    return true;
  }

  /// @brief Alias for `matches_parent()`: returns `true` if this path begins with @p prefix.
  constexpr bool starts_with(const PathBase& prefix) const noexcept {
    return matches_parent(prefix);
  }

  /// @brief Returns `true` if this path has the exact same depth and segments as @p other.
  constexpr bool matches_exact(const PathBase& other) const noexcept {
    return size_ == other.size_ && matches_parent(other);
  }

  /// @brief Returns `true` if two paths have identical length and segments.
  friend constexpr bool operator==(const PathBase& lhs, const PathBase& rhs) noexcept {
    return lhs.matches_exact(rhs);
  }

  /// @brief Lexicographical three-way comparison of path segments.
  friend constexpr std::strong_ordering operator<=>(const PathBase& lhs,
                                                    const PathBase& rhs) noexcept {
    const size_type n = lhs.size_ < rhs.size_ ? lhs.size_ : rhs.size_;
    for (size_type i = 0; i < n; ++i) {
      if (auto cmp = lhs.data_[i] <=> rhs.data_[i]; cmp != 0) return cmp;
    }
    return lhs.size_ <=> rhs.size_;
  }
};

}  // namespace sjson

template <>
inline constexpr bool std::ranges::enable_borrowed_range<sjson::PathBase> = true;

template <>
inline constexpr bool std::ranges::enable_view<sjson::PathBase> = true;

// Pull in StaticPath, PathView, and sjson::detail::safe_string_view
#include "stack_json/detail/path_impl.hpp"

namespace sjson {

/**
 * @brief Creates a compile-time JSON object path from one or more string keys.
 *
 * @details Returns a `StaticPath<Depth>` whose segments can be extended via
 * `operator()` chaining to group related keys cleanly without runtime overhead.
 * Temporary `std::string` rvalues are rejected at compile time to prevent dangling.
 *
 * @tparam Args String-like key types (`const char*`, `std::string_view`, lvalue `std::string`).
 * @param args Key segments from root to leaf.
 * @return A `StaticPath<sizeof...(Args)>` instance.
 *
 * @code{.cpp}
 * auto device = sjson::path("device");
 * auto batt   = device("power", "battery");  // => ["device", "power", "battery"]
 *
 * auto doc = sjson::stack_json(
 *     sjson::node(device("name"), "espuck"),
 *     sjson::node(batt, 98)
 * );
 * @endcode
 */
template <typename... Args>
auto path(Args&&... args) {
  return StaticPath<sizeof...(Args)>(std::forward<Args>(args)...);
}

}  // namespace sjson

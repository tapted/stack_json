#pragma once

#include <array>
#include <string>  // for a static_assert..

#include "stack_json/path.hpp"

namespace sjson {

namespace detail {
// Safely converts arguments to string_view, intercepting null pointers
template <typename T>
constexpr std::string_view safe_string_view(T&& arg) {
  // Use remove_reference_t instead of decay_t.
  // This ensures string literals (arrays) evaluate to false and bypass the check.
  using BaseT = std::remove_reference_t<T>;

  if constexpr (std::is_pointer_v<BaseT>) {
    if (arg == nullptr) return "null_path_error";
  }
  return std::string_view(std::forward<T>(arg));
}
}  // namespace detail

template <std::size_t Depth>
class StaticPath {
 private:
  std::array<std::string_view, Depth> elements_{};

  // Forward references safely down the chain
  template <std::size_t... I, typename... Args>
  auto append_impl(std::index_sequence<I...>, Args&&... args) const {
    return StaticPath<Depth + sizeof...(Args)>(elements_[I]..., std::forward<Args>(args)...);
  }

 public:
  static constexpr std::size_t static_depth = Depth;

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

  constexpr StaticPath() = default;

  // The variadic constructor with a constraint to prevent hijacking the copy constructor.
  template <typename... Args, typename = std::enable_if_t<
                                  sizeof...(Args) != 1 ||
                                  (!std::is_same_v<std::decay_t<Args>, StaticPath<Depth>> && ...)>>
  constexpr StaticPath(Args&&... args)
      : elements_{{detail::safe_string_view(std::forward<Args>(args))...}} {
    static_assert(sizeof...(Args) == Depth, "Depth mismatch");

    // Robustness Guardrail: Block temporary std::strings from being bound!
    static_assert((... && !(std::is_same_v<std::decay_t<Args>, std::string> &&
                            std::is_rvalue_reference_v<Args&&>)),
                  "StackJson: Cannot bind a path to a temporary std::string! It will dangle.");
  }

  constexpr size_type size() const noexcept { return Depth; }
  constexpr std::size_t depth() const noexcept { return Depth; }
  [[nodiscard]] constexpr bool empty() const noexcept { return Depth == 0; }

  constexpr const_reference operator[](size_type index) const noexcept { return elements_[index]; }
  constexpr const_reference front() const noexcept { return elements_.front(); }
  constexpr const_reference back() const noexcept { return elements_.back(); }
  constexpr const_pointer data() const noexcept { return elements_.data(); }
  constexpr std::string_view get_element(std::size_t index) const noexcept {
    return elements_[index];
  }

  constexpr const_iterator begin() const noexcept { return elements_.data(); }
  constexpr const_iterator end() const noexcept { return elements_.data() + Depth; }
  constexpr const_iterator cbegin() const noexcept { return elements_.data(); }
  constexpr const_iterator cend() const noexcept { return elements_.data() + Depth; }
  constexpr const_reverse_iterator rbegin() const noexcept { return const_reverse_iterator(end()); }
  constexpr const_reverse_iterator rend() const noexcept { return const_reverse_iterator(begin()); }
  constexpr const_reverse_iterator crbegin() const noexcept {
    return const_reverse_iterator(end());
  }
  constexpr const_reverse_iterator crend() const noexcept {
    return const_reverse_iterator(begin());
  }

  constexpr PathBase first(size_type count) const noexcept { return to_path().first(count); }
  constexpr PathBase last(size_type count) const noexcept { return to_path().last(count); }
  constexpr PathBase subspan(size_type offset,
                             size_type count = std::dynamic_extent) const noexcept {
    return to_path().subspan(offset, count);
  }
  constexpr PathBase parent() const noexcept { return to_path().parent(); }

  constexpr operator PathBase() const noexcept { return PathBase(elements_.data(), Depth); }
  constexpr PathBase to_path() const noexcept { return PathBase(elements_.data(), Depth); }

  constexpr bool matches_parent(const PathBase& parent) const noexcept {
    return to_path().matches_parent(parent);
  }
  constexpr bool starts_with(const PathBase& prefix) const noexcept {
    return to_path().starts_with(prefix);
  }
  constexpr bool matches_exact(const PathBase& other) const noexcept {
    return to_path().matches_exact(other);
  }

  // Forward arguments when extending the path
  template <typename... Args>
    requires(sizeof...(Args) > 0 && (std::is_convertible_v<Args, std::string_view> && ...))
  auto operator()(Args&&... args) const {
    return append_impl(std::make_index_sequence<Depth>{}, std::forward<Args>(args)...);
  }
};

template <std::size_t N, std::size_t M>
constexpr bool operator==(const StaticPath<N>& lhs, const StaticPath<M>& rhs) noexcept {
  return lhs.to_path() == rhs.to_path();
}

template <std::size_t N, std::size_t M>
constexpr std::strong_ordering operator<=>(const StaticPath<N>& lhs,
                                           const StaticPath<M>& rhs) noexcept {
  return lhs.to_path() <=> rhs.to_path();
}

// A lightweight view used during recursive traversal to represent the "open" parent
class PathView : public PathBase {
 public:
  constexpr PathView(const PathBase& orig, std::size_t limit) noexcept
      : PathBase(orig.data(), limit) {}
};

}  // namespace sjson

template <>
inline constexpr bool std::ranges::enable_borrowed_range<sjson::PathView> = true;

template <>
inline constexpr bool std::ranges::enable_view<sjson::PathView> = true;

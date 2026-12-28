#pragma once

#include <span>
#include <type_traits>

#include "stack_json/buffer.hpp"
#include "stack_json/detail/value_impl.hpp"
#include "stack_json/path.hpp"

namespace sjson {

class NodeBase {
 protected:
  bool emitted_ = false;
  bool omitted_ = false;

  void on_emit() { emitted_ = true; }

 protected:
  ~NodeBase() = default;

 public:
  void reset() { emitted_ = false; }

  bool is_emitted() const { return emitted_; }
  bool is_omitted() const { return omitted_; }
  void set_omitted(bool o) { omitted_ = o; }

  virtual PathBase path() const = 0;
  virtual void emit_value(Buffer& buffer) = 0;
};

template <typename ValueT>
class ValueNodeBaseT : public NodeBase {
 protected:
  ValueT value_;

 public:
  template <typename V>
  explicit ValueNodeBaseT(V&& v) : value_(std::forward<V>(v)) {}

  void emit_value(Buffer& buffer) override {
    write_json_value(buffer, value_);
    on_emit();
  }
};

template <typename PathT, typename ValueT>
class ValueNode : public ValueNodeBaseT<ValueT> {
  PathT path_;

 public:
  template <typename P, typename V>
  ValueNode(P&& p, V&& v) : ValueNodeBaseT<ValueT>(std::forward<V>(v)), path_(std::forward<P>(p)) {}

  PathBase path() const override { return path_; }
};

template <typename T>
struct node_value {
  using NoRef = std::remove_reference_t<T>;
  static constexpr bool is_char_array =
      std::is_array_v<NoRef> &&
      std::is_same_v<std::remove_cv_t<std::remove_extent_t<NoRef>>, char>;
  static constexpr bool is_lvalue_non_char_array =
      std::is_lvalue_reference_v<T> && std::is_array_v<NoRef> && !is_char_array;

  static_assert(!(std::is_array_v<NoRef> && !is_char_array && !std::is_lvalue_reference_v<T>),
                "StackJson: Cannot bind a node to a temporary C-array! Use stack_array() or a "
                "named local array.");

  using type = std::conditional_t<
      is_char_array, std::decay_t<T>,
      std::conditional_t<is_lvalue_non_char_array, std::span<std::remove_extent_t<NoRef>>, T>>;
};

template <typename T>
using node_value_t = typename node_value<T>::type;

}  // namespace sjson

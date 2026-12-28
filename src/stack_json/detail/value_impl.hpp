#pragma once

#include <cstdint>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "stack_json/array_emitter.hpp"
#include "stack_json/buffer.hpp"
#include "stack_json/printer.hpp"

namespace sjson {

template <typename... Nodes>
class Document;
template <typename... Elements>
class ArrayDocument;
template <typename Callback>
class StreamArrayDocument;

// Core out-of-line scalar emitters implemented in document.cpp
void write_json_value(Buffer& buffer, int value);
void write_json_value(Buffer& buffer, unsigned int value);
void write_json_value(Buffer& buffer, long long value);
void write_json_value(Buffer& buffer, unsigned long long value);
void write_json_value(Buffer& buffer, double value);
void write_json_value(Buffer& buffer, double value, uint8_t precision);
void write_json_value(Buffer& buffer, bool value);
void write_json_value(Buffer& buffer, std::nullptr_t);
void write_json_value(Buffer& buffer, const char* value);
void write_json_value(Buffer& buffer, std::string_view value);
void write_json_value(Buffer& buffer, const std::string& value);

template <typename T>
class FixedFloat {
  T value_;
  uint8_t precision_;

 public:
  constexpr FixedFloat(T value, uint8_t precision) : value_(value), precision_(precision) {}

  void emit_value(Buffer& buffer) const {
    write_json_value(buffer, static_cast<double>(value_), precision_);
  }
};

class RawJson {
  std::string_view raw_;

 public:
  constexpr explicit RawJson(std::string_view raw) : raw_(raw) {}

  void emit_value(Buffer& buffer) const { buffer.write(raw_); }
};

// Inlined delegating overloads to avoid trampoline functions in document.o
inline void write_json_value(Buffer& buffer, char value) {
  if constexpr (std::is_signed_v<char>) {
    write_json_value(buffer, static_cast<int>(value));
  } else {
    write_json_value(buffer, static_cast<unsigned int>(value));
  }
}
inline void write_json_value(Buffer& buffer, short value) {
  write_json_value(buffer, static_cast<int>(value));
}
inline void write_json_value(Buffer& buffer, unsigned short value) {
  write_json_value(buffer, static_cast<unsigned int>(value));
}
inline void write_json_value(Buffer& buffer, signed char value) {
  write_json_value(buffer, static_cast<int>(value));
}
inline void write_json_value(Buffer& buffer, unsigned char value) {
  write_json_value(buffer, static_cast<unsigned int>(value));
}
inline void write_json_value(Buffer& buffer, long value) {
  if constexpr (sizeof(long) == sizeof(int)) {
    write_json_value(buffer, static_cast<int>(value));
  } else {
    write_json_value(buffer, static_cast<long long>(value));
  }
}
inline void write_json_value(Buffer& buffer, unsigned long value) {
  if constexpr (sizeof(unsigned long) == sizeof(unsigned int)) {
    write_json_value(buffer, static_cast<unsigned int>(value));
  } else {
    write_json_value(buffer, static_cast<unsigned long long>(value));
  }
}
inline void write_json_value(Buffer& buffer, float value) {
  write_json_value(buffer, static_cast<double>(value));
}

// Fallback template for lambdas (printers, array emitters, raw buffers), ranges, and nested
// documents
template <typename T>
  requires(!std::is_fundamental_v<std::decay_t<T>> && !std::is_convertible_v<T, std::string_view> &&
           !std::is_same_v<std::decay_t<T>, std::nullptr_t>)
void write_json_value(Buffer& buffer, T&& value) {
  using DecayedT = std::decay_t<T>;
  if constexpr (std::is_invocable_v<DecayedT, Printer&>) {
    // inline "printf" support: `node("key", [&](auto& print) { print("%s_%s", foo, bar); })`
    buffer.write("\"");
    Printer printer(buffer);
    value(printer);
    buffer.write("\"");
  } else if constexpr (std::is_invocable_v<DecayedT, ArrayEmitter&>) {
    // inline array streaming support: `node("key", [&](ArrayEmitter& stream) { stream.emit(42); })`
    buffer.write("[");
    ArrayEmitter emitter(buffer);
    value(emitter);
    buffer.write("]");
  } else if constexpr (std::is_invocable_v<DecayedT, Buffer&>) {
    // inline raw JSON streaming support: `node("key", [&](Buffer& buf) { emit_obj(buf); })`
    value(buffer);
  } else if constexpr (requires { value.emit_value(buffer); }) {
    // Nested Documents, ArrayDocuments, FixedFloat, RawJson
    value.emit_value(buffer);
  } else if constexpr (std::ranges::input_range<T>) {
    // Any non-string C++ range (std::vector, std::array, std::span, std::list, std::views::*, etc.)
    buffer.write("[");
    bool first = true;
    for (auto&& elem : value) {
      if (!first) buffer.write(",");
      if constexpr (std::is_fundamental_v<std::ranges::range_value_t<T>>) {
        write_json_value(buffer, static_cast<std::ranges::range_value_t<T>>(elem));
      } else {
        write_json_value(buffer, std::forward<decltype(elem)>(elem));
      }
      first = false;
      if (buffer.bad()) break;
    }
    buffer.write("]");
  } else {
    static_assert(
        false,
        "StackJson Error: Unsupported type passed to node(). "
        "Values must be numbers, strings, bools, ranges, lambdas, or StackJson Documents/Arrays.");
  }
}

template <typename T>
bool ArrayEmitter::emit(T&& value) {
  if (!before_element()) return false;
  write_json_value(buffer_, std::forward<T>(value));
  return !buffer_.bad();
}

}  // namespace sjson

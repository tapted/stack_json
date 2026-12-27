#pragma once

#include <algorithm>
#include <span>
#include <string_view>
#include <vector>

#include "stack_json/buffer.hpp"

#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>
#endif

#if !defined(SJSON_NO_PSRAM) && defined(ESP_PLATFORM) && defined(CONFIG_SPIRAM) && \
    __has_include(<esp_heap_caps.h>)
#define SJSON_USE_PSRAM_ALLOCATOR 1
#include <cstddef>
#include <esp_err.h>
#include <esp_heap_caps.h>
#else
#define SJSON_USE_PSRAM_ALLOCATOR 0
#include <memory>
#endif

namespace sjson {

#if SJSON_USE_PSRAM_ALLOCATOR
/**
 * @brief STL-compatible allocator routing allocations to ESP32 SPIRAM/PSRAM.
 *
 * @details Automatically selected as `DefaultAllocator<T>` under ESP-IDF when
 * `CONFIG_SPIRAM` is enabled and `<esp_heap_caps.h>` is available. Define
 * `SJSON_NO_PSRAM` to opt out and use `std::allocator<T>` instead.
 */
template <typename T>
struct PsramAllocator {
  using value_type = T;

  PsramAllocator() = default;
  template <class U>
  constexpr PsramAllocator(const PsramAllocator<U>&) noexcept {}

  T* allocate(std::size_t n) {
    if (n > std::size_t(-1) / sizeof(T)) {
      ESP_ERROR_CHECK(ESP_ERR_INVALID_SIZE);
    }

    if (auto* p = static_cast<T*>(heap_caps_malloc(n * sizeof(T), MALLOC_CAP_SPIRAM))) {
      return p;
    }
    if (auto* p = static_cast<T*>(heap_caps_malloc(n * sizeof(T), MALLOC_CAP_DEFAULT))) {
      return p;
    }

    ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    return nullptr;
  }

  void deallocate(T* p, std::size_t) noexcept { heap_caps_free(p); }
};

template <class T, class U>
bool operator==(const PsramAllocator<T>&, const PsramAllocator<U>&) noexcept {
  return true;
}

template <class T, class U>
bool operator!=(const PsramAllocator<T>&, const PsramAllocator<U>&) noexcept {
  return false;
}

template <typename T>
using DefaultAllocator = PsramAllocator<T>;
#else
template <typename T>
using DefaultAllocator = std::allocator<T>;
#endif

/**
 * @brief Heap/PSRAM-backed dynamically-growing output buffer.
 *
 * @details Implements the `Buffer` interface on top of a contiguous STL-compatible
 * container (defaulting to `std::vector<char, DefaultAllocator<char>>`, which uses
 * `PsramAllocator<char>` on ESP-IDF builds with `CONFIG_SPIRAM` enabled, and
 * `std::allocator<char>` everywhere else).
 *
 * The buffer maintains a "watermark" of at least @p ExpandSize free bytes at the
 * end of the container whenever `get_write_span()` is called. This guarantees
 * contiguous scratch space for zero-copy `printf`-style expansion and in-place
 * JSON escaping without out-of-bounds writes.
 *
 * @tparam Container Contiguous byte container type supporting `resize()`, `data()`,
 *                   `size()`, and `begin()`. Defaults to
 *                   `std::vector<char, DefaultAllocator<char>>`.
 * @tparam ExpandSize Minimum free-space watermark (in bytes) maintained at the tail
 *                    for `get_write_span()`. Defaults to 256 bytes.
 *
 * @code{.cpp}
 * // Default — uses ESP32 PSRAM under ESP-IDF + CONFIG_SPIRAM, or standard heap elsewhere
 * sjson::DynamicBuffer<> dyn_buf;
 *
 * // Or force standard heap allocation explicitly
 * sjson::DynamicBuffer<std::vector<char>> heap_buf;
 *
 * auto doc = sjson::stack_json(
 *     sjson::node("device_class", "temperature"),
 *     sjson::node("state_topic", [&](auto& print) {
 *         print("home/sensor/%s", config.identifier);
 *     })
 * );
 *
 * doc.emit(dyn_buf);
 * mqtt_client.publish(dyn_buf.c_str());
 * @endcode
 */
template <typename Container = std::vector<char, DefaultAllocator<char>>,
          std::size_t ExpandSize = 256>
class DynamicBuffer : public Buffer {
  Container buffer_;
  std::size_t head_ = 0;

 public:
  using value_type = char;
  using size_type = std::size_t;
  using difference_type = std::ptrdiff_t;
  using const_pointer = const char*;
  using const_reference = const char&;
  using iterator = const char*;
  using const_iterator = const char*;

  /**
   * @brief Constructs the buffer and pre-allocates @p ExpandSize bytes.
   */
  DynamicBuffer() {
    // Pre-allocate initial space to prevent early reallocations
    buffer_.resize(ExpandSize);
  }

  /**
   * @brief Resets the write cursor to 0 and clears any failure flag.
   *
   * @details Does not shrink or deallocate the underlying container's capacity,
   * making buffer reuse across emissions allocation-free.
   */
  void reset() {
    clear_fail();
    head_ = 0;
  }

  /// @brief Alias for `reset()`: clears the buffer and resets the failure flag.
  void clear() { reset(); }

  /**
   * @brief Appends @p str to the buffer, growing the container if needed.
   *
   * @param str The bytes to write.
   * @return Number of bytes written.
   */
  size_t write(std::string_view str) override {
    // Grow if we don't have enough room
    if (head_ + str.size() > buffer_.size()) {
      buffer_.resize(head_ + str.size() + ExpandSize);
    }

    std::copy(str.begin(), str.end(), buffer_.begin() + head_);
    head_ += str.size();
    return str.size();
  }

  /**
   * @brief Returns a writable span guaranteed to have at least @p ExpandSize bytes.
   *
   * @details Resizes the underlying container if remaining tail space is below
   * @p ExpandSize. Call `commit()` with the number of bytes actually written.
   *
   * @return Writable `std::span<char>` pointing to the unused tail.
   */
  std::span<char> get_write_span() override {
    // Ensure our "watermark" (ExpandSize) is available for printf expansion
    if (buffer_.size() - head_ < ExpandSize) {
      buffer_.resize(head_ + ExpandSize);
    }
    return std::span<char>(buffer_.data() + head_, buffer_.size() - head_);
  }

  /// @brief Advances the write cursor by @p count bytes after a direct write.
  void commit(std::size_t count) override { head_ += count; }

  /// @brief Returns a pointer to the next byte to be written.
  char* head() override { return buffer_.data() + head_; }

  /// @brief Returns the number of bytes written so far.
  size_t length() const override { return head_; }

  /// @brief Returns the number of bytes written so far (non-virtual alias for `length()`).
  size_t size() const noexcept { return head_; }

  /// @brief Returns `true` if no bytes have been written.
  [[nodiscard]] bool empty() const noexcept { return head_ == 0; }

  /// @brief Returns the current capacity of the backing container.
  size_t capacity() const noexcept { return buffer_.capacity(); }

  /// @brief Returns a pointer to the start of the written bytes.
  const char* data() const noexcept { return buffer_.data(); }

  const char* begin() const noexcept { return buffer_.data(); }
  const char* end() const noexcept { return buffer_.data() + head_; }
  const char* cbegin() const noexcept { return buffer_.data(); }
  const char* cend() const noexcept { return buffer_.data() + head_; }

  /**
   * @brief Returns a read-only view over the written bytes.
   *
   * @return `std::string_view` spanning `[0, length())`.
   */
  std::string_view view() const { return {buffer_.data(), head_}; }

  /// @brief Implicit conversion to `std::string_view` over the written bytes.
  operator std::string_view() const noexcept { return view(); }

  /**
   * @brief Null-terminates the written content and returns a C-string pointer.
   *
   * @details Grows the container by 1 byte if `head_ == buffer_.size()`. Does not
   * modify `length()`.
   *
   * @return Pointer to the null-terminated string inside the container.
   */
  const char* c_str() {
    // Guarantee exactly one byte for the null terminator
    if (head_ == buffer_.size()) {
      buffer_.resize(head_ + 1);
    }
    buffer_[head_] = '\0';
    return buffer_.data();
  }

  /**
   * @brief Returns a mutable reference to the underlying container.
   *
   * @details Allows callers to `std::move` the storage out after emission.
   *
   * @return Reference to the backing `Container`.
   */
  Container& container() { return buffer_; }
};

}  // namespace sjson
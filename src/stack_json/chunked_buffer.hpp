#pragma once

#include <cstddef>
#include <span>
#include <string_view>

#include "stack_json/buffer.hpp"

namespace sjson {

/**
 * @brief Streaming output buffer that stages writes into a fixed-size chunk buffer and flushes
 *        to a user callback whenever full.
 *
 * @details Ideal for streaming arbitrarily large JSON documents (e.g. over HTTP chunked transfer
 * encoding, sockets, UART, or files) without holding the full document in memory or overflowing
 * small RTOS task stacks.
 *
 * On ESP-IDF builds with `CONFIG_SPIRAM`, the staging buffer is allocated in PSRAM first with an
 * automatic fallback to default heap (SRAM) if PSRAM is unavailable or exhausted. On non-PSRAM
 * ESP-IDF builds and desktop builds, it uses standard heap allocation.
 *
 * Maintains a monotonic `length()` across flushes so `Buffer::write_escaped()` and `Document::emit()`
 * report exact total byte counts.
 */
class ChunkedBuffer : public Buffer {
 public:
  /// @brief Sink callback invoked with each flushed slice. Return `false` to abort and mark `bad()`.
  using FlushFn = bool (*)(const char* data, size_t len, void* ctx);

  static constexpr size_t kDefaultChunkSize = 1024;
  static constexpr size_t kDefaultMinSpan = 128;

  explicit ChunkedBuffer(FlushFn flush_fn, void* ctx = nullptr,
                         size_t chunk_size = kDefaultChunkSize,
                         size_t min_span = kDefaultMinSpan);
  ~ChunkedBuffer() override;

  ChunkedBuffer(const ChunkedBuffer&) = delete;
  ChunkedBuffer& operator=(const ChunkedBuffer&) = delete;
  ChunkedBuffer(ChunkedBuffer&& other) noexcept;
  ChunkedBuffer& operator=(ChunkedBuffer&& other) noexcept;

  size_t write(std::string_view str) override;
  std::span<char> get_write_span() override;
  void commit(std::size_t count) override;
  char* head() override;
  size_t length() const override { return total_written_; }

  /**
   * @brief Flushes any staged bytes currently held in the buffer to the sink.
   *
   * @return `true` if the buffer is healthy and all staged bytes were flushed; `false` otherwise.
   */
  bool flush();

  /// @brief Returns the allocated staging capacity in bytes (0 if allocation failed).
  size_t capacity() const { return capacity_; }

  /// @brief Returns the number of staged bytes currently waiting to be flushed.
  size_t buffered() const { return used_; }

 private:
  bool flush_staged();
  void free_storage() noexcept;

  FlushFn flush_fn_ = nullptr;
  void* ctx_ = nullptr;
  char* data_ = nullptr;
  size_t capacity_ = 0;
  size_t min_span_ = 0;
  size_t used_ = 0;
  size_t total_written_ = 0;
};

}  // namespace sjson

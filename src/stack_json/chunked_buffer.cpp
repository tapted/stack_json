#include "stack_json/chunked_buffer.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>
#endif

#if defined(ESP_PLATFORM) && __has_include(<esp_heap_caps.h>)
#define SJSON_CHUNKED_USE_HEAP_CAPS 1
#include <esp_heap_caps.h>
#else
#define SJSON_CHUNKED_USE_HEAP_CAPS 0
#endif

namespace sjson {

namespace {

char* allocate_staging(size_t bytes) noexcept {
#if SJSON_CHUNKED_USE_HEAP_CAPS
#if !defined(SJSON_NO_PSRAM) && defined(CONFIG_SPIRAM)
  if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) {
    return static_cast<char*>(p);
  }
#endif
  return static_cast<char*>(heap_caps_malloc(bytes, MALLOC_CAP_DEFAULT));
#else
  return static_cast<char*>(std::malloc(bytes));
#endif
}

void deallocate_staging(char* ptr) noexcept {
  if (!ptr) return;
#if SJSON_CHUNKED_USE_HEAP_CAPS
  heap_caps_free(ptr);
#else
  std::free(ptr);
#endif
}

}  // namespace

ChunkedBuffer::ChunkedBuffer(FlushFn flush_fn, void* ctx, size_t chunk_size, size_t min_span)
    : flush_fn_(flush_fn), ctx_(ctx) {
  if (!flush_fn_ || chunk_size == 0) {
    fail();
    return;
  }

  data_ = allocate_staging(chunk_size);
  if (!data_) {
    fail();
    return;
  }

  capacity_ = chunk_size;
  min_span_ = std::min(min_span, capacity_);
}

ChunkedBuffer::~ChunkedBuffer() {
  free_storage();
}

ChunkedBuffer::ChunkedBuffer(ChunkedBuffer&& other) noexcept
    : flush_fn_(std::exchange(other.flush_fn_, nullptr)),
      ctx_(std::exchange(other.ctx_, nullptr)),
      data_(std::exchange(other.data_, nullptr)),
      capacity_(std::exchange(other.capacity_, 0)),
      min_span_(std::exchange(other.min_span_, 0)),
      used_(std::exchange(other.used_, 0)),
      total_written_(std::exchange(other.total_written_, 0)) {
  if (other.bad()) fail();
  other.fail();
}

ChunkedBuffer& ChunkedBuffer::operator=(ChunkedBuffer&& other) noexcept {
  if (this != &other) {
    free_storage();
    clear_fail();
    flush_fn_ = std::exchange(other.flush_fn_, nullptr);
    ctx_ = std::exchange(other.ctx_, nullptr);
    data_ = std::exchange(other.data_, nullptr);
    capacity_ = std::exchange(other.capacity_, 0);
    min_span_ = std::exchange(other.min_span_, 0);
    used_ = std::exchange(other.used_, 0);
    total_written_ = std::exchange(other.total_written_, 0);
    if (other.bad()) fail();
    other.fail();
  }
  return *this;
}

void ChunkedBuffer::free_storage() noexcept {
  deallocate_staging(data_);
  data_ = nullptr;
  capacity_ = 0;
  used_ = 0;
}

bool ChunkedBuffer::flush_staged() {
  if (used_ == 0) return true;
  if (!flush_fn_ || !flush_fn_(data_, used_, ctx_)) {
    used_ = 0;
    return false;
  }
  used_ = 0;
  return true;
}

size_t ChunkedBuffer::write(std::string_view str) {
  if (bad() || str.empty()) return 0;

  if (used_ + str.size() > capacity_) {
    if (!flush_staged()) return fail();
    if (str.size() >= capacity_) {
      if (!flush_fn_(str.data(), str.size(), ctx_)) return fail();
      total_written_ += str.size();
      return str.size();
    }
  }

  std::memcpy(data_ + used_, str.data(), str.size());
  used_ += str.size();
  total_written_ += str.size();
  return str.size();
}

std::span<char> ChunkedBuffer::get_write_span() {
  if (bad()) return {};
  if (capacity_ - used_ < min_span_ && used_ > 0) {
    if (!flush_staged()) {
      fail();
      return {};
    }
  }
  return {data_ + used_, capacity_ - used_};
}

void ChunkedBuffer::commit(std::size_t count) {
  used_ += count;
  total_written_ += count;
}

char* ChunkedBuffer::head() {
  return data_ ? data_ + used_ : nullptr;
}

bool ChunkedBuffer::flush() {
  if (bad()) return false;
  if (!flush_staged()) {
    fail();
    return false;
  }
  return true;
}

}  // namespace sjson

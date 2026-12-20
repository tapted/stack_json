#pragma once

#include "stack_json/chunked_buffer.hpp"

#if __has_include(<esp_http_server.h>)
#define SJSON_HAS_HTTPD_CHUNK_BUFFER 1

#include <esp_http_server.h>

namespace sjson {

/**
 * @brief Streaming `sjson::Buffer` that flushes chunks directly to an ESP-IDF
 *        `esp_http_server` response via `httpd_resp_send_chunk()`.
 *
 * @details Inherits `ChunkedBuffer` (PSRAM-first with automatic SRAM fallback on ESP-IDF,
 * or standard heap on host/emulated builds). Only compiled when `<esp_http_server.h>` is
 * available in the include path; otherwise `SJSON_HAS_HTTPD_CHUNK_BUFFER` is defined as `0`.
 *
 * @code{.cpp}
 * sjson::HttpdChunkBuffer chunk_buf(req);
 * doc.emit(chunk_buf);
 * return chunk_buf.finish();
 * @endcode
 */
class HttpdChunkBuffer : public ChunkedBuffer {
 public:
  explicit HttpdChunkBuffer(httpd_req_t* req, size_t chunk_size = kDefaultChunkSize)
      : ChunkedBuffer(&HttpdChunkBuffer::send_chunk, req, chunk_size), req_(req) {
    if (!req_) fail();
  }

  /**
   * @brief Flushes any remaining staged bytes and sends the terminating zero-length HTTP chunk.
   */
  esp_err_t finish() {
    if (!flush()) return ESP_FAIL;
    return httpd_resp_send_chunk(req_, nullptr, 0);
  }

 private:
  static bool send_chunk(const char* data, size_t len, void* ctx) {
    auto* req = static_cast<httpd_req_t*>(ctx);
    return req != nullptr && httpd_resp_send_chunk(req, data, len) == ESP_OK;
  }

  httpd_req_t* req_;
};

}  // namespace sjson

#else
#define SJSON_HAS_HTTPD_CHUNK_BUFFER 0
#endif

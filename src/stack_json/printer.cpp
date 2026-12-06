#include "stack_json/printer.hpp"

#include <cstdio>
#include <span>
#include <time.h>

#include "stack_json/buffer.hpp"

namespace sjson {

size_t Printer::write_buf(Buffer& buffer, std::string_view str) {
  return buffer.write(str);
}

size_t Printer::write(std::string_view str) {
  if (buffer_.bad() || str.empty()) return 0;
  if (!escaped_) return buffer_.write(str);

  const size_t before = buffer_.length();
  std::size_t start = 0;
  for (std::size_t i = 0; i < str.size(); ++i) {
    uint8_t c = static_cast<uint8_t>(str[i]);
    if (c == '"' || c == '\\' || c <= 0x1F) {
      if (i > start) {
        buffer_.write(str.substr(start, i - start));
      }
      switch (c) {
        case '"':
          buffer_.write("\\\"");
          break;
        case '\\':
          buffer_.write("\\\\");
          break;
        case '\b':
          buffer_.write("\\b");
          break;
        case '\f':
          buffer_.write("\\f");
          break;
        case '\n':
          buffer_.write("\\n");
          break;
        case '\r':
          buffer_.write("\\r");
          break;
        case '\t':
          buffer_.write("\\t");
          break;
        default: {
          char hex_buf[7];
          std::snprintf(hex_buf, sizeof(hex_buf), "\\u%04x", static_cast<unsigned char>(c));
          buffer_.write(std::string_view(hex_buf, 6));
          break;
        }
      }
      start = i + 1;
    }
  }
  if (start < str.size()) {
    buffer_.write(str.substr(start));
  }
  return buffer_.bad() ? 0 : buffer_.length() - before;
}

size_t Printer::vprint(bool escaped, const char* fmt, va_list args) {
  if (buffer_.bad()) return 0;

  std::span<char> span = buffer_.get_write_span();
  if (span.empty()) return buffer_.fail();

  int written = std::vsnprintf(span.data(), span.size(), fmt, args);

  if (written < 0 || static_cast<std::size_t>(written) >= span.size()) {
    return buffer_.fail();  // Overflow or format error
  }

  if (!escaped) {
    buffer_.commit(static_cast<std::size_t>(written));
    return static_cast<std::size_t>(written);
  }

  std::size_t L = written;
  std::size_t E = 0;

  // 3. First pass: Count extra characters needed for escaping
  for (std::size_t i = 0; i < L; ++i) {
    uint8_t c = span[i];
    if (c == '"' || c == '\\' || c == '\b' || c == '\f' || c == '\n' || c == '\r' || c == '\t') {
      E += 1;
    } else if (c <= 0x1F) {
      E += 5;  // Needs \u00XX
    }
  }

  // 4. Second pass: Backwards in-place expansion!
  if (E > 0) {
    if (L + E > span.size()) return buffer_.fail();

    std::size_t read_idx = L - 1;
    std::size_t write_idx = L + E - 1;

    while (true) {
      uint8_t c = span[read_idx];
      if (c == '"' || c == '\\' || c == '\b' || c == '\f' || c == '\n' || c == '\r' || c == '\t') {
        switch (c) {
          case '"':
            span[write_idx--] = '"';
            break;
          case '\\':
            span[write_idx--] = '\\';
            break;
          case '\b':
            span[write_idx--] = 'b';
            break;
          case '\f':
            span[write_idx--] = 'f';
            break;
          case '\n':
            span[write_idx--] = 'n';
            break;
          case '\r':
            span[write_idx--] = 'r';
            break;
          case '\t':
            span[write_idx--] = 't';
            break;
        }
        span[write_idx--] = '\\';
      } else if (c <= 0x1F) {
        char hex[7];
        std::snprintf(hex, sizeof(hex), "\\u%04x", c);
        for (int j = 5; j >= 0; --j) span[write_idx--] = hex[j];
      } else {
        span[write_idx--] = c;
      }
      if (read_idx == 0) break;
      read_idx--;
    }
  }

  // 5. Commit the final length and close the quote
  buffer_.commit(L + E);
  return L + E;
}

size_t Printer::operator()(const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  size_t written = vprint(escaped_, fmt, args);
  va_end(args);
  return written;
}

size_t Printer::write_raw(const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  size_t written = vprint(false, fmt, args);
  va_end(args);
  return written;
}

size_t Printer::printq(Buffer& buffer, const char* fmt, ...) {
  Printer p(buffer);
  va_list args;
  va_start(args, fmt);
  size_t written = p.vprint(true, fmt, args);
  va_end(args);
  return written;
}

size_t Printer::printx(Buffer& buffer, const char* fmt, ...) {
  Printer p(buffer);
  va_list args;
  va_start(args, fmt);
  size_t written = p.vprint(false, fmt, args);
  va_end(args);
  return written;
}

size_t Printer::print_utctime(Buffer& buffer, time_t time) {
  struct tm timeinfo;
#if defined(_WIN32) || defined(_WIN64)
  if (gmtime_s(&timeinfo, &time) != 0) return 0;
#else
  if (gmtime_r(&time, &timeinfo) == NULL) return 0;
#endif
  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &timeinfo);
  return buffer.write(buf);
}

}  // namespace sjson
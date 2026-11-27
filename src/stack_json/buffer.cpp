#include "stack_json/buffer.hpp"

#include <cstdio>
#include <cstring>

namespace sjson {

std::span<char> Buffer::get_write_span() {
  return {};
}
void Buffer::commit(std::size_t /*count*/) {
}

size_t Buffer::write_escaped(std::string_view str) {
  const size_t before = length();

  // Fast path: If no character needs escaping, write quotes and content in one operation
  bool needs_escaping = false;
  for (char ch : str) {
    uint8_t c = static_cast<uint8_t>(ch);
    if (c == '"' || c == '\\' || c <= 0x1F) {
      needs_escaping = true;
      break;
    }
  }

  if (!needs_escaping) {
    std::span<char> span = get_write_span();
    std::size_t total = str.size() + 2;
    if (total <= span.size()) {
      span[0] = '"';
      if (!str.empty()) {
        std::memcpy(span.data() + 1, str.data(), str.size());
      }
      span[total - 1] = '"';
      commit(total);
      return total;
    }
  }

  write("\"");  // Open quote

  std::size_t start = 0;
  for (std::size_t i = 0; i < str.size(); ++i) {
    // Cast to uint8_t to prevent signed char traps with UTF-8 high bytes
    uint8_t c = static_cast<uint8_t>(str[i]);

    // Escape only quotes, backslashes, and ASCII control chars (0x00 - 0x1F)
    // UTF-8 characters (like 0xC2) are > 0x1F and pass through safely!
    if (c == '"' || c == '\\' || c <= 0x1F) {
      // Flush the "safe" characters we've scanned so far
      if (i > start) {
        write(str.substr(start, i - start));
      }

      // Write the appropriate escape sequence
      switch (c) {
        case '"':
          write("\\\"");
          break;
        case '\\':
          write("\\\\");
          break;
        case '\b':
          write("\\b");
          break;
        case '\f':
          write("\\f");
          break;
        case '\n':
          write("\\n");
          break;
        case '\r':
          write("\\r");
          break;
        case '\t':
          write("\\t");
          break;
        default: {
          // Hex encode remaining control chars (e.g., \u001B for Escape)
          char hex_buf[7];
          std::snprintf(hex_buf, sizeof(hex_buf), "\\u%04x", static_cast<unsigned char>(c));
          write(std::string_view(hex_buf, 6));
          break;
        }
      }

      start = i + 1;  // Move the start pointer past the escaped character
    }
  }

  // Flush any remaining safe characters
  if (start < str.size()) {
    write(str.substr(start));
  }

  write("\"");  // Close quote
  return bad() ? 0 : length() - before;
}
}  // namespace sjson

#include "stack_json/pretty_buffer.hpp"

bool sjson::PrettyBuffer::write_indent() {
  for (uint8_t i = 0; i < depth_ * indent_size_; ++i) {
    if (dest_.write(" ") == 0) return false;
  }
  return true;
}

size_t sjson::PrettyBuffer::write(std::string_view str) {
  if (bad() || dest_.bad()) return fail();
  const size_t before = dest_.length();
  std::size_t start = 0;

  for (std::size_t i = 0; i < str.size(); ++i) {
    char c = str[i];

    // If we are inside a string, ignore all structural characters
    if (in_string_) {
      if (escape_next_) {
        escape_next_ = false;
      } else if (c == '\\') {
        escape_next_ = true;
      } else if (c == '"') {
        in_string_ = false;
      }
      continue;
    }

    // If we hit a structural character, format it!
    if (c == '{' || c == '[' || c == '}' || c == ']' || c == ',' || c == ':' || c == '"') {
      // Flush whatever non-structural characters we've accumulated so far (like numbers)
      if (i > start) {
        if (dest_.write(str.substr(start, i - start)) == 0) return fail();
      }
      start = i + 1;

      if (c == '"') {
        in_string_ = true;
        if (dest_.write("\"") == 0) return fail();
      } else if (c == '{' || c == '[') {
        if (dest_.write(c == '{' ? "{\n" : "[\n") == 0) return fail();
        depth_++;
        if (!write_indent()) return fail();
      } else if (c == '}' || c == ']') {
        if (dest_.write("\n") == 0) return fail();
        if (depth_ > 0) depth_--;
        if (!write_indent()) return fail();
        if (dest_.write(c == '}' ? "}" : "]") == 0) return fail();
      } else if (c == ',') {
        if (dest_.write(",\n") == 0) return fail();
        if (!write_indent()) return fail();
      } else {
        // c == ':'
        if (dest_.write(": ") == 0) return fail();  // Add that nice space after the colon
      }
    }
  }

  // Flush the remaining chunk
  if (start < str.size()) {
    if (dest_.write(str.substr(start)) == 0) return fail();
  }
  return length() - before;
}

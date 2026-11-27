#include <charconv>

#include "stack_json/parse.hpp"
#include "stack_json/path.hpp"

namespace sjson {

static inline constexpr bool is_json_whitespace(char c) {
  return c == ' ' || c == '\n' || c == '\r' || c == '\t';
}

static inline constexpr bool is_primitive_delim(char c) {
  switch (c) {
    case ' ':
    case '\t':
    case '\n':
    case '\r':
    case ',':
    case '}':
    case ']':
    case '{':
    case '[':
      return true;
    default:
      return false;
  }
}

// Scans ahead over balanced '{...}' or '[...]' structural blocks, skipping quotes/escapes.
static std::size_t find_structural_end(std::string_view text) {
  const char* ptr = text.data();
  const char* end_ptr = ptr + text.size();
  int depth = 0;
  while (ptr < end_ptr) {
    char c = *ptr++;
    if (c == '"') {
      while (ptr < end_ptr) {
        char sc = *ptr++;
        if (sc == '\\') {
          if (ptr < end_ptr) ptr++;
        } else if (sc == '"') {
          break;
        }
      }
    } else if (c == '{' || c == '[') {
      depth++;
    } else if (c == '}' || c == ']') {
      if (--depth == 0) {
        break;
      }
    }
  }
  return static_cast<std::size_t>(ptr - text.data());
}

void coerce_value(std::string_view raw_val, bool is_null, bool& target) {
  if (is_null) {
    target = false;
    return;
  }
  target = (raw_val == "true" || raw_val == "1");
}

template <typename IntT>
static void coerce_int(std::string_view raw_val, bool is_null, IntT& target) {
  if (is_null) {
    target = IntT{0};
    return;
  }
  std::from_chars(raw_val.data(), raw_val.data() + raw_val.size(), target);
}

void coerce_value(std::string_view raw_val, bool is_null, int& target) {
  coerce_int(raw_val, is_null, target);
}
void coerce_value(std::string_view raw_val, bool is_null, unsigned int& target) {
  coerce_int(raw_val, is_null, target);
}
void coerce_value(std::string_view raw_val, bool is_null, long long& target) {
  coerce_int(raw_val, is_null, target);
}
void coerce_value(std::string_view raw_val, bool is_null, unsigned long long& target) {
  coerce_int(raw_val, is_null, target);
}

void coerce_value(std::string_view raw_val, bool is_null, float& target) {
  if (is_null) {
    target = 0.0f;
    return;
  }
  std::from_chars(raw_val.data(), raw_val.data() + raw_val.size(), target);
}

void coerce_value(std::string_view raw_val, bool is_null, double& target) {
  if (is_null) {
    target = 0.0;
    return;
  }
  std::from_chars(raw_val.data(), raw_val.data() + raw_val.size(), target);
}

void coerce_value(std::string_view raw_val, bool is_null, std::string_view& target) {
  if (is_null) {
    target = {};
    return;
  }
  target = raw_val;
}

void coerce_value(std::string_view raw_val, bool is_null, std::span<char>& target) {
  if (is_null) {
    target = {};
    return;
  }
  std::size_t decoded_len = decode_json_string(raw_val, target);
  target = target.subspan(0, decoded_len);
}

void coerce_value(std::string_view raw_val, bool is_null, std::string& target) {
  if (is_null) {
    target.clear();
    return;
  }
  target.resize(raw_val.size());
  std::size_t decoded_len = decode_json_string(raw_val, std::span<char>(target));
  target.resize(decoded_len);
}

void DynamicNodeBase::assign(const PathBase&, std::string_view raw_val, bool is_string,
                             bool is_null) {
  is_set_ = true;
  is_null_ = is_null;
  raw_val_ = raw_val;
  is_string_ = is_string;
  iter_state_ = raw_val_;
  iter_started_ = false;
}

bool DynamicNodeBase::next_array_token(std::string_view& token_out, bool& is_str) {
  while (!iter_state_.empty() &&
         (is_json_whitespace(iter_state_.front()) || iter_state_.front() == ',')) {
    iter_state_.remove_prefix(1);
  }
  if (iter_state_.empty() || iter_state_.front() == ']') return false;

  is_str = false;
  std::size_t end = 0;

  if (iter_state_.front() == '"') {
    is_str = true;
    end = 1;
    while (end < iter_state_.size()) {
      if (iter_state_[end] == '\\') {
        end++;
        if (end < iter_state_.size()) end++;
      } else if (iter_state_[end] == '"') {
        end++;
        break;
      } else {
        end++;
      }
    }
  } else if (iter_state_.front() == '{' || iter_state_.front() == '[') {
    end = find_structural_end(iter_state_);
  } else {
    while (end < iter_state_.size() && !is_primitive_delim(iter_state_[end])) {
      end++;
    }
  }

  std::string_view token = iter_state_.substr(0, end);
  iter_state_.remove_prefix(end);

  if (is_str && token.size() >= 2) {
    token = token.substr(1, token.size() - 2);
  }
  token_out = token;
  return true;
}

bool DynamicNodeBase::next_value(std::string_view& val_to_parse, bool& val_is_null) {
  if (!is_set_) return false;

  if (!raw_val_.empty() && raw_val_.front() == '[') {
    if (!iter_started_) {
      iter_state_ = raw_val_.substr(1);
      iter_started_ = true;
    }
    bool is_str_token = false;
    if (!next_array_token(val_to_parse, is_str_token)) return false;
    val_is_null = !is_str_token && (val_to_parse == "null");
  } else {
    if (iter_started_) return false;
    iter_started_ = true;
    val_to_parse = raw_val_;
    val_is_null = is_null_;
  }
  return true;
}

static bool parse_hex4(std::string_view input, std::size_t pos, uint16_t& out) {
  if (pos + 4 > input.size()) return false;
  uint16_t val = 0;
  for (std::size_t j = 0; j < 4; ++j) {
    char hc = input[pos + j];
    val <<= 4;
    if (hc >= '0' && hc <= '9')
      val |= static_cast<uint16_t>(hc - '0');
    else if (hc >= 'a' && hc <= 'f')
      val |= static_cast<uint16_t>(hc - 'a' + 10);
    else if (hc >= 'A' && hc <= 'F')
      val |= static_cast<uint16_t>(hc - 'A' + 10);
    else
      return false;
  }
  out = val;
  return true;
}

std::size_t decode_json_string(std::string_view input, std::span<char> out_buffer) {
  std::size_t out_idx = 0;
  for (std::size_t i = 0; i < input.size() && out_idx < out_buffer.size(); ++i) {
    if (input[i] == '\\' && i + 1 < input.size()) {
      i++;  // Skip the slash
      switch (input[i]) {
        case '"':
          out_buffer[out_idx++] = '"';
          break;
        case '\\':
          out_buffer[out_idx++] = '\\';
          break;
        case 'n':
          out_buffer[out_idx++] = '\n';
          break;
        case 'r':
          out_buffer[out_idx++] = '\r';
          break;
        case 't':
          out_buffer[out_idx++] = '\t';
          break;
        case 'b':
          out_buffer[out_idx++] = '\b';
          break;
        case 'f':
          out_buffer[out_idx++] = '\f';
          break;
        case 'u': {
          uint16_t unit = 0;
          if (parse_hex4(input, i + 1, unit)) {
            i += 4;  // Consume the 4 hex chars
            uint32_t codepoint = unit;

            // UTF-16 surrogate pair handling (0xD800-0xDBFF followed by \uDC00-\uDFFF)
            if (unit >= 0xD800 && unit <= 0xDBFF) {
              uint16_t low = 0;
              if (i + 6 < input.size() && input[i + 1] == '\\' && input[i + 2] == 'u' &&
                  parse_hex4(input, i + 3, low) && low >= 0xDC00 && low <= 0xDFFF) {
                codepoint = 0x10000u + ((static_cast<uint32_t>(unit - 0xD800u) << 10) |
                                        static_cast<uint32_t>(low - 0xDC00u));
                i += 6;  // Consume \uXXXX for the low surrogate
              } else {
                codepoint = 0xFFFDu;  // Unpaired high surrogate -> U+FFFD
              }
            } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
              codepoint = 0xFFFDu;  // Unpaired low surrogate -> U+FFFD
            }

            // 1-byte ASCII (0x0000 - 0x007F)
            if (codepoint <= 0x7F) {
              if (out_idx < out_buffer.size()) out_buffer[out_idx++] = static_cast<char>(codepoint);
            }
            // 2-byte UTF-8 (0x0080 - 0x07FF)
            else if (codepoint <= 0x07FF) {
              if (out_idx + 1 < out_buffer.size()) {
                out_buffer[out_idx++] = static_cast<char>(0xC0 | ((codepoint >> 6) & 0x1F));
                out_buffer[out_idx++] = static_cast<char>(0x80 | (codepoint & 0x3F));
              }
            }
            // 3-byte UTF-8 (0x0800 - 0xFFFF)
            else if (codepoint <= 0xFFFF) {
              if (out_idx + 2 < out_buffer.size()) {
                out_buffer[out_idx++] = static_cast<char>(0xE0 | ((codepoint >> 12) & 0x0F));
                out_buffer[out_idx++] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
                out_buffer[out_idx++] = static_cast<char>(0x80 | (codepoint & 0x3F));
              }
            }
            // 4-byte UTF-8 (0x10000 - 0x10FFFF)
            else {
              if (out_idx + 3 < out_buffer.size()) {
                out_buffer[out_idx++] = static_cast<char>(0xF0 | ((codepoint >> 18) & 0x07));
                out_buffer[out_idx++] = static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F));
                out_buffer[out_idx++] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
                out_buffer[out_idx++] = static_cast<char>(0x80 | (codepoint & 0x3F));
              }
            }
            break;
          }
          // Fallback if invalid hex or out of bounds
          out_buffer[out_idx++] = 'u';
          break;
        }
        default:
          out_buffer[out_idx++] = input[i];
          break;
      }
    } else {
      out_buffer[out_idx++] = input[i];
    }
  }
  return out_idx;
}

void parse_json_nodes(std::string_view json, std::span<ParseNodeBase*> nodes,
                      std::span<std::string_view> path_stack) {
  for (auto* n : nodes) n->reset();
  std::size_t depth = 0;
  std::string_view current_key;
  std::size_t i = 0;

  auto skip_ws_and_comments = [&]() {
    while (i < json.size()) {
      if (is_json_whitespace(json[i])) {
        i++;
      } else if (json[i] == '/' && i + 1 < json.size()) {
        if (json[i + 1] == '/') {
          i += 2;
          while (i < json.size() && json[i] != '\n') i++;
        } else if (json[i + 1] == '*') {
          i += 2;
          while (i + 1 < json.size() && !(json[i] == '*' && json[i + 1] == '/')) {
            i++;
          }
          i += 2;
        } else {
          break;
        }
      } else {
        break;
      }
    }
  };

  // Peek-ahead lambda to capture full objects/arrays for DynamicNodes
  auto capture_structural_value = [&]() {
    if (depth >= path_stack.size()) return;
    path_stack[depth] = current_key;
    PathBase current_path(path_stack.data(), depth + 1);

    bool needs_capture = false;
    ParseNodeBase* catch_all = nullptr;
    for (auto* n : nodes) {
      if (n->is_catch_all()) {
        if (!current_key.empty()) catch_all = n;
      } else if (n->path().matches_exact(current_path)) {
        needs_capture = true;
      }
    }

    if (!needs_capture && !catch_all) return;

    std::size_t block_len = find_structural_end(json.substr(i));
    std::string_view block = json.substr(i, block_len);
    if (needs_capture) {
      for (auto* n : nodes) {
        if (!n->is_catch_all() && n->path().matches_exact(current_path)) {
          n->assign(current_path, block, false, false);
        }
      }
    } else if (catch_all) {
      catch_all->assign(current_path, block, false, false);
    }
  };

  // Assign value to matching node or catch-all binding
  auto assign_value = [&](std::string_view val, bool is_string, bool is_null) {
    if (depth < path_stack.size()) {
      path_stack[depth] = current_key;
      PathBase current_path(path_stack.data(), depth + 1);
      bool matched = false;
      ParseNodeBase* catch_all = nullptr;
      for (auto* n : nodes) {
        if (n->is_catch_all()) {
          if (!current_key.empty()) catch_all = n;
        } else if (n->path().matches_exact(current_path)) {
          n->assign(current_path, val, is_string, is_null);
          matched = true;
          break;
        }
      }
      if (!matched && catch_all) {
        catch_all->assign(current_path, val, is_string, is_null);
      }
    }
    current_key = "";
  };

  while (i < json.size()) {
    skip_ws_and_comments();
    if (i >= json.size()) break;

    char c = json[i];

    if (c == '{') {
      capture_structural_value();
      if (!current_key.empty()) {
        if (depth < path_stack.size()) {
          path_stack[depth] = current_key;
        }
        depth++;
        current_key = "";
      }
      i++;
    } else if (c == '[') {
      capture_structural_value();
      current_key = "";  // Isolate array contents from parent key
      i++;
    } else if (c == '}') {
      if (depth > 0) depth--;
      i++;
    } else if (c == ',' || c == ':' || c == ']') {
      // Safe structural skip: absorbs trailing commas and structural delimiters
      i++;
    } else if (c == '"') {
      i++;
      std::size_t start = i;
      while (i < json.size() && json[i] != '"') {
        if (json[i] == '\\') i++;
        i++;
      }
      std::string_view str_val = json.substr(start, i - start);
      if (i < json.size()) i++;

      if (i >= json.size() || json[i] != ':') {
        skip_ws_and_comments();
      }

      if (i < json.size() && json[i] == ':') {
        current_key = str_val;
        i++;
      } else {
        assign_value(str_val, true, false);
      }
    } else {
      // Primitive value (number, true, false, null)
      std::size_t start = i;
      while (i < json.size() && !is_primitive_delim(json[i])) {
        i++;
      }
      std::string_view prim_val = json.substr(start, i - start);
      assign_value(prim_val, false, prim_val == "null");
    }
  }
}

}  // namespace sjson

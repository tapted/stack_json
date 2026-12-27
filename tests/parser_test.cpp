#include <climits>
#include <cstdint>
#include <gtest/gtest.h>
#include <ranges>
#include <string>
#include <vector>

#include "stack_json/generate.hpp"
#include "stack_json/parse.hpp"

using namespace sjson;

TEST(ParserTest, LightSensorPayload) {
  std::string_view json =
      R"({"state": "ON", "brightness": "50", "color": {"r": 100, "g": 30, "b": 10}})";

  // Set some defaults
  std::string_view state = "OFF";
  int brightness = 0;
  uint8_t r = 0, g = 0, b = 0;

  auto color = path("color");

  // Notice we auto-convert the string "50" into the int brightness!
  auto parser = json_parser(bind("state", state),            //
                            bind("brightness", brightness),  //
                            bind(color("g"), g),             //
                            bind(color("r"), r),             //  order doesn't matter
                            bind(color("b"), b));

  parser.parse(json);

  EXPECT_EQ(state, "ON");
  EXPECT_EQ(brightness, 50);
  EXPECT_EQ(r, 100);
  EXPECT_EQ(g, 30);
  EXPECT_EQ(b, 10);

  // We can also check if the node at index 1 ("brightness") was present in the JSON
  EXPECT_TRUE(parser.template was_set<1>());
}

TEST(ParserTest, RawStringViewBinding) {
  // Contains an escaped newline and escaped quotes
  std::string_view json = R"({"text": "Line1\nLine2", "quote": "\"Hello\""})";

  std::string_view text, quote;

  auto parser = json_parser(bind("text", text),  //
                            bind("quote", quote));

  parser.parse(json);

  // The string views point at the raw JSON, so the slashes are still there
  EXPECT_EQ(text, "Line1\\nLine2");
  EXPECT_EQ(quote, "\\\"Hello\\\"");
}

TEST(ParserTest, AutoDecodeSpanBinding) {
  std::string_view json = R"({"text": "Line1\nLine2", "quote": "\"Hello\""})";

  // Allocate stack buffers for our strings
  char text_buf[32];
  char quote_buf[32];

  // Create full-capacity spans
  std::span<char> text_span(text_buf);
  std::span<char> quote_span(quote_buf);

  auto parser = json_parser(bind("text", text_span),  //
                            bind("quote", quote_span));

  parser.parse(json);

  // StackJson resized our spans to the exact decoded length!
  EXPECT_EQ(text_span.size(), 11);
  EXPECT_EQ(quote_span.size(), 7);

  // The data is fully un-escaped
  EXPECT_EQ(std::string_view(text_span.data(), text_span.size()), "Line1\nLine2");
  EXPECT_EQ(std::string_view(quote_span.data(), quote_span.size()), "\"Hello\"");
}

TEST(ParserTest, StdStringBinding) {
  std::string_view json = R"({
        "device_id": "espuck_beta_01",
        "description": "Board with\ttabs and \"quotes\""
    })";

  std::string device_id;
  std::string description;

  auto parser = json_parser(bind("device_id", device_id),  //
                            bind("description", description));

  parser.parse(json);

  // Extracted and fully decoded straight to the heap, safely and efficiently
  EXPECT_EQ(device_id, "espuck_beta_01");
  EXPECT_EQ(description, "Board with\ttabs and \"quotes\"");
}

TEST(ParserTest, StdStringNullBehavior) {
  std::string_view json = R"({"message": null})";

  std::string message = "Previous State";

  auto parser = json_parser(bind("message", message));

  parser.parse(json);

  // Because we implemented the `target_ = TargetT{};` reset for nulls,
  // a bound std::string will correctly be cleared to an empty string!
  EXPECT_TRUE(parser.template was_set<0>());
  EXPECT_EQ(message, "");
  EXPECT_TRUE(message.empty());
}

TEST(ParserTest, PrimitiveNullBehavior) {
  std::string_view json = R"({
        "temperature": null,
        "is_active": null,
        "label": null
    })";

  // Initialize with valid, non-zero data to prove they get overwritten
  int temperature = 22;
  bool is_active = true;
  std::string_view label = "Living Room";

  auto parser = json_parser(bind("temperature", temperature),  //
                            bind("is_active", is_active),      //
                            bind("label", label));

  parser.parse(json);

  // All of these should be reset to their default-constructed state
  EXPECT_TRUE(parser.template was_set<0>());
  EXPECT_EQ(temperature, 0);

  EXPECT_TRUE(parser.template was_set<1>());
  EXPECT_EQ(is_active, false);

  EXPECT_TRUE(parser.template was_set<2>());
  EXPECT_TRUE(label.empty());  // std::string_view default constructs to empty
}

TEST(ParserTest, ExplicitNullTracking) {
  // Case 1: Key exists, value is null
  std::string_view json1 = R"({"brightness": null})";

  int brightness = 100;
  auto brightness_node = bind("brightness", brightness);
  auto parser = json_parser(brightness_node);

  parser.parse(json1);

  EXPECT_TRUE(parser.was_set<0>());        // Found the key
  EXPECT_TRUE(parser.was_null<0>());       // It was explicit null
  EXPECT_EQ(brightness, 0);                // Target reset
  EXPECT_TRUE(brightness_node.is_null());  // Node reports null
  EXPECT_TRUE(brightness_node.is_set());   // Node reports set (value is null)

  // Case 2: Key does not exist at all
  std::string_view json2 = R"({"other": "value"})";

  brightness = 100;  // Reset to non-zero

  parser.parse(json2);

  EXPECT_FALSE(parser.was_set<0>());        // Key missing
  EXPECT_FALSE(parser.was_null<0>());       // Not null (key just didn't exist)
  EXPECT_EQ(brightness, 100);               // Value remains unchanged from previous parse
  EXPECT_FALSE(brightness_node.is_null());  // Node reports not null
  EXPECT_FALSE(brightness_node.is_set());   // Node reports not set
}

TEST(ParserTest, UnicodeHexDecoding) {
  // Tests \u00B0 (Degree symbol) which encodes to 2-byte UTF-8: 0xC2 0xB0
  // Tests \u2713 (Checkmark) which encodes to 3-byte UTF-8: 0xE2 0x9C 0x93
  std::string_view json = R"({
        "temp_unit": "24\u00B0C",
        "status": "Done \u2713"
    })";

  std::string temp_unit, status;

  auto parser = json_parser(bind("temp_unit", temp_unit),  //
                            bind("status", status));

  parser.parse(json);

  EXPECT_EQ(temp_unit, "24°C");
  EXPECT_EQ(status, "Done ✓");
}

TEST(ParserTest, TrailingCommasAndArrays) {
  // This JSON is technically invalid under strict RFC 8259:
  // 1. Trailing comma in the array
  // 2. Trailing comma in the object
  std::string_view json = R"({
        "temperature": 22,
        "history": [1, 2, 3,],
        "active": true,
    })";

  int temperature = 0;
  bool active = false;

  auto parser = json_parser(bind("temperature", temperature),  //
                            bind("active", active));

  parser.parse(json);

  // The parser successfully routes around the structural chaos
  EXPECT_TRUE(parser.was_set<0>());
  EXPECT_EQ(temperature, 22);

  EXPECT_TRUE(parser.was_set<1>());
  EXPECT_EQ(active, true);
}

TEST(ParserTest, CommentsAndJSONC) {
  std::string_view json = R"(
        {
            // The main configuration for the device
            "hostname": "espuck_01", /* Do not change this over OTA */
            "port": 8080 // Webserver port
        }
    )";

  std::string_view hostname;
  int port = 0;

  auto parser = json_parser(bind("hostname", hostname),  //
                            bind("port", port));

  parser.parse(json);

  EXPECT_TRUE(parser.was_set<0>());
  EXPECT_EQ(hostname, "espuck_01");

  EXPECT_TRUE(parser.was_set<1>());
  EXPECT_EQ(port, 8080);
}

TEST(ParserTest, OtaManifest) {
  std::string json = R"({
  "dongley": {
    "version": "46eccbf-46eccbf-r2",
    "image": "dongley.bin"
  }
})";

  std::string proj = "dongley";
  std::string new_version, image;

  // auto forbidden = path(std::string("dongley"));  // Can't bind to a temporary string.
  auto project = path(proj);
  auto parser = json_parser(bind(project("version"), new_version), bind(project("image"), image));
  parser.parse(json);

  EXPECT_STREQ(new_version.c_str(), "46eccbf-46eccbf-r2");
  EXPECT_STREQ(image.c_str(), "dongley.bin");
}

TEST(ParserTest, DynamicNodeVariantExtraction) {
  std::string_view json = R"({
        "dongley": {
            "version": "11",
            "image": "foo.bin"
        },
        "empty_val": null
    })";

  auto project = path("dongley");
  auto version = bind(project("version"));
  auto image = bind(project("image"));
  auto empty_val = bind("empty_val");
  auto not_set = bind("not_set");

  auto parser = json_parser(version, image, empty_val, not_set);
  parser.parse(json);

  // 1. State Tracking
  EXPECT_TRUE(image.is_set());
  EXPECT_FALSE(image.is_null());

  EXPECT_TRUE(empty_val.is_set());
  EXPECT_TRUE(empty_val.is_null());

  EXPECT_FALSE(not_set.is_set());
  EXPECT_FALSE(not_set.is_null());

  // 2. Extraction & Auto-Coercion
  int ver = 0;
  EXPECT_TRUE(version >> ver);
  EXPECT_EQ(ver, 11);

  std::string img;
  EXPECT_TRUE(image >> img);
  EXPECT_EQ(img, "foo.bin");

  // 3. Failed Extractions
  std::string fallback = "default";
  EXPECT_FALSE(not_set >> fallback);
  EXPECT_EQ(fallback, "default");  // Target remains untouched if not set
}

TEST(ParserTest, DynamicNodeSubParsing) {
  std::string_view json = R"({
        "dongley": {
            "info": {
                "name": "Dongley Project",
                "tags": 42
            }
        }
    })";

  auto info = bind(path("dongley", "info"));
  auto parser = json_parser(info);
  parser.parse(json);

  EXPECT_TRUE(info.is_set());

  std::string name;
  int tags = 0;

  // Spin up a sub-parser directly on the node's captured string block
  bool parsed = info.parse(bind("name", name), bind("tags", tags));

  EXPECT_TRUE(parsed);
  EXPECT_EQ(name, "Dongley Project");
  EXPECT_EQ(tags, 42);
}

TEST(ParserTest, DynamicNodeArrayIteration) {
  std::string_view json = R"({
        "tags": ["a", "b", "c"],
        "numbers": [10, 20, 30]
    })";

  auto tags = bind("tags");
  auto numbers = bind("numbers");
  auto parser = json_parser(tags, numbers);
  parser.parse(json);

  // Iterate strings
  std::vector<std::string> tag_results;
  std::string t;
  while (tags >> t) {
    tag_results.push_back(t);
  }
  ASSERT_EQ(tag_results.size(), 3);
  EXPECT_EQ(tag_results[0], "a");
  EXPECT_EQ(tag_results[1], "b");
  EXPECT_EQ(tag_results[2], "c");

  // Iterate ints
  std::vector<int> num_results;
  int n;
  while (numbers >> n) {
    num_results.push_back(n);
  }
  ASSERT_EQ(num_results.size(), 3);
  EXPECT_EQ(num_results[0], 10);
  EXPECT_EQ(num_results[1], 20);
  EXPECT_EQ(num_results[2], 30);
}

TEST(ParserTest, DynamicNodeObjectArrayIteration) {
  std::string_view json = R"({
        "sensors": [
            {"id": "temp", "val": 22.5},
            {"id": "hum", "val": 55.0}
        ]
    })";

  auto sensors = bind("sensors");
  auto parser = json_parser(sensors);
  parser.parse(json);

  std::vector<std::string> ids;
  std::vector<float> vals;

  // By extracting into a string_view, we grab the raw text of each array element!
  std::string_view obj_str;
  while (sensors >> obj_str) {
    std::string id;
    float val = 0;

    // Sub-parse the individual array element
    auto sub_parser = json_parser(bind("id", id), bind("val", val));
    sub_parser.parse(obj_str);

    ids.push_back(id);
    vals.push_back(val);
  }

  ASSERT_EQ(ids.size(), 2);
  EXPECT_EQ(ids[0], "temp");
  EXPECT_EQ(ids[1], "hum");
  EXPECT_FLOAT_EQ(vals[0], 22.5f);
  EXPECT_FLOAT_EQ(vals[1], 55.0f);
}

TEST(ParserTest, UnknownKeyIterationCallback) {
  std::string_view json = R"({
      "known": 42,
      "unknown_str": "hello",
      "unknown_arr": [1, 2, 3]
  })";

  int known_val = 0;
  std::vector<std::string> discovered_keys;
  std::vector<std::string> discovered_vals;
  std::vector<int> discovered_array_values;

  // Simply drop a lambda as the very first argument!
  auto parser = json_parser(
      [&](const sjson::PathBase& path, sjson::DynamicNodeBase& node) {
        // Grab the leaf key name
        discovered_keys.push_back(std::string(path.back()));
        discovered_vals.push_back(std::string(node.raw()));
        if (node.is_array()) {
          int v;
          while (node >> v) discovered_array_values.push_back(v);
        }
      },
      sjson::bind("known", known_val));

  parser.parse(json);

  // The explicitly bound target works
  EXPECT_EQ(known_val, 42);

  // The callback caught the rest!
  ASSERT_EQ(discovered_keys.size(), 2);
  EXPECT_EQ(discovered_keys[0], "unknown_str");
  EXPECT_EQ(discovered_vals[0], "hello");

  EXPECT_EQ(discovered_keys[1], "unknown_arr");
  EXPECT_EQ(discovered_vals[1], "[1, 2, 3]");
  EXPECT_EQ(discovered_array_values, std::vector<int>({1, 2, 3}));
}

TEST(ParserTest, AllScalarDataTypesAndNulls) {
  std::string_view json = R"({
    "b_true": true,
    "b_one": "1",
    "b_false": false,
    "c": 65,
    "sc": -42,
    "uc": 250,
    "s": -12345,
    "us": 65000,
    "i": -1000000,
    "ui": 4000000000,
    "l": -2000000,
    "ul": 3000000000,
    "ll": -9000000000000,
    "ull": 18000000000000000000,
    "f": -1.5,
    "d": 3.14159265358979
  })";

  bool b_true = false, b_one = false, b_false = true;
  char c = 0;
  signed char sc = 0;
  unsigned char uc = 0;
  short s = 0;
  unsigned short us = 0;
  int i = 0;
  unsigned int ui = 0;
  long l = 0;
  unsigned long ul = 0;
  long long ll = 0;
  unsigned long long ull = 0;
  float f = 0.0f;
  double d = 0.0;

  auto parser = json_parser(
      bind("b_true", b_true), bind("b_one", b_one), bind("b_false", b_false), bind("c", c),
      bind("sc", sc), bind("uc", uc), bind("s", s), bind("us", us), bind("i", i), bind("ui", ui),
      bind("l", l), bind("ul", ul), bind("ll", ll), bind("ull", ull), bind("f", f), bind("d", d));
  parser.parse(json);

  EXPECT_TRUE(b_true);
  EXPECT_TRUE(b_one);
  EXPECT_FALSE(b_false);
  EXPECT_EQ(c, 65);
  EXPECT_EQ(sc, -42);
  EXPECT_EQ(uc, 250);
  EXPECT_EQ(s, -12345);
  EXPECT_EQ(us, 65000);
  EXPECT_EQ(i, -1000000);
  EXPECT_EQ(ui, 4000000000u);
  EXPECT_EQ(l, -2000000L);
  EXPECT_EQ(ul, 3000000000UL);
  EXPECT_EQ(ll, -9000000000000LL);
  EXPECT_EQ(ull, 18000000000000000000ULL);
  EXPECT_FLOAT_EQ(f, -1.5f);
  EXPECT_DOUBLE_EQ(d, 3.14159265358979);

  // Null resets for float, double, unsigned/64-bit ints, and span<char>
  char span_buf[8] = "abc";
  std::span<char> sp(span_buf);
  auto null_parser = json_parser(bind("ui", ui), bind("ll", ll), bind("ull", ull), bind("f", f),
                                 bind("d", d), bind("sp", sp));
  null_parser.parse(R"({"ui":null,"ll":null,"ull":null,"f":null,"d":null,"sp":null})");
  EXPECT_EQ(ui, 0u);
  EXPECT_EQ(ll, 0LL);
  EXPECT_EQ(ull, 0ULL);
  EXPECT_FLOAT_EQ(f, 0.0f);
  EXPECT_DOUBLE_EQ(d, 0.0);
  EXPECT_TRUE(sp.empty());
}

TEST(ParserTest, DynamicNodeTypePredicatesAsAndEdgeCases) {
  std::string_view json = R"({
    "str": "hello",
    "num": 42,
    "b_t": true,
    "b_f": false,
    "arr": [1, null, "a\"b\\c", [10, 20], {"k": "v\"}\\x"}],
    "empty_arr": [],
    "obj": {"a": 1},
    "nil": null
  })";

  auto n_str = bind("str");
  auto n_num = bind("num");
  auto n_bt = bind("b_t");
  auto n_bf = bind("b_f");
  auto n_arr = bind("arr");
  auto n_empty_arr = bind("empty_arr");
  auto n_obj = bind("obj");
  auto n_nil = bind("nil");
  auto n_missing = bind("missing");

  auto parser = json_parser(n_str, n_num, n_bt, n_bf, n_arr, n_empty_arr, n_obj, n_nil, n_missing);
  parser.parse(json);

  EXPECT_TRUE(n_str.is_string());
  EXPECT_FALSE(n_str.is_number());
  EXPECT_FALSE(n_str.is_boolean());
  EXPECT_FALSE(n_str.is_array());
  EXPECT_FALSE(n_str.is_object());

  EXPECT_TRUE(n_num.is_number());
  EXPECT_FALSE(n_num.is_string());
  EXPECT_EQ(n_num.as<int>(), 42);
  EXPECT_EQ(n_num.as<int>(), 42);  // Idempotent
  // First >> extracts scalar; second >> returns false
  int first_val = 0;
  EXPECT_TRUE(n_num >> first_val);
  EXPECT_EQ(first_val, 42);
  int again = 99;
  EXPECT_FALSE(n_num >> again);
  EXPECT_EQ(again, 99);

  EXPECT_TRUE(n_bt.is_boolean());
  EXPECT_TRUE(n_bf.is_boolean());
  EXPECT_FALSE(n_bt.is_number());
  EXPECT_TRUE(n_bt.as<bool>());
  EXPECT_FALSE(n_bf.as<bool>());

  EXPECT_TRUE(n_arr.is_array());
  EXPECT_FALSE(n_arr.is_number());

  EXPECT_TRUE(n_obj.is_object());
  EXPECT_FALSE(n_obj.is_number());

  EXPECT_TRUE(n_nil.is_null());
  EXPECT_FALSE(n_nil.is_number());
  int dummy = 0;
  EXPECT_FALSE(n_nil.parse(bind("a", dummy)));
  EXPECT_FALSE(n_missing.parse(bind("a", dummy)));
  EXPECT_FALSE(n_missing.is_number());
  EXPECT_EQ(n_missing.as<std::string>(), "");

  // Empty string DynamicNode: covers !raw_val_.empty() false in is_array/is_object/next_value
  {
    auto empty_str = bind("e");
    json_parser(empty_str).parse(R"({"e":""})");
    EXPECT_TRUE(empty_str.is_set());
    EXPECT_TRUE(empty_str.is_string());
    EXPECT_FALSE(empty_str.is_array());
    EXPECT_FALSE(empty_str.is_object());
    std::string out = "prev";
    EXPECT_TRUE(empty_str >> out);
    EXPECT_EQ(out, "");
  }

  // Empty array yields nothing
  int elem = 0;
  EXPECT_FALSE(n_empty_arr >> elem);

  // Mixed array iteration: int, null, escaped string, nested array, nested object with escapes
  int first = 0;
  EXPECT_TRUE(n_arr >> first);
  EXPECT_EQ(first, 1);

  int second = 123;
  EXPECT_TRUE(n_arr >> second);
  EXPECT_EQ(second, 0);  // null coerced to 0

  std::string third;
  EXPECT_TRUE(n_arr >> third);
  EXPECT_EQ(third, R"(a"b\c)");

  std::string_view fourth;
  EXPECT_TRUE(n_arr >> fourth);
  EXPECT_EQ(fourth, "[10, 20]");

  std::string_view fifth;
  EXPECT_TRUE(n_arr >> fifth);
  EXPECT_EQ(fifth, R"({"k": "v\"}\\x"})");

  EXPECT_FALSE(n_arr >> fifth);
}

TEST(ParserTest, DecodeJsonStringAllEscapesAndTruncation) {
  // All standard escapes + unknown escape '\/' + lowercase/uppercase \uXXXX (1, 2, 3 byte)
  // + invalid hex (< '0', between '9' and 'A', > 'f') + truncated \u + trailing backslash
  std::string_view raw = R"(\"\\\n\r\t\b\f\/\u0041\u00b0\u2713\u00!0\u00:0\u00g0\u00GZ\u12)";
  char buf[96];
  std::size_t n = decode_json_string(raw, buf);
  std::string_view decoded(buf, n);
  EXPECT_EQ(decoded, "\"\\\n\r\t\b\f/A°✓u00!0u00:0u00g0u00GZu12");

  // Trailing single backslash
  char buf2[16];
  std::size_t n2 = decode_json_string("abc\\", buf2);
  EXPECT_EQ(std::string_view(buf2, n2), "abc\\");

  // Buffer too small for 2-byte and 3-byte UTF-8 \uXXXX sequences
  char tiny1[1];
  EXPECT_EQ(decode_json_string(R"(\u00B0)", tiny1), 0u);  // needs 2 bytes
  char tiny2[2];
  EXPECT_EQ(decode_json_string(R"(\u2713)", tiny2), 0u);  // needs 3 bytes
  EXPECT_EQ(decode_json_string(R"(\u0041)", std::span<char>{}), 0u);
}

TEST(ParserTest, CommentsWhitespaceDepthOverflowAndMalformedEdgeCases) {
  // Empty and whitespace-only JSON (spaces, tabs, CR, LF)
  int x = 5;
  auto p = json_parser(bind("x", x));
  p.parse("");
  EXPECT_FALSE(p.was_set<0>());
  p.parse(" \t\r\n ");
  EXPECT_FALSE(p.was_set<0>());

  // Comments: // without trailing newline, /* unterminated, stray /
  {
    int a = 0;
    auto pc = json_parser(bind("a", a));
    pc.parse(R"({"a": 7} // trailing comment without newline)");
    EXPECT_EQ(a, 7);

    int b = 0;
    auto pc2 = json_parser(bind("b", b));
    pc2.parse(R"({"b": 9} /* unterminated block comment)");
    EXPECT_EQ(b, 9);

    int c = 0;
    auto pc3 = json_parser(bind("c", c));
    pc3.parse(R"({"c": 11 /})");  // stray '/' hits else break in skip_ws_and_comments
    EXPECT_EQ(c, 11);
  }

  // Deeply nested JSON exceeding path_stack depth (depth >= path_stack.size())
  {
    int leaf = 0;
    auto pd = json_parser(bind("leaf", leaf));  // MaxDepth == 1
    pd.parse(R"({"d1":{"d2":{"d3":[1,2],"v":99}},"leaf":42})");
    EXPECT_EQ(leaf, 42);
  }

  // Escaped key/value, extra closing '}', primitive at EOF, unterminated string
  {
    std::string_view v;
    auto pe = json_parser(bind(R"(a\"b)", v));
    pe.parse(R"({"a\"b":"c\"d\\e"}}})");
    EXPECT_EQ(v, R"(c\"d\\e)");

    int num = 0;
    auto pf = json_parser(bind("n", num));
    pf.parse(R"({"n":123)");
    EXPECT_EQ(num, 123);

    std::string_view u;
    auto pu = json_parser(bind("u", u));
    pu.parse(R"({"u":"unterminated)");
    EXPECT_EQ(u, "unterminated");
  }

  // Explicit bind_unknown with unknown nested object and array + array with unterminated string
  {
    std::vector<std::string> keys;
    std::vector<std::string> raws;
    auto pu = json_parser(bind_unknown([&](const PathBase& path, DynamicNodeBase& node) {
      keys.push_back(std::string(path.back()));
      raws.push_back(std::string(node.raw()));
    }));
    pu.parse(R"({"obj":{"inner":1},"arr":["ok","unterminated\})");
    EXPECT_GE(keys.size(), 2u);
    EXPECT_EQ(keys[0], "obj");
    EXPECT_EQ(raws[0], R"({"inner":1})");
  }

  // DynamicNode array with unterminated string / trailing backslash, unclosed arrays, and EOF
  // tokens
  {
    auto arr = bind("a");
    auto pa = json_parser(arr);
    pa.parse(R"({"a":["x\"y","unterm\})");
    std::string_view tok;
    EXPECT_TRUE(arr >> tok);
    EXPECT_EQ(tok, R"(x\"y)");
    EXPECT_TRUE(arr >> tok);

    // Unclosed array with trailing whitespace (iter_state_.empty())
    pa.parse(R"({"a":[1, 2   )");
    int v = 0;
    EXPECT_TRUE(arr >> v);
    EXPECT_EQ(v, 1);
    EXPECT_TRUE(arr >> v);
    EXPECT_EQ(v, 2);
    EXPECT_FALSE(arr >> v);

    // Unclosed array with single trailing backslash at EOF
    pa.parse(R"({"a":["abc\)");
    EXPECT_TRUE(arr >> tok);

    // Unclosed array with single quote at EOF (token.size() < 2)
    pa.parse(R"({"a":[")");
    EXPECT_TRUE(arr >> tok);

    // Unclosed array with primitive at EOF
    pa.parse(R"({"a":[123)");
    EXPECT_TRUE(arr >> v);
    EXPECT_EQ(v, 123);

    // Unclosed object inside find_structural_end with trailing backslash at EOF
    auto obj = bind("o");
    json_parser(obj).parse(R"({"o":{"k":"x\)");
    EXPECT_TRUE(obj.is_set());
  }

  // Primitive delimiters (\t, \r, {, [), stray ':', block comment with '*', trailing '/' at EOF,
  // and catch-all coexisting with a structural DynamicNode match
  {
    int a = 0, b = 0, c = 0, d = 0;
    auto pdel = json_parser(bind("a", a), bind("b", b), bind("c", c), bind("d", d));
    pdel.parse("{\"a\"::1\t,\"b\":2\r,/* a * b */\"c\":3{},\"d\":4[]}/");
    EXPECT_EQ(a, 1);
    EXPECT_EQ(b, 2);
    EXPECT_EQ(c, 3);
    EXPECT_EQ(d, 4);

    auto obj = bind("obj");
    int unknown_count = 0;
    auto pmix = json_parser([&](const PathBase&, DynamicNodeBase&) { unknown_count++; }, obj);
    pmix.parse(R"({"obj":{"x":1},"other":2})");
    EXPECT_TRUE(obj.is_set());
    EXPECT_EQ(obj.raw(), R"({"x":1})");
    EXPECT_GE(unknown_count, 1);

    // Also verify DynamicNodeBase::parse() works with an lvalue node
    auto inner_x = bind("x");
    EXPECT_TRUE(obj.parse(inner_x));
    EXPECT_TRUE(inner_x.is_set());
    EXPECT_EQ(inner_x.as<int>(), 1);
  }
}

TEST(ParserTest, NestedBindDoesNotFalseMatchParent) {
  std::string name = "initial";
  int count = 99;
  auto p = json_parser(bind(path("device", "name"), name), bind(path("device", "count"), count));

  // Empty parent object must NOT trigger child bindings
  p.parse(R"({"device":{}})");
  EXPECT_FALSE(p.was_set<0>());
  EXPECT_FALSE(p.was_set<1>());
  EXPECT_EQ(name, "initial");
  EXPECT_EQ(count, 99);

  // Parent key as scalar or null must NOT trigger child bindings
  p.parse(R"({"device":"not_an_object"})");
  EXPECT_FALSE(p.was_set<0>());
  EXPECT_EQ(name, "initial");

  p.parse(R"({"device":null})");
  EXPECT_FALSE(p.was_set<0>());
  EXPECT_FALSE(p.was_null<0>());
  EXPECT_EQ(name, "initial");
}

TEST(ParserTest, DynamicArrayEmptyStringAndQuotedNull) {
  auto arr = bind("arr");
  json_parser(arr).parse(R"({"arr":["a","","null",null,"b"]})");

  std::vector<std::string> items;
  std::string s = "sentinel";
  while (arr >> s) {
    items.push_back(s);
    s = "sentinel";
  }

  ASSERT_EQ(items.size(), 5u);
  EXPECT_EQ(items[0], "a");
  EXPECT_EQ(items[1], "");
  EXPECT_EQ(items[2], "null");  // Quoted "null" is a string, not JSON null
  EXPECT_EQ(items[3], "");      // Bare null resets target string to empty
  EXPECT_EQ(items[4], "b");
}

TEST(ParserTest, InvalidCoercionPreservesNarrowTargetsAndStringViewKeys) {
  uint8_t u8 = 77;
  int16_t i16 = -55;
  int i32 = 123;
  std::string_view k_u8 = "u8";
  std::string k_i16 = "i16";
  auto dyn_key = bind(k_u8);

  auto p = json_parser(bind(k_u8, u8), bind(k_i16, i16), bind("i32", i32));
  p.parse(R"({"u8":"abc","i16":"xyz","i32":"nope"})");
  EXPECT_EQ(u8, 77);
  EXPECT_EQ(i16, -55);
  EXPECT_EQ(i32, 123);

  json_parser(dyn_key).parse(R"({"u8":"ok"})");
  EXPECT_EQ(dyn_key.as<std::string>(), "ok");
}

TEST(ParserTest, UnicodeSurrogatePairDecoding) {
  std::string emoji, clef, bounds, mixed;
  auto p = json_parser(bind("emoji", emoji), bind("clef", clef), bind("bounds", bounds),
                       bind("mixed", mixed));
  p.parse(
      R"({"emoji":"\uD83D\uDE00","clef":"\uD834\uDD1E","bounds":"\uD800\uDC00\uDBFF\uDFFF","mixed":"Hi \u00B0 \uD83D\uDE00!"})");

  // U+1F600 (Grinning Face): F0 9F 98 80
  EXPECT_EQ(emoji, "\xF0\x9F\x98\x80");
  // U+1D11E (Musical Symbol G Clef): F0 9D 84 9E
  EXPECT_EQ(clef, "\xF0\x9D\x84\x9E");
  // U+10000 (F0 90 80 80) + U+10FFFF (F4 8F BF BF)
  EXPECT_EQ(bounds, "\xF0\x90\x80\x80\xF4\x8F\xBF\xBF");
  EXPECT_EQ(mixed, "Hi \xC2\xB0 \xF0\x9F\x98\x80!");

  // Unpaired / lone surrogates decode to U+FFFD (EF BF BD) without consuming following tokens
  std::string lone_hi_eof, lone_hi_next_u, lone_hi_text, lone_lo;
  auto p2 = json_parser(bind("a", lone_hi_eof), bind("b", lone_hi_next_u), bind("c", lone_hi_text),
                        bind("d", lone_lo));
  p2.parse(R"({"a":"\uD83D","b":"\uD83D\u0041","c":"\uD83Dabc","d":"\uDE00"})");

  EXPECT_EQ(lone_hi_eof, "\xEF\xBF\xBD");
  EXPECT_EQ(lone_hi_next_u,
            "\xEF\xBF\xBD"
            "A");
  EXPECT_EQ(lone_hi_text,
            "\xEF\xBF\xBD"
            "abc");
  EXPECT_EQ(lone_lo, "\xEF\xBF\xBD");

  // Span buffer too small for 4-byte UTF-8 sequence must not write partial bytes
  char tiny[3];
  std::span<char> tiny_span(tiny);
  json_parser(bind("emoji", tiny_span)).parse(R"({"emoji":"\uD83D\uDE00"})");
  EXPECT_EQ(tiny_span.size(), 0u);
}

TEST(ParserTest, DynamicNodeElementsRangeAndTryAsAndBool) {
  static_assert(std::ranges::input_range<DynamicNodeBase::ElementRange<int>>);
  static_assert(std::ranges::view<DynamicNodeBase::ElementRange<int>>);
  static_assert(std::input_iterator<DynamicNodeBase::ElementRange<int>::Iterator>);

  // Default-constructed empty range / iterator
  DynamicNodeBase::ElementRange<int> empty_range;
  EXPECT_TRUE(empty_range.begin() == empty_range.end());
  DynamicNodeBase::ElementRange<int>::Iterator default_it;
  EXPECT_TRUE(default_it == std::default_sentinel);

  // Build JSON into StackBuffer and pass directly to parser.parse(buf)
  StackBuffer<256> buf;
  auto doc = stack_json(node("nums", stack_array(10, 20, 30, 40)),
                        node("empty_arr", stack_array()),
                        node("tags", stack_array("wifi", "ble")),
                        node("count", 42),
                        node("label", "ok"),
                        node("bound", 99),
                        node("nothing", nullptr));
  doc.emit(buf);
  ASSERT_TRUE(static_cast<bool>(buf));

  auto nums = bind("nums");
  auto empty_arr = bind("empty_arr");
  auto tags = bind("tags");
  auto count = bind("count");
  auto label = bind("label");
  auto nothing = bind("nothing");
  auto missing = bind("missing");
  int bound_val = 0;
  auto bound_node = bind("bound", bound_val);
  int bound_missing_val = 0;
  auto bound_missing = bind("absent", bound_missing_val);

  auto parser = json_parser(nums, empty_arr, tags, count, label, nothing, missing, bound_node,
                            bound_missing);
  parser.parse(buf);  // Implicit conversion from StackBuffer to std::string_view

  // explicit operator bool(): true iff set && !null
  EXPECT_TRUE(static_cast<bool>(count));
  EXPECT_TRUE(static_cast<bool>(bound_node));
  EXPECT_EQ(bound_val, 99);
  EXPECT_FALSE(static_cast<bool>(nothing));
  EXPECT_FALSE(static_cast<bool>(missing));
  EXPECT_FALSE(static_cast<bool>(bound_missing));

  // as<T>() and try_as<T>() are const and idempotent
  const DynamicNodeBase& const_count = count;
  EXPECT_EQ(const_count.as<int>(), 42);
  EXPECT_EQ(const_count.as<std::string>(), "42");
  EXPECT_EQ(const_count.try_as<int>(), 42);
  EXPECT_EQ(const_count.try_as<std::string>(), "42");
  EXPECT_EQ(label.try_as(), "ok");
  EXPECT_FALSE(nothing.try_as<int>().has_value());
  EXPECT_FALSE(missing.try_as<int>().has_value());

  // Range-based for over typed elements<int>()
  std::vector<int> collected;
  for (int v : nums.elements<int>()) {
    collected.push_back(v);
  }
  EXPECT_EQ(collected, (std::vector<int>{10, 20, 30, 40}));

  // Default elements() yields std::string_view + post-increment check
  auto tag_range = tags.elements();
  auto it = tag_range.begin();
  ASSERT_FALSE(it == tag_range.end());
  EXPECT_EQ(*it, "wifi");
  it++;
  ASSERT_FALSE(it == tag_range.end());
  EXPECT_EQ(*it, "ble");
  ++it;
  EXPECT_TRUE(it == tag_range.end());

  // C++26 ranges pipeline (std::views::take)
  auto nums2 = bind("nums");
  json_parser(nums2).parse(buf);
  std::vector<int> first_two;
  for (int v : nums2.elements<int>() | std::views::take(2)) {
    first_two.push_back(v);
  }
  EXPECT_EQ(first_two, (std::vector<int>{10, 20}));

  // Empty array and unset node yield 0 elements
  int empty_count = 0;
  for (int v : empty_arr.elements<int>()) {
    (void)v;
    ++empty_count;
  }
  for (int v : missing.elements<int>()) {
    (void)v;
    ++empty_count;
  }
  EXPECT_EQ(empty_count, 0);
}
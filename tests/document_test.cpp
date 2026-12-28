#include <algorithm>
#include <climits>
#include <cstdint>
#include <ctime>
#include <gtest/gtest.h>
#include <list>
#include <ranges>
#include <string>
#include <vector>

#include "stack_json/generate.hpp"

using namespace sjson;

TEST(BufferTest, CStringBehavior) {
  // Capacity for exactly 11 data characters (allocates 12 internally)
  StackBuffer<11> buffer;

  buffer.write("hello");

  // First read
  EXPECT_STREQ(buffer.c_str(), "hello");
  EXPECT_EQ(buffer.view().size(), 5);

  // Write more data (overwriting the previous null terminator)
  buffer.write(" world");

  // Second read
  EXPECT_STREQ(buffer.c_str(), "hello world");  // Fills buffer

  // Try to exceed the MaxSize (should be rejected)
  EXPECT_FALSE(buffer.write("d"));

  // The null terminator should still be exactly at the MaxSize boundary
  EXPECT_STREQ(buffer.c_str(), "hello world");
}

TEST(DocumentTest, DeviceTree) {
  auto tree = stack_json(node(path("name"), "Temperatures"),  //
                         node(path("device", "identifier"), "my_device_id"),
                         node(path("device", "prop", "units"), "degrees"),
                         node(path("device", "prop", "value"), 22));

  StackBuffer<256> buffer;
  tree.emit(buffer);

  EXPECT_EQ(
      buffer.view(),
      R"({"name":"Temperatures","device":{"identifier":"my_device_id","prop":{"units":"degrees","value":22}}})");
}

TEST(DocumentTest, DeviceTreeSugar) {
  auto device = path("device");
  auto prop = device("prop");
  auto tree = stack_json(node("name", "Temperatures"),                //
                         node(device("identifier"), "my_device_id"),  //
                         node(prop("units"), "degrees"),              //
                         node(prop("value"), 22));

  StackBuffer<256> buffer;
  tree.emit(buffer);

  // Same result.
  EXPECT_EQ(
      buffer.view(),
      R"({"name":"Temperatures","device":{"identifier":"my_device_id","prop":{"units":"degrees","value":22}}})");
}

TEST(DocumentTest, ArrayOfPrimitives) {
  auto tree = stack_json(node(path("numbers"), stack_array(1, 2, 3)),
                         node(path("strings"), stack_array("a", "b", "c")));

  StackBuffer<256> buffer;
  tree.emit(buffer);

  EXPECT_EQ(buffer.view(), R"({"numbers":[1,2,3],"strings":["a","b","c"]})");
}

TEST(DocumentTest, ArrayOfObjects) {
  auto tree = stack_json(node(path("users"),                                        //
                              stack_array(stack_json(node(path("id"), 1),           //
                                                     node(path("name"), "Alice")),  //
                                          stack_json(node(path("id"), 2),           //
                                                     node(path("name"), "Bob")))));

  StackBuffer<256> buffer;
  tree.emit(buffer);

  EXPECT_EQ(buffer.view(), R"({"users":[{"id":1,"name":"Alice"},{"id":2,"name":"Bob"}]})");
}

TEST(DocumentTest, NestedArrays) {
  auto tree = stack_json(node(path("matrix"),                 //
                              stack_array(stack_array(1, 0),  //
                                          stack_array(0, 1))));

  StackBuffer<256> buffer;
  tree.emit(buffer);

  EXPECT_EQ(buffer.view(), R"({"matrix":[[1,0],[0,1]]})");
}

TEST(DocumentTest, Escaping) {
  auto tree = stack_json(node(path("text"), "Line 1\nLine 2"),       //
                         node(path("quote"), "He said, \"Hello\""),  //
                         node(path("path"), "C:\\temp\\file.txt"),   //
                         node(path("tabbed"), "Col1\tCol2"));

  StackBuffer<256> buffer;
  tree.emit(buffer);

  EXPECT_EQ(
      buffer.view(),
      R"({"text":"Line 1\nLine 2","quote":"He said, \"Hello\"","path":"C:\\temp\\file.txt","tabbed":"Col1\tCol2"})");
}

TEST(DocumentTest, EscapedKeys) {
  auto tricky_path = path("weird\"key\nname");

  auto tree = stack_json(node(tricky_path, "value"));

  StackBuffer<128> buffer;
  tree.emit(buffer);

  EXPECT_EQ(buffer.view(), R"({"weird\"key\nname":"value"})");
}

TEST(PathTest, PathComposition) {
  auto device = path("device");
  auto device_prop = device("prop");

  // You can append single elements
  auto value_path = device_prop("value");
  EXPECT_EQ(value_path.depth(), 3);
  EXPECT_EQ(value_path.get_element(2), "value");

  // Or append multiple elements at once
  auto deep_path = device("prop", "sensors", "temperature");
  EXPECT_EQ(deep_path.depth(), 4);
  EXPECT_EQ(deep_path.get_element(3), "temperature");
}

TEST(PathTest, StandardCollectionConceptsAndConstexpr) {
  // PathBase models a contiguous, sized, common, random-access, borrowed view
  static_assert(std::ranges::contiguous_range<PathBase>);
  static_assert(std::ranges::sized_range<PathBase>);
  static_assert(std::ranges::common_range<PathBase>);
  static_assert(std::ranges::random_access_range<PathBase>);
  static_assert(std::ranges::borrowed_range<PathBase>);
  static_assert(std::ranges::view<PathBase>);
  static_assert(std::is_trivially_copyable_v<PathBase>);

  // PathView preserves borrowed view concepts
  static_assert(std::ranges::contiguous_range<PathView>);
  static_assert(std::ranges::borrowed_range<PathView>);
  static_assert(std::ranges::view<PathView>);

  // StaticPath models a contiguous, sized, common, random-access owning container
  static_assert(std::ranges::contiguous_range<StaticPath<3>>);
  static_assert(std::ranges::sized_range<StaticPath<3>>);
  static_assert(std::ranges::common_range<StaticPath<3>>);
  static_assert(std::ranges::random_access_range<StaticPath<3>>);
  static_assert(!std::ranges::borrowed_range<StaticPath<3>>);
  static_assert(!std::ranges::view<StaticPath<3>>);
  static_assert(std::is_trivially_copyable_v<StaticPath<3>>);

  // Full constexpr evaluation
  static constexpr StaticPath<3> sp("device", "power", "battery");
  constexpr PathBase pb = sp;
  static_assert(pb.size() == 3);
  static_assert(pb.depth() == 3);
  static_assert(!pb.empty());
  static_assert(pb.front() == "device");
  static_assert(pb.back() == "battery");
  static_assert(pb[1] == "power");
  static_assert(pb.get_element(1) == "power");
  static_assert(pb.first(2).size() == 2);
  static_assert(pb.first(2).back() == "power");
  static_assert(pb.last(2).front() == "power");
  static_assert(pb.subspan(1, 1).front() == "power");
  static_assert(pb.subspan(1).size() == 2);
  static_assert(pb.parent() == pb.first(2));
  static_assert(pb.starts_with(pb.first(2)));
  static_assert(pb.matches_parent(pb.first(2)));
  static_assert(pb.matches_exact(sp));
  static_assert(pb == sp);
  static_assert(sp == pb);
  static_assert(pb.first(2) < pb);
  static_assert((pb <=> sp) == std::strong_ordering::equal);

  constexpr PathBase empty_pb;
  static_assert(empty_pb.empty());
  static_assert(empty_pb.size() == 0);
  static_assert(empty_pb.parent().empty());
  static_assert(empty_pb.begin() == empty_pb.end());

  SUCCEED();
}

TEST(PathTest, PathBaseCollectionOperations) {
  // Empty PathBase
  PathBase empty_path;
  EXPECT_TRUE(empty_path.empty());
  EXPECT_EQ(empty_path.size(), 0u);
  EXPECT_EQ(empty_path.depth(), 0u);
  EXPECT_EQ(empty_path.data(), nullptr);
  EXPECT_EQ(empty_path.begin(), empty_path.end());
  EXPECT_EQ(empty_path.cbegin(), empty_path.cend());
  EXPECT_EQ(empty_path.rbegin(), empty_path.rend());
  EXPECT_EQ(empty_path.crbegin(), empty_path.crend());
  EXPECT_TRUE(empty_path.first(0).empty());
  EXPECT_TRUE(empty_path.last(0).empty());
  EXPECT_TRUE(empty_path.subspan(0).empty());
  EXPECT_TRUE(empty_path.subspan(0, 0).empty());

  // Construction from std::span and implicit conversion to std::span
  constexpr std::array<std::string_view, 4> segs = {"a", "b", "c", "d"};
  PathBase p(std::span<const std::string_view>{segs});
  EXPECT_FALSE(p.empty());
  EXPECT_EQ(p.size(), 4u);
  EXPECT_EQ(p.depth(), 4u);
  EXPECT_EQ(p.data(), segs.data());
  EXPECT_EQ(p.front(), "a");
  EXPECT_EQ(p.back(), "d");
  EXPECT_EQ(p[0], "a");
  EXPECT_EQ(p[2], "c");
  EXPECT_EQ(p.get_element(3), "d");

  std::span<const std::string_view> as_span(p);
  EXPECT_EQ(as_span.size(), 4u);
  EXPECT_EQ(as_span.back(), "d");

  // Forward iteration (range-for, begin/end, cbegin/cend)
  std::vector<std::string_view> forward;
  for (std::string_view seg : p) {
    forward.push_back(seg);
  }
  EXPECT_EQ(forward, (std::vector<std::string_view>{"a", "b", "c", "d"}));
  EXPECT_TRUE(std::equal(p.cbegin(), p.cend(), segs.begin(), segs.end()));

  // Reverse iteration (rbegin/rend, crbegin/crend)
  std::vector<std::string_view> reversed(p.rbegin(), p.rend());
  EXPECT_EQ(reversed, (std::vector<std::string_view>{"d", "c", "b", "a"}));
  std::vector<std::string_view> creversed(p.crbegin(), p.crend());
  EXPECT_EQ(creversed, reversed);

  // Ranges algorithms and view adaptors
  EXPECT_TRUE(std::ranges::equal(p, segs));
  auto dropped = p | std::views::drop(1) | std::views::take(2);
  std::vector<std::string_view> mid(dropped.begin(), dropped.end());
  EXPECT_EQ(mid, (std::vector<std::string_view>{"b", "c"}));

  auto rev_view = p | std::views::reverse;
  std::vector<std::string_view> rev_vec(rev_view.begin(), rev_view.end());
  EXPECT_EQ(rev_vec, reversed);

  // Subviews: first, last, subspan, parent
  EXPECT_EQ(p.first(2), path("a", "b"));
  EXPECT_EQ(p.last(2), path("c", "d"));
  EXPECT_EQ(p.subspan(1, 2), path("b", "c"));
  EXPECT_EQ(p.subspan(2), path("c", "d"));
  EXPECT_TRUE(p.subspan(4).empty());
  EXPECT_EQ(p.parent(), path("a", "b", "c"));
  EXPECT_TRUE(empty_path.parent().empty());
  EXPECT_TRUE(p.starts_with(path("a", "b")));
  EXPECT_FALSE(p.starts_with(path("a", "x")));

  // PathView inherits collection operations
  PathView pv(p, 2);
  EXPECT_EQ(pv.size(), 2u);
  EXPECT_EQ(pv.front(), "a");
  EXPECT_EQ(pv.back(), "b");
  EXPECT_EQ(pv, p.first(2));
}

TEST(PathTest, ComparisonsAndMatching) {
  auto p_ab = path("a", "b");
  auto p_ab2 = path("a", "b");
  auto p_ac = path("a", "c");
  auto p_abc = path("a", "b", "c");
  auto p_b = path("b");

  PathBase pb_ab = p_ab;
  PathBase pb_ac = p_ac;
  PathBase pb_abc = p_abc;
  PathBase pb_b = p_b;
  PathBase pb_empty;

  // Equality across PathBase and StaticPath combinations
  EXPECT_EQ(pb_ab, pb_ab);
  EXPECT_EQ(pb_ab, p_ab2);
  EXPECT_EQ(p_ab, pb_ab);
  EXPECT_EQ(p_ab, p_ab2);
  EXPECT_NE(pb_ab, pb_ac);
  EXPECT_NE(pb_ab, pb_abc);
  EXPECT_NE(p_ab, p_abc);
  EXPECT_NE(p_ab, p_ac);

  // Three-way ordering: segment comparison and prefix length tie-breaking
  EXPECT_LT(pb_empty, pb_ab);
  EXPECT_LT(pb_ab, pb_abc);
  EXPECT_GT(pb_abc, pb_ab);
  EXPECT_LT(pb_ab, pb_ac);
  EXPECT_LT(pb_abc, pb_ac);
  EXPECT_LT(pb_ac, pb_b);
  EXPECT_LE(pb_ab, pb_ab);
  EXPECT_GE(pb_ab, pb_ab);
  EXPECT_EQ(pb_ab <=> p_ab2, std::strong_ordering::equal);
  EXPECT_EQ(p_ab <=> p_ac, std::strong_ordering::less);
  EXPECT_EQ(p_abc <=> p_ab, std::strong_ordering::greater);

  // matches_parent / matches_exact
  EXPECT_TRUE(pb_abc.matches_parent(pb_empty));
  EXPECT_TRUE(pb_abc.matches_parent(pb_ab));
  EXPECT_TRUE(pb_abc.matches_parent(pb_abc));
  EXPECT_FALSE(pb_ab.matches_parent(pb_abc));
  EXPECT_FALSE(pb_abc.matches_parent(pb_ac));
  EXPECT_TRUE(p_abc.matches_parent(pb_ab));
  EXPECT_TRUE(p_ab.matches_exact(pb_ab));
  EXPECT_FALSE(p_ab.matches_exact(pb_abc));
}

TEST(PathTest, StaticPathCollectionOperations) {
  auto sp = path("device", "sensors", "temp");
  EXPECT_FALSE(sp.empty());
  EXPECT_EQ(sp.size(), 3u);
  EXPECT_EQ(sp.depth(), 3u);
  EXPECT_EQ(sp.front(), "device");
  EXPECT_EQ(sp.back(), "temp");
  EXPECT_EQ(sp[1], "sensors");
  EXPECT_EQ(sp.data()[0], "device");

  std::vector<std::string_view> fwd(sp.begin(), sp.end());
  EXPECT_EQ(fwd, (std::vector<std::string_view>{"device", "sensors", "temp"}));
  std::vector<std::string_view> cfwd(sp.cbegin(), sp.cend());
  EXPECT_EQ(cfwd, fwd);

  std::vector<std::string_view> rev(sp.rbegin(), sp.rend());
  EXPECT_EQ(rev, (std::vector<std::string_view>{"temp", "sensors", "device"}));
  std::vector<std::string_view> crev(sp.crbegin(), sp.crend());
  EXPECT_EQ(crev, rev);

  EXPECT_EQ(sp.first(2), path("device", "sensors"));
  EXPECT_EQ(sp.last(1), path("temp"));
  EXPECT_EQ(sp.subspan(1, 1), path("sensors"));
  EXPECT_EQ(sp.subspan(1), path("sensors", "temp"));
  EXPECT_EQ(sp.parent(), path("device", "sensors"));
  EXPECT_TRUE(sp.starts_with(path("device")));
  EXPECT_FALSE(sp.starts_with(path("other")));

  StaticPath<0> empty_sp;
  EXPECT_TRUE(empty_sp.empty());
  EXPECT_EQ(empty_sp.size(), 0u);
  EXPECT_TRUE(empty_sp.parent().empty());
  EXPECT_EQ(empty_sp.begin(), empty_sp.end());
}

TEST(BufferTest, StandardCollectionObserversAndBool) {
  static_assert(std::ranges::contiguous_range<StackBuffer<32>>);
  static_assert(std::ranges::sized_range<StackBuffer<32>>);
  static_assert(StackBuffer<32>::capacity() == 32u);

  StackBuffer<16> buf;
  Buffer& base = buf;
  EXPECT_TRUE(buf.empty());
  EXPECT_EQ(buf.size(), 0u);
  EXPECT_TRUE(base.empty());
  EXPECT_EQ(base.size(), 0u);
  EXPECT_TRUE(static_cast<bool>(buf));
  EXPECT_TRUE(static_cast<bool>(base));

  buf.write("hello");
  EXPECT_FALSE(buf.empty());
  EXPECT_EQ(buf.size(), 5u);
  EXPECT_FALSE(base.empty());
  EXPECT_EQ(base.size(), 5u);
  EXPECT_EQ(std::string_view(buf.data(), buf.size()), "hello");
  EXPECT_EQ(std::string(buf.begin(), buf.end()), "hello");
  EXPECT_EQ(std::string(buf.cbegin(), buf.cend()), "hello");

  std::string_view sv = buf;
  EXPECT_EQ(sv, "hello");

  // Overflow sets bad() -> operator bool() becomes false
  buf.write("0123456789abcdef");
  EXPECT_FALSE(static_cast<bool>(buf));
  EXPECT_FALSE(static_cast<bool>(base));

  buf.clear();
  EXPECT_TRUE(buf.empty());
  EXPECT_EQ(buf.size(), 0u);
  EXPECT_TRUE(static_cast<bool>(buf));
}

TEST(DocumentTest, SugarSyntax) {
  auto device = path("device");
  auto device_prop = device("prop");

  auto tree = stack_json(node(path("name"), "Temperatures"),          //
                         node(device("identifier"), "my_device_id"),  //
                         node(device_prop("units"), "degrees"),       //
                         node(device_prop("value"), 22));

  StackBuffer<256> buffer;
  tree.emit(buffer);

  EXPECT_EQ(
      buffer.view(),
      R"({"name":"Temperatures","device":{"identifier":"my_device_id","prop":{"units":"degrees","value":22}}})");
}

TEST(DocumentTest, BooleanValues) {
  auto tree = stack_json(node(path("is_active"), true),  //
                         node(path("has_errors"), false));

  StackBuffer<128> buffer;
  tree.emit(buffer);

  EXPECT_EQ(buffer.view(), R"({"is_active":true,"has_errors":false})");
}

TEST(DocumentTest, NullValues) {
  auto tree = stack_json(
      // C++ nullptr translates perfectly to JSON null
      node(path("pending_command"), nullptr),  //
      node(path("calibration_data"), nullptr));

  StackBuffer<128> buffer;
  tree.emit(buffer);

  EXPECT_EQ(buffer.view(), R"({"pending_command":null,"calibration_data":null})");
}

TEST(DocumentTest, MixedDeviceState) {
  auto device = path("device");

  // A realistic payload mixing all our implemented types
  auto tree = stack_json(node(device("name"), "espuck_node_01"),  //
                         node(device("online"), true),            //
                         node(device("battery_level"), 98),       //
                         node(device("signal_strength"), -55.5),  //
                         node(device("last_error"), nullptr),
                         node(device("features"), stack_array("touch", "ble", "wifi")));

  StackBuffer<256> buffer;
  tree.emit(buffer);

  EXPECT_EQ(
      buffer.view(),
      R"({"device":{"name":"espuck_node_01","online":true,"battery_level":98,"signal_strength":-55.5,"last_error":null,"features":["touch","ble","wifi"]}})");
}

TEST(DocumentTest, SpanArrayOptions) {
  // Simulating your Select Entity configuration
  const char* const raw_options[] = {"Auto", "Heat", "Cool", "Off"};
  std::span<const char* const> options(raw_options);

  auto tree = stack_json(node(path("name"), "Thermostat Mode"),  //
                         node(path("options"), span_array(options)));

  StackBuffer<256> buffer;
  tree.emit(buffer);

  EXPECT_EQ(buffer.view(), R"({"name":"Thermostat Mode","options":["Auto","Heat","Cool","Off"]})");
}

TEST(DocumentTest, SpanArrayNumbers) {
  // Bonus: It automatically works for any type write_json_value supports!
  std::vector<int> temps = {18, 20, 22, 24};
  auto tree = stack_json(node(path("supported_temps"), span_array(temps)));

  StackBuffer<128> buffer;
  tree.emit(buffer);

  EXPECT_EQ(buffer.view(), R"({"supported_temps":[18,20,22,24]})");
}

TEST(DocumentTest, PerfectForwardingReferenceProof) {
  int battery_level = 50;

  // 1. Build the inner document.
  // It captures 'battery_level' by reference.
  auto device_doc = stack_json(node("name", "espuck"),  //
                               node("battery", battery_level));

  // 2. Build the outer document.
  // It captures 'device_doc' by reference! No copies are made.
  auto root_doc = stack_json(node("state_topic", "home/state"),  //
                             node("device", device_doc));

  // 3. Mutate the original variable AFTER the entire document tree is built
  battery_level = 99;

  StackBuffer<256> buffer;
  root_doc.emit(buffer);

  // If perfect forwarding failed (or copied), this would output 50.
  // Because it works, the emission evaluates the live references and outputs 99!
  EXPECT_EQ(buffer.view(),
            R"({"state_topic":"home/state","device":{"name":"espuck","battery":99}})");
}

TEST(DocumentTest, NestedArrayForwarding) {
  // Proving it works for arrays too
  auto wifi_features = stack_array("b", "g", "n");
  auto ble_features = stack_array("mesh", "beacon");

  // Both arrays are captured by reference
  auto capabilities = stack_json(node("wifi", wifi_features),  //
                                 node("bluetooth", ble_features));

  auto root = stack_json(node("capabilities", capabilities));

  StackBuffer<256> buffer;
  root.emit(buffer);

  EXPECT_EQ(buffer.view(),
            R"({"capabilities":{"wifi":["b","g","n"],"bluetooth":["mesh","beacon"]}})");
}

TEST(DocumentTest, DoesNullCharEmitNull) {
  // Proving that a null character in a string is emitted as a JSON null
  const char* null_string = nullptr;
  auto doc = stack_json(node(path("name"), "espuck"),  //
                        node(path("value"), null_string));

  StackBuffer<128> buffer;
  doc.emit(buffer);

  EXPECT_EQ(buffer.view(), R"({"name":"espuck","value":null})");
}

TEST(DocumentTest, NullPathKeyEmitsErrorString) {
  const char* dynamic_key = nullptr;

  // Simulating a scenario where a dynamically generated key is accidentally null
  auto doc = stack_json(node(path("config", dynamic_key), "my_value"));

  StackBuffer<128> buffer;
  doc.emit(buffer);

  // The document safely generates, replacing the null key with the error string
  EXPECT_EQ(buffer.view(), R"({"config":{"null_path_error":"my_value"}})");
}

TEST(FormatTest, PrintfCallbackEscaping) {
  const char* config_identifier = "espuck";
  const char* object_id = "temp_01";

  auto doc = stack_json(
      node("name", "Sensor"),

      // Formats exactly like printf, straight into the OutputBuffer!
      node("unique_id", [&](auto& print) { print("%s_%s", config_identifier, object_id); }),

      // Proving the backwards escape algorithm handles chaotic data
      node("chaotic_topic", [&](auto& print) { print("home/%s\n\"quoted\"", "state"); }),

      node("print_twice", [&](auto& print) {
        print("repeat %s", "me");
        print(" and %s", "again");
      }));

  StackBuffer<256> buffer;
  doc.emit(buffer);

  EXPECT_EQ(
      buffer.view(),
      R"({"name":"Sensor","unique_id":"espuck_temp_01","chaotic_topic":"home/state\n\"quoted\"","print_twice":"repeat me and again"})");
}

TEST(FormatTest, PrinterWriteAndRawMode) {
  // 1. Inside JSON (escaped = true by default): write(string_view) and write(char) escape safely.
  auto doc = stack_json(node("text", [&](auto& print) {
    print.write("a\"b\\c\n");
    print.write('\t');
    print.write("plain");
  }));

  StackBuffer<128> json_buf;
  doc.emit(json_buf);
  EXPECT_EQ(json_buf.view(), R"({"text":"a\"b\\c\n\tplain"})");

  // 2. Outside JSON (escaped = false): both operator() and write() emit raw unescaped bytes.
  StackBuffer<128> raw_buf;
  sjson::Printer raw_printer(raw_buf, /*escaped=*/false);
  raw_printer.write("a\"b\\");
  raw_printer.write('/');
  raw_printer("%s\n", "end");
  EXPECT_EQ(raw_buf.view(), "a\"b\\/end\n");
}

TEST(NodeIfTest, RootKeyCondition) {
  bool is_active = true;
  bool is_hidden = false;

  auto doc = stack_json(node_if(is_active, "status", "online"),  //
                        node_if(is_hidden, "secret", "dont_show"));

  StackBuffer<128> buffer;
  doc.emit(buffer);

  // Only the true condition should be emitted
  EXPECT_EQ(buffer.view(), R"({"status":"online"})");
}

TEST(NodeIfTest, PointerNullCheck) {
  const char* valid_device = "sensor";
  const char* null_device = nullptr;

  auto config = path("config");

  auto doc = stack_json(
      // Using the 2-arg root key overload
      node_if("device_class", valid_device),  //
      node_if("missing_class", null_device),

      // Using the 2-arg path overload
      node_if(config("valid_name"), valid_device),  //
      node_if(config("missing_name"), null_device));

  StackBuffer<256> buffer;
  doc.emit(buffer);

  // Both null pointers should be silently dropped!
  // And thanks to std::move, valid_device correctly prints "sensor" instead of stack garbage
  EXPECT_EQ(buffer.view(), R"({"device_class":"sensor","config":{"valid_name":"sensor"}})");
}

// A stress test specifically for the dangling reference trap!
// We create a helper function that forces the const char* to be passed by value,
// mimicking exactly what caused the bug in the first place.
auto create_test_doc(const char* val1, const char* val2) {
  return stack_json(node_if("key1", val1), node_if("key2", val2));
}

TEST(NodeIfTest, DanglingReferenceTrap) {
  const char* data = "safe_data";

  // Create the document using the helper
  auto doc = create_test_doc(data, nullptr);

  // Allocate some stack variables here to deliberately overwrite
  // any dead stack frames left behind by create_test_doc
  volatile uint32_t garbage[] = {0xDEADBEEF, 0xBADF00D, 1, 2, 3};
  (void)garbage;

  StackBuffer<128> buffer;
  doc.emit(buffer);

  // If the node_if overload hadn't used std::move(val), this would print
  // garbage memory instead of "safe_data".
  EXPECT_EQ(buffer.view(), R"({"key1":"safe_data"})");
}

TEST(StreamArrayTest, TopLevelArray) {
  auto arr = stream_array([&](auto& out) {
    out.emit(10);
    out.emit(20);
    out.emit(30);
  });
  StackBuffer<64> buffer;
  arr.emit(buffer);
  EXPECT_EQ(buffer.view(), "[10,20,30]");
}

TEST(StreamArrayTest, FunctionCallSyntax) {
  auto arr = stream_array([&](auto& out) {
    out("a");
    out("b");
    out("c");
  });
  StackBuffer<64> buffer;
  arr.emit(buffer);
  EXPECT_EQ(buffer.view(), R"(["a","b","c"])");
}

TEST(StreamArrayTest, NestedInObject) {
  auto doc = stack_json(node("device", "puck"),  //
                        node("values", stream_array([&](auto& out) {
                               for (int i = 1; i <= 3; ++i) {
                                 out.emit(i * 10);
                               }
                             })));
  StackBuffer<128> buffer;
  doc.emit(buffer);
  EXPECT_EQ(buffer.view(), R"({"device":"puck","values":[10,20,30]})");
}

TEST(StreamArrayTest, InlineCallbackSyntax) {
  auto doc = stack_json(node("status", "ok"),  //
                        node("items", [&](ArrayEmitter& out) {
                          out.emit("alpha");
                          out.emit("beta");
                        }));
  StackBuffer<128> buffer;
  doc.emit(buffer);
  EXPECT_EQ(buffer.view(), R"({"status":"ok","items":["alpha","beta"]})");
}

TEST(StreamArrayTest, ArrayOfObjects) {
  auto doc = stack_json(node("sensors", stream_array([&](auto& out) {
                               out.emit(stack_json(node("id", 1), node("val", 22.5)));
                               out.emit(stack_json(node("id", 2), node("val", 55.0)));
                             })));
  StackBuffer<128> buffer;
  doc.emit(buffer);
  EXPECT_EQ(buffer.view(), R"({"sensors":[{"id":1,"val":22.5},{"id":2,"val":55}]})");
}

TEST(StreamArrayTest, EarlyTerminationOnBufferFull) {
  StackBuffer<25> small_buffer;  // Fixed small capacity
  int attempted_count = 0;
  auto arr = stream_array([&](auto& out) {
    for (int i = 0; i < 50; ++i) {
      attempted_count++;
      if (!out.emit("long_string_payload")) break;
    }
  });
  arr.emit(small_buffer);
  EXPECT_TRUE(small_buffer.bad());
  EXPECT_LT(attempted_count, 50);
}

TEST(DocumentTest, AllScalarDataTypes) {
  signed char sc = -42;
  unsigned char uc = 250;
  short s = -12345;
  unsigned short us = 65000;
  int i = -1000000;
  unsigned int ui = 4000000000u;
  long l = -2000000L;
  unsigned long ul = 3000000000UL;
  long long ll = -9000000000000LL;
  unsigned long long ull = 18000000000000000000ULL;
  float f = 1.5f;
  double d = -2.25;
  std::string_view sv = "sv_val";
  std::string str = "str_val";
  std::string_view empty_sv = "";

  auto doc = stack_json(node("sc", sc), node("uc", uc), node("s", s), node("us", us), node("i", i),
                        node("ui", ui), node("l", l), node("ul", ul), node("ll", ll),
                        node("ull", ull), node("f", f), node("d", d), node("sv", sv),
                        node("str", str), node("empty", empty_sv));

  StackBuffer<512> buf;
  doc.emit(buf);
  EXPECT_FALSE(buf.bad());
  EXPECT_EQ(
      buf.view(),
      R"({"sc":-42,"uc":250,"s":-12345,"us":65000,"i":-1000000,"ui":4000000000,"l":-2000000,"ul":3000000000,"ll":-9000000000000,"ull":18000000000000000000,"f":1.5,"d":-2.25,"sv":"sv_val","str":"str_val","empty":""})");
}

TEST(DocumentTest, IntegerDigitLengthsAndLimits) {
  // Cover every branch of num_digits_u32 (1..10 digits) and num_digits_u64 (<=32-bit and >32-bit)
  auto doc = stack_json(
      node("d1", 0u), node("d2", 12u), node("d3", 123u), node("d4", 1234u), node("d5", 12345u),
      node("d6", 123456u), node("d7", 1234567u), node("d8", 12345678u), node("d9", 123456789u),
      node("d10", 1234567890u), node("u64_small", 42ULL), node("u64_max", ULLONG_MAX),
      node("i64_min", LLONG_MIN), node("i64_max", LLONG_MAX), node("i32_min", INT_MIN));

  StackBuffer<512> buf;
  doc.emit(buf);
  EXPECT_FALSE(buf.bad());
  EXPECT_EQ(
      buf.view(),
      R"({"d1":0,"d2":12,"d3":123,"d4":1234,"d5":12345,"d6":123456,"d7":1234567,"d8":12345678,"d9":123456789,"d10":1234567890,"u64_small":42,"u64_max":18446744073709551615,"i64_min":-9223372036854775808,"i64_max":9223372036854775807,"i32_min":-2147483648})");
}

TEST(DocumentTest, EmptyContainersAndNestedOmittedSiblings) {
  {
    auto empty_doc = stack_json();
    StackBuffer<16> buf;
    EXPECT_EQ(empty_doc.emit(buf), 2u);
    EXPECT_EQ(buf.view(), "{}");
  }
  {
    std::vector<int> empty_vec;
    auto doc = stack_json(node("a", stack_array()), node("b", span_array(empty_vec)),
                          node("c", stream_array([](auto&) {})));
    StackBuffer<64> buf;
    doc.emit(buf);
    EXPECT_EQ(buf.view(), R"({"a":[],"b":[],"c":[]})");
  }
  {
    // Nested schema with omitted nodes and multiple sibling subtrees
    auto doc = stack_json(node_if(false, path("a", "omitted"), 1), node(path("a", "x"), 10),
                          node(path("b", "y"), 20), node(path("a", "z"), 30));
    StackBuffer<128> buf;
    doc.emit(buf);
    EXPECT_EQ(buf.view(), R"({"a":{"x":10,"z":30},"b":{"y":20}})");
  }
}

TEST(DocumentTest, FlatAndNestedOverflowBranches) {
  auto flat = stack_json(node("aa", 12345), node("bb", 67890u));

  // Test exact StackBuffer capacities for flat object overflow at {, key, :, value, comma, }
  {
    StackBuffer<0> b0;
    EXPECT_EQ(flat.emit(b0), 0u);
    EXPECT_TRUE(b0.bad());
  }
  {
    StackBuffer<2> b2;  // fits '{', fails on key "aa"
    EXPECT_EQ(flat.emit(b2), 0u);
    EXPECT_TRUE(b2.bad());
  }
  {
    StackBuffer<5> b5;  // fits '{"aa"', fails on ':'
    EXPECT_EQ(flat.emit(b5), 0u);
    EXPECT_TRUE(b5.bad());
  }
  {
    StackBuffer<8> b8;  // fits '{"aa":', fails in write_signed (len > span.size())
    EXPECT_EQ(flat.emit(b8), 0u);
    EXPECT_TRUE(b8.bad());
  }
  {
    StackBuffer<11> b11;  // fits '{"aa":12345', fails on ','
    EXPECT_EQ(flat.emit(b11), 0u);
    EXPECT_TRUE(b11.bad());
  }
  {
    StackBuffer<17> b17;  // fits '{"aa":12345,"bb":', fails in write_unsigned (len > span.size())
    EXPECT_EQ(flat.emit(b17), 0u);
    EXPECT_TRUE(b17.bad());
  }
  {
    StackBuffer<22> b22;  // fits everything except closing '}'
    EXPECT_EQ(flat.emit(b22), 0u);
    EXPECT_TRUE(b22.bad());
  }

  // Test write_signed / write_unsigned preserve sticky bad() flag
  {
    StackBuffer<16> bad_buf;
    bad_buf.fail();
    write_json_value(bad_buf, -123);
    write_json_value(bad_buf, 456u);
    write_json_value(bad_buf, -123LL);
    write_json_value(bad_buf, 456ULL);
    EXPECT_TRUE(bad_buf.bad());
  }

  // Test nested object overflow at every structural point in emit_level and emit_json_nodes
  auto nested = stack_json(node(path("a", "x"), 1), node(path("b", "y"), 2));
  // Full output is: {"a":{"x":1},"b":{"y":2}} (25 bytes)
  {
    StackBuffer<0> b;
    EXPECT_EQ(nested.emit(b), 0u);
  }
  {
    StackBuffer<2> b;  // fails on key "a"
    EXPECT_EQ(nested.emit(b), 0u);
  }
  {
    StackBuffer<4> b;  // fits '{"a"', fails on ':'
    EXPECT_EQ(nested.emit(b), 0u);
  }
  {
    StackBuffer<5> b;  // fits '{"a":', fails on inner '{'
    EXPECT_EQ(nested.emit(b), 0u);
  }
  {
    StackBuffer<7> b;  // fits '{"a":{', fails inside recursive emit_level()
    EXPECT_EQ(nested.emit(b), 0u);
  }
  {
    StackBuffer<11> b;  // fits '{"a":{"x":1', fails on inner '}'
    EXPECT_EQ(nested.emit(b), 0u);
  }
  // 64-bit write_signed / write_unsigned overflow (len > span.size())
  {
    StackBuffer<4> b_ll;
    write_json_value(b_ll, -123456789012345LL);
    EXPECT_TRUE(b_ll.bad());

    StackBuffer<4> b_ull;
    write_json_value(b_ull, 123456789012345ULL);
    EXPECT_TRUE(b_ull.bad());
  }
  {
    StackBuffer<12> b;  // fits '{"a":{"x":1}', fails on ','
    EXPECT_EQ(nested.emit(b), 0u);
  }
  {
    StackBuffer<24> b;  // fits everything except outer '}'
    EXPECT_EQ(nested.emit(b), 0u);
  }
}

TEST(BufferTest, BaseDefaultsLastWriteResetAndAllEscapes) {
  // Minimal Buffer subclass that inherits default Buffer::get_write_span() and Buffer::commit()
  class MinimalBuffer : public Buffer {
    std::string out_;
    std::size_t max_;

   public:
    explicit MinimalBuffer(std::size_t max = 256) : max_(max) {}
    size_t write(std::string_view str) override {
      if (bad() || out_.size() + str.size() > max_) return fail();
      out_.append(str);
      return str.size();
    }
    char* head() override { return out_.data() + out_.size(); }
    size_t length() const override { return out_.size(); }
    std::string_view view() const { return out_; }
  };

  MinimalBuffer min_buf;
  EXPECT_TRUE(min_buf.get_write_span().empty());
  min_buf.commit(0);

  // Fast-path fallback (span is empty so write_escaped uses slow path even for plain string)
  EXPECT_EQ(min_buf.write_escaped("plain"), 7u);
  EXPECT_EQ(min_buf.last_write(7), "\"plain\"");

  // All escape sequences + control char + UTF-8 passthrough
  StackBuffer<128> sb;
  std::string all_escapes = "\"\\\b\f\n\r\t";
  all_escapes.push_back('\x1b');
  all_escapes.push_back('\x00');
  all_escapes += "ok\xC2\xB0";  // UTF-8 degree symbol
  EXPECT_GT(sb.write_escaped(all_escapes), 0u);
  EXPECT_EQ(sb.view(), R"("\"\\\b\f\n\r\t\u001b\u0000ok)"
                       "\xC2\xB0\"");

  // Reset and clear_fail
  sb.fail();
  EXPECT_TRUE(sb.bad());
  sb.reset();
  EXPECT_FALSE(sb.bad());
  EXPECT_EQ(sb.length(), 0u);

  // StackBuffer::get_write_span() when full returns empty span
  StackBuffer<4> full_buf;
  EXPECT_EQ(full_buf.write("1234"), 4u);
  EXPECT_TRUE(full_buf.get_write_span().empty());

  // write_escaped overflow at every failure point in slow path
  {
    MinimalBuffer b(0);  // fails on open quote
    EXPECT_EQ(b.write_escaped("a\nb"), 0u);
  }
  {
    MinimalBuffer b(2);  // fits '"', fails on safe prefix "abc"
    EXPECT_EQ(b.write_escaped("abc\nd"), 0u);
  }
  {
    MinimalBuffer b(5);  // fits '"abc', fails on "\\n"
    EXPECT_EQ(b.write_escaped("abc\nd"), 0u);
  }
  {
    MinimalBuffer b(7);  // fits '"abc\n' (6 bytes), fails on tail "def"
    EXPECT_EQ(b.write_escaped("abc\ndef"), 0u);
  }
  {
    MinimalBuffer b(9);  // fits '"abc\ndef' (9 bytes), fails on close quote '"'
    EXPECT_EQ(b.write_escaped("abc\ndef"), 0u);
  }
}

TEST(StreamArrayTest, OkBufferAccessorAndFailureBranches) {
  StackBuffer<8> buf;
  auto arr = stream_array([&](ArrayEmitter& out) {
    EXPECT_TRUE(out.ok());
    EXPECT_EQ(&out.buffer(), &buf);
    EXPECT_TRUE(out.emit(123456));  // "[123456" = 7 bytes
    EXPECT_TRUE(out.ok());
    // Next emit writes ',' (fits at 8 bytes) then 99 (fails)
    EXPECT_FALSE(out.emit(99));
    EXPECT_FALSE(out.ok());
    // Calling emit again when buffer is already bad hits before_element() bad() branch
    EXPECT_FALSE(out.emit(100));
  });
  arr.emit(buf);
  EXPECT_TRUE(buf.bad());

  // Buffer fills right before comma write
  StackBuffer<4> tight_buf;
  auto arr2 = stream_array([&](ArrayEmitter& out) {
    EXPECT_TRUE(out.emit(123));   // "[123" = 4 bytes (full)
    EXPECT_FALSE(out.emit(456));  // comma fails in before_element()
  });
  arr2.emit(tight_buf);
  EXPECT_TRUE(tight_buf.bad());
}

TEST(FormatTest, PrinterMethodsEscapesAndOverflows) {
  // Printer::write_raw, printq, printx, print_utctime
  {
    StackBuffer<128> buf;
    EXPECT_EQ(Printer::printx(buf, "%d ", 42), 3u);
    EXPECT_EQ(Printer::printq(buf, "a\"b\\c\bd\fe\nf\rg\th\x01"), 28u);
    EXPECT_EQ(buf.view(), R"(42 a\"b\\c\bd\fe\nf\rg\th\u0001)");
  }
  {
    StackBuffer<64> buf;
    Printer p(buf);
    EXPECT_EQ(p.write_raw("raw:%d", 7), 5u);
    EXPECT_EQ(buf.view(), "raw:7");
  }
  {
    StackBuffer<64> buf;
    EXPECT_GT(Printer::print_utctime(buf, static_cast<time_t>(0)), 0u);
    EXPECT_EQ(buf.view(), "1970-01-01T00:00:00Z");
  }
  {
    // Out-of-range time_t fails gmtime_s on Windows (returns 0 safely)
    StackBuffer<64> buf;
    size_t res = Printer::print_utctime(buf, static_cast<time_t>(-100000000000LL));
    EXPECT_EQ(res, 0u);
  }

  // vprint when buffer is already bad
  {
    StackBuffer<16> buf;
    buf.fail();
    EXPECT_EQ(Printer::printx(buf, "abc"), 0u);
  }
  // vprint when get_write_span() is empty
  {
    StackBuffer<2> buf;
    buf.write("ab");
    EXPECT_EQ(Printer::printx(buf, "c"), 0u);
    EXPECT_TRUE(buf.bad());
  }
  // vprint when vsnprintf overflows span
  {
    StackBuffer<4> buf;
    EXPECT_EQ(Printer::printx(buf, "12345"), 0u);
    EXPECT_TRUE(buf.bad());
  }
  // vprint when unescaped fits in span, but escaped expansion (L + E > span.size()) overflows
  {
    StackBuffer<5> buf;
    // "a\nb" is 3 chars (< 5), but with escaping it needs 4 chars; "a\n\nb" is 4 chars (< 5),
    // with escaping needs 6 chars (> 5)
    EXPECT_EQ(Printer::printq(buf, "a\n\nb"), 0u);
    EXPECT_TRUE(buf.bad());
  }

  // Printer::printt generic helper (string, signed, unsigned, float)
  {
    StackBuffer<64> buf;
    EXPECT_GT(Printer::printt(buf, "s="), 0u);
    EXPECT_GT(Printer::printt(buf, -7), 0u);
    EXPECT_GT(Printer::printt(buf, ",u="), 0u);
    EXPECT_GT(Printer::printt(buf, 9u), 0u);
    EXPECT_GT(Printer::printt(buf, ",f="), 0u);
    EXPECT_GT(Printer::printt(buf, 1.5), 0u);
    EXPECT_EQ(buf.view(), "s=-7,u=9,f=1.5");
  }
}

TEST(DocumentTest, CharNonFiniteFloatsStringViewKeysAndBadBufferGuards) {
  // char, NaN, +Inf, -Inf, and std::string_view / std::string root keys
  char ch = 'A';
  double nan_val = std::numeric_limits<double>::quiet_NaN();
  double inf_val = std::numeric_limits<double>::infinity();
  std::string_view sv_key = "sv_k";
  std::string str_key = "str_k";
  const char* opt_ok = "yes";

  auto doc = stack_json(node("c", ch), node("nan", nan_val), node("inf", inf_val),
                        node("ninf", -inf_val), node(sv_key, 1), node(str_key, 2),
                        node_if(true, sv_key, 3), node_if(str_key, opt_ok));
  StackBuffer<256> buf;
  doc.emit(buf);
  EXPECT_FALSE(buf.bad());
  EXPECT_EQ(
      buf.view(),
      R"({"c":65,"nan":null,"inf":null,"ninf":null,"sv_k":1,"str_k":2,"sv_k":3,"str_k":"yes"})");

  // emit() checks bad() at the end and returns 0 even if trailing '}' fit in remaining byte
  auto flat = stack_json(node("aa", 12345), node("bb", 67890u));
  StackBuffer<18> b18;  // 1 byte left after '{"aa":12345,"bb":', write_unsigned fails
  EXPECT_EQ(flat.emit(b18), 0u);
  EXPECT_TRUE(b18.bad());

  // Nested leaf value overflow also returns 0
  auto nested = stack_json(node(path("a", "b"), 123456));
  StackBuffer<13> nb;  // fits '{"a":{"b":', fails on 123456
  EXPECT_EQ(nested.emit(nb), 0u);
  EXPECT_TRUE(nb.bad());
}

TEST(DocumentTest, FixedFloatPrecision) {
  float temp = 22.5f;
  double pi = 3.14159265;
  double nan_val = std::numeric_limits<double>::quiet_NaN();
  double inf_val = std::numeric_limits<double>::infinity();

  auto doc = stack_json(
      node("temp", fixed(temp, 2)), node("pi", fixed(pi, 4)), node("rounded", fixed(22.7, 0)),
      node("neg", fixed(-0.125, 3)), node("nan", fixed(nan_val, 2)), node("inf", fixed(inf_val, 2)),
      node("arr", stack_array(fixed(1.234, 1), fixed(5.678, 2))),
      node("stream", stream_array([](ArrayEmitter& s) { s.emit(fixed(9.876, 1)); })));

  StackBuffer<256> buf;
  doc.emit(buf);
  EXPECT_FALSE(buf.bad());
  EXPECT_EQ(
      buf.view(),
      R"({"temp":22.50,"pi":3.1416,"rounded":23,"neg":-0.125,"nan":null,"inf":null,"arr":[1.2,5.68],"stream":[9.9]})");

  // Verify live reference updates for lvalues wrapped in fixed()
  temp = 19.876f;
  buf.reset();
  doc.emit(buf);
  EXPECT_FALSE(buf.bad());
  EXPECT_NE(buf.view().find(R"("temp":19.88)"), std::string_view::npos);

  // Buffer overflow handling
  StackBuffer<8> small_buf;
  auto small_doc = stack_json(node("v", fixed(123.456, 3)));
  EXPECT_EQ(small_doc.emit(small_buf), 0u);
  EXPECT_TRUE(small_buf.bad());
}

TEST(DocumentTest, RawJsonAndBufferCallback) {
  std::string prebuilt = R"({"nested":true,"count":3})";
  auto doc = stack_json(
      node("raw_obj", raw_json(prebuilt)),
      node("raw_arr", raw_json("[1,2,3]")),
      node("streamed", [](Buffer& b) { b.write(R"({"inline":"ok"})"); }),
      node("list", stack_array(raw_json(R"({"a":1})"), [](Buffer& b) { b.write("42"); })));

  StackBuffer<256> buf;
  doc.emit(buf);
  EXPECT_FALSE(buf.bad());
  EXPECT_EQ(
      buf.view(),
      R"({"raw_obj":{"nested":true,"count":3},"raw_arr":[1,2,3],"streamed":{"inline":"ok"},"list":[{"a":1},42]})");

  // Guardrail: passing a temporary std::string to raw_json() must be rejected at compile time.
  auto check_rvalue = []<typename T>() { return requires(T&& v) { raw_json(std::forward<T>(v)); }; };
  static_assert(!check_rvalue.template operator()<std::string>());
  static_assert(check_rvalue.template operator()<const std::string&>());
  static_assert(check_rvalue.template operator()<std::string_view>());

  // Verify Buffer::write_escaped() emits surrounding double quotes as documented.
  StackBuffer<64> esc_buf;
  EXPECT_EQ(esc_buf.write_escaped("a\"b\nc"), 9u);
  EXPECT_EQ(esc_buf.view(), R"("a\"b\nc")");
}

TEST(DocumentTest, DirectRangeSerialization) {
  std::vector<int> vec = {42, 54};
  const std::vector<int> cvec = {1, 2, 3};
  std::vector<int> empty_vec;
  std::array<int, 2> arr = {7, 8};
  int c_arr[] = {9, 10};
  const int const_c_arr[] = {11, 12};
  std::list<int> lst = {13, 14};
  std::vector<bool> flags = {true, false, true};
  std::vector<std::string> strs = {"hi", "a\"b"};
  const char* ptrs[] = {"x", nullptr, "y"};
  char cstr[16] = "hello";
  const char const_cstr[] = "world";
  StackBuffer<16> str_buf;
  str_buf.write("buf_str");
  auto seg_path = path("dev", "pwr");

  auto doc = stack_json(
      node("vec", vec),                                      // lvalue vector (zero-copy)
      node("cvec", cvec),                                    // const vector
      node("rvec", std::vector<int>{5, 6}),                  // rvalue vector (moved)
      node("empty", empty_vec),                              // empty vector
      node("arr", arr),                                      // std::array
      node("span", std::span<const int>(cvec)),              // std::span
      node("c_arr", c_arr),                                  // C-array -> std::span<int>
      node("cc_arr", const_c_arr),                           // const C-array -> std::span<const int>
      node("list", lst),                                     // non-contiguous range
      node("flags", flags),                                  // std::vector<bool> proxy refs
      node("strs", strs),                                    // escaped strings
      node("ptrs", ptrs),                                    // C-array of const char* with nullptr
      node("cstr", cstr),                                    // char[] must stay a JSON string
      node("ccstr", const_cstr),                             // const char[] must stay a JSON string
      node("sbuf", str_buf),                                 // StackBuffer converts to string_view
      node("path", seg_path));                               // StaticPath is a range of string_view

  StackBuffer<512> buf;
  doc.emit(buf);
  ASSERT_FALSE(buf.bad());
  EXPECT_EQ(buf.view(),
            R"({"vec":[42,54],"cvec":[1,2,3],"rvec":[5,6],"empty":[],"arr":[7,8],)"
            R"("span":[1,2,3],"c_arr":[9,10],"cc_arr":[11,12],"list":[13,14],)"
            R"("flags":[true,false,true],"strs":["hi","a\"b"],"ptrs":["x",null,"y"],)"
            R"("cstr":"hello","ccstr":"world","sbuf":"buf_str","path":["dev","pwr"]})");

  // Live update: mutating vec and c_arr after building doc is reflected on next emit
  vec.push_back(99);
  c_arr[0] = 77;
  buf.clear();
  doc.emit(buf);
  ASSERT_FALSE(buf.bad());
  EXPECT_NE(buf.view().find(R"("vec":[42,54,99])"), std::string_view::npos);
  EXPECT_NE(buf.view().find(R"("c_arr":[77,10])"), std::string_view::npos);

  // Nested 2D ranges, C++26 views (filter + transform), stack_array & ArrayEmitter interop
  std::vector<std::vector<int>> mat = {{1, 2}, {3, 4}};
  int cmat[2][2] = {{5, 6}, {7, 8}};
  std::array<float, 3> temps = {18.5f, 22.125f, 25.0f};
  auto doc2 = stack_json(
      node("mat", mat),
      node("cmat", cmat),
      node("hot", temps | std::views::filter([](float t) { return t > 20.0f; }) |
                      std::views::transform([](const float& t) { return fixed(t, 2); })),
      node("nested_arr", stack_array(arr, c_arr)),
      node("streamed", [&](ArrayEmitter& out) { out.emit(arr); }));

  buf.clear();
  doc2.emit(buf);
  ASSERT_FALSE(buf.bad());
  EXPECT_EQ(buf.view(),
            R"({"mat":[[1,2],[3,4]],"cmat":[[5,6],[7,8]],"hot":[22.12,25.00],)"
            R"("nested_arr":[[7,8],[77,10]],"streamed":[[7,8]]})");

  // Infinite range into a small fixed buffer terminates immediately on buffer overflow
  StackBuffer<16> tiny;
  auto inf_doc = stack_json(node("n", std::views::iota(0)));
  EXPECT_EQ(inf_doc.emit(tiny), 0u);
  EXPECT_TRUE(tiny.bad());
}

#include "stack_json/pretty_buffer.hpp"

#include <gtest/gtest.h>

#include "stack_json/generate.hpp"

using namespace sjson;

TEST(PrettyBufferTest, PrettyPrintDecorator) {
  auto doc = stack_json(node("system", "espuck"),
                        node("wifi", stack_json(node("ssid", "Home_Network"),  //
                                                node("rssi", -65))),
                        node("flags", stack_array(1, 2)));

  StackBuffer<256> raw_buffer;
  PrettyBuffer pretty(raw_buffer, 2);  // 2 spaces per indent

  doc.emit(pretty);

  EXPECT_EQ(raw_buffer.view(),
            R"({
  "system": "espuck",
  "wifi": {
    "ssid": "Home_Network",
    "rssi": -65
  },
  "flags": [
    1,
    2
  ]
})");
}

TEST(PrettyBufferTest, StringsWithStructuralCharsAndEscapes) {
  auto doc = stack_json(node("tricky", R"(a"b\c{d}[e],f:g)"), node("empty_obj", stack_json()),
                        node("empty_arr", stack_array()));

  StackBuffer<256> raw_buffer;
  PrettyBuffer pretty(raw_buffer, 2);
  doc.emit(pretty);

  EXPECT_EQ(raw_buffer.view(),
            "{\n"
            "  \"tricky\": \"a\\\"b\\\\c{d}[e],f:g\",\n"
            "  \"empty_obj\": {\n"
            "    \n"
            "  },\n"
            "  \"empty_arr\": [\n"
            "    \n"
            "  ]\n"
            "}");
}

TEST(PrettyBufferTest, DirectWriteEdgeCasesAndOverflow) {
  // Single write containing mixed non-structural and structural chars + extra '}' at depth 0
  {
    StackBuffer<128> raw;
    PrettyBuffer pretty(raw, 2);
    EXPECT_GT(pretty.write(R"(123{"k":"v\"\\"}])"), 0u);
    EXPECT_EQ(pretty.head(), raw.head());
    EXPECT_EQ(pretty.length(), raw.length());
  }

  // Overflow during mid-chunk non-structural flush
  {
    StackBuffer<3> raw;
    PrettyBuffer pretty(raw, 2);
    EXPECT_EQ(pretty.write("1234{"), 0u);
    EXPECT_TRUE(raw.bad());
  }

  // Overflow during trailing non-structural flush
  {
    StackBuffer<3> raw;
    PrettyBuffer pretty(raw, 2);
    EXPECT_EQ(pretty.write("1234"), 0u);
    EXPECT_TRUE(raw.bad());
  }
}

#include "stack_json/dynamic_buffer.hpp"

#include <gtest/gtest.h>
#include <ranges>

#include "stack_json/generate.hpp"

using namespace sjson;

TEST(DynamicBufferTest, GrowsAsNeeded) {
  auto doc = stack_json(node("system", "espuck"),
                        node("wifi", stack_json(node("ssid", "Home_Network"),  //
                                                node("rssi", -65))),
                        node("flags", stack_array(1, 2)));

  DynamicBuffer<std::vector<char>, 8> raw_buffer;

  doc.emit(raw_buffer);

  EXPECT_STREQ(raw_buffer.c_str(),
               R"({"system":"espuck","wifi":{"ssid":"Home_Network","rssi":-65},"flags":[1,2]})");
}

TEST(DynamicBufferTest, DefaultAllocatorWorks) {
  auto doc = stack_json(node("ok", true), node("count", 42));

  DynamicBuffer<> buf;
  doc.emit(buf);

  EXPECT_STREQ(buf.c_str(), R"({"ok":true,"count":42})");
}

TEST(DynamicBufferTest, ResetViewHeadContainerAndExactBoundary) {
  DynamicBuffer<std::vector<char>, 8> buf;

  // Fill exactly 8 bytes (initial size == ExpandSize == 8)
  EXPECT_EQ(buf.write("12345678"), 8u);
  EXPECT_EQ(buf.length(), 8u);
  EXPECT_EQ(buf.view(), "12345678");
  EXPECT_EQ(buf.head(), buf.container().data() + 8);
  // c_str() when head_ == buffer_.size() grows by 1 for null terminator
  EXPECT_STREQ(buf.c_str(), "12345678");

  // get_write_span() when remaining < ExpandSize triggers resize
  auto span1 = buf.get_write_span();
  EXPECT_GE(span1.size(), 8u);
  span1[0] = '!';
  buf.commit(1);
  EXPECT_EQ(buf.view(), "12345678!");

  // reset() keeps capacity and clears failure flag
  buf.fail();
  EXPECT_TRUE(buf.bad());
  buf.reset();
  EXPECT_FALSE(buf.bad());
  EXPECT_EQ(buf.length(), 0u);

  // get_write_span() when remaining >= ExpandSize does not need to resize
  auto span2 = buf.get_write_span();
  EXPECT_GE(span2.size(), 8u);
  EXPECT_EQ(buf.write("ok"), 2u);
  EXPECT_EQ(buf.view(), "ok");
}

TEST(DynamicBufferTest, CollectionObserversAndStringViewConversion) {
  static_assert(std::ranges::contiguous_range<DynamicBuffer<>>);
  static_assert(std::ranges::sized_range<DynamicBuffer<>>);

  DynamicBuffer<std::vector<char>, 16> buf;
  EXPECT_TRUE(buf.empty());
  EXPECT_EQ(buf.size(), 0u);
  EXPECT_GE(buf.capacity(), 16u);
  EXPECT_TRUE(static_cast<bool>(buf));

  buf.write("stream");
  EXPECT_FALSE(buf.empty());
  EXPECT_EQ(buf.size(), 6u);
  EXPECT_EQ(std::string_view(buf.data(), buf.size()), "stream");
  EXPECT_EQ(std::string(buf.begin(), buf.end()), "stream");
  EXPECT_EQ(std::string(buf.cbegin(), buf.cend()), "stream");

  std::string_view sv = buf;
  EXPECT_EQ(sv, "stream");

  buf.fail();
  EXPECT_FALSE(static_cast<bool>(buf));

  buf.clear();
  EXPECT_TRUE(buf.empty());
  EXPECT_EQ(buf.size(), 0u);
  EXPECT_TRUE(static_cast<bool>(buf));
}

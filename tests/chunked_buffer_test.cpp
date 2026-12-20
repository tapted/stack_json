#include "stack_json/chunked_buffer.hpp"

#include <gtest/gtest.h>
#include <string>
#include <utility>
#include <vector>

#include "stack_json/generate.hpp"
#include "stack_json/httpd_chunk_buffer.hpp"

namespace {

struct ChunkSink {
  std::vector<std::string> chunks;
  std::string combined;
  int fail_after_chunks = -1;  // Negative = never fail

  static bool callback(const char* data, size_t len, void* ctx) {
    auto* self = static_cast<ChunkSink*>(ctx);
    if (self->fail_after_chunks >= 0 &&
        static_cast<int>(self->chunks.size()) >= self->fail_after_chunks) {
      return false;
    }
    self->chunks.emplace_back(data, len);
    self->combined.append(data, len);
    return true;
  }
};

}  // namespace

TEST(ChunkedBufferTest, StreamsFullDocumentAcrossTinyChunks) {
  ChunkSink sink;
  sjson::ChunkedBuffer buf(&ChunkSink::callback, &sink, /*chunk_size=*/16, /*min_span=*/8);

  const std::string nested = R"({"ok":true,"n":42})";
  auto doc = sjson::stack_json(
      sjson::node("title", "Hello \"World\"\nLine 2"),
      sjson::node("meta", sjson::raw_json(nested)),
      sjson::node("items", sjson::stream_array([](sjson::ArrayEmitter& arr) {
        for (int i = 0; i < 4; ++i) {
          arr.emit(sjson::stack_json(
              sjson::node("id", [&](sjson::Printer& p) { p("item_%d", i); }),
              sjson::node("v", i * 10)));
        }
      })));

  size_t emitted = doc.emit(buf);
  ASSERT_FALSE(buf.bad());
  ASSERT_TRUE(buf.flush());
  EXPECT_EQ(buf.buffered(), 0u);
  EXPECT_EQ(emitted, sink.combined.size());
  EXPECT_EQ(buf.length(), sink.combined.size());
  EXPECT_GT(sink.chunks.size(), 4u);

  // Compare against contiguous StackBuffer output for byte-for-byte identity
  sjson::StackBuffer<512> expected;
  doc.emit(expected);
  ASSERT_FALSE(expected.bad());
  EXPECT_EQ(sink.combined, expected.view());
}

TEST(ChunkedBufferTest, DirectPassThroughForOversizedWrite) {
  ChunkSink sink;
  sjson::ChunkedBuffer buf(&ChunkSink::callback, &sink, /*chunk_size=*/16);

  EXPECT_EQ(buf.write("abc"), 3u);
  EXPECT_EQ(buf.buffered(), 3u);
  EXPECT_EQ(sink.chunks.size(), 0u);

  const std::string big(40, 'X');
  EXPECT_EQ(buf.write(big), 40u);
  EXPECT_EQ(buf.buffered(), 0u);
  ASSERT_EQ(sink.chunks.size(), 2u);
  EXPECT_EQ(sink.chunks[0], "abc");
  EXPECT_EQ(sink.chunks[1], big);
  EXPECT_EQ(buf.length(), 43u);
  EXPECT_TRUE(buf.flush());
}

TEST(ChunkedBufferTest, WriteSpanAndEscapedAcrossBoundaries) {
  ChunkSink sink;
  sjson::ChunkedBuffer buf(&ChunkSink::callback, &sink, /*chunk_size=*/16, /*min_span=*/8);

  EXPECT_EQ(buf.write("1234567890"), 10u);  // 6 bytes left (< min_span 8)
  auto span = buf.get_write_span();
  // Calling get_write_span() must have flushed the staged 10 bytes to guarantee >= min_span
  EXPECT_EQ(sink.chunks.size(), 1u);
  EXPECT_EQ(sink.chunks[0], "1234567890");
  EXPECT_EQ(span.size(), 16u);
  span[0] = '!';
  buf.commit(1);

  EXPECT_EQ(buf.write_escaped("a\"b\tc"), 9u);
  EXPECT_TRUE(buf.flush());
  EXPECT_EQ(sink.combined, "1234567890!\"a\\\"b\\tc\"");
  EXPECT_EQ(buf.length(), sink.combined.size());
}

TEST(ChunkedBufferTest, PropagatesSinkFailureAndStopsWrites) {
  ChunkSink sink;
  sink.fail_after_chunks = 1;
  sjson::ChunkedBuffer buf(&ChunkSink::callback, &sink, /*chunk_size=*/12, /*min_span=*/4);

  auto doc = sjson::stack_json(sjson::node("a", "0123456789abcdef"),
                               sjson::node("b", "fedcba9876543210"));
  EXPECT_EQ(doc.emit(buf), 0u);
  EXPECT_TRUE(buf.bad());
  EXPECT_FALSE(buf.flush());
  EXPECT_EQ(buf.write("more"), 0u);
  EXPECT_EQ(sink.chunks.size(), 1u);
}

TEST(ChunkedBufferTest, InvalidArgsAndMoveSemantics) {
  sjson::ChunkedBuffer null_cb(nullptr, nullptr, 16);
  EXPECT_TRUE(null_cb.bad());
  EXPECT_EQ(null_cb.capacity(), 0u);
  EXPECT_EQ(null_cb.write("x"), 0u);
  EXPECT_FALSE(null_cb.flush());

  ChunkSink sink;
  sjson::ChunkedBuffer zero_cap(&ChunkSink::callback, &sink, 0);
  EXPECT_TRUE(zero_cap.bad());

  sjson::ChunkedBuffer a(&ChunkSink::callback, &sink, 16);
  a.write("hello ");
  sjson::ChunkedBuffer b(std::move(a));
  EXPECT_TRUE(a.bad());
  EXPECT_FALSE(b.bad());
  b.write("world");
  EXPECT_TRUE(b.flush());
  EXPECT_EQ(sink.combined, "hello world");
}

TEST(HttpdChunkBufferHeaderGuardTest, DisabledCleanlyWithoutEspHttpServerHeader) {
  // Desktop host builds without <esp_http_server.h> compile cleanly with guard set to 0.
  EXPECT_EQ(SJSON_HAS_HTTPD_CHUNK_BUFFER, 0);
}

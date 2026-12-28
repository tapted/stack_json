---
title: Migrating from ArduinoJson to StackJson
date: 2026-08-30
author: "Trent Apted"
draft: false
---
## Migrating from ArduinoJson to StackJson

If you are coming from ArduinoJson, you are used to the Document Object Model (DOM) paradigm: allocating a memory pool, building a tree of variants in memory, and then serializing it (or vice versa). StackJson throws out the DOM entirely in favor of a strictly stack-based, zero-copy streaming architecture.

### Why You'd Want To

*   **Zero Dynamic Allocation:** No more guessing `StaticJsonDocument<N>` sizes or worrying about heap fragmentation on your ESP32.
*   **Compile-Time Safety:** C++26 concepts and fold expressions catch type errors and missing bindings at compile time, instead of failing silently at runtime.
*   **Deterministic Memory:** Peak RAM usage is exactly the size of your variables and your output buffer. You never hold a duplicate DOM representation in memory.
*   **Built for IoT:** Perfectly suited for MQTT payloads (like Home Assistant discovery and state topics) where you generate complex JSON on the fly or extract specific keys from massive incoming payloads.

### The Migration Cheatsheet

#### Generating JSON

<table>
  <thead>
    <tr>
      <th>Task</th>
      <th>ArduinoJson (DOM)</th>
      <th>StackJson (Stream / SAX)</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td><strong>Simple Object</strong></td>
      <td>
<pre lang="cpp">StaticJsonDocument&lt;128&gt; doc;
doc["state"] = "ON";
doc["brightness"] = 255;
serializeJson(doc, buf);</pre>
      </td>
      <td>
<pre lang="cpp">auto doc = stack_json(
  node("state", "ON"),
  node("brightness", 255)
);
StackBuffer&lt;128&gt; buf;
doc.emit(buf);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Nested Objects</strong></td>
      <td>
<pre lang="cpp">doc["color"]["r"] = 255;
doc["color"]["g"] = 128;</pre>
      </td>
      <td>
<pre lang="cpp">auto color = path("color");
stack_json(
  node(color("r"), 255),
  node(color("g"), 128)
);
// Or inline: node(path("color", "r"), 255)</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Arrays of Primitives</strong></td>
      <td>
<pre lang="cpp">JsonArray arr = doc.createNestedArray("id");
arr.add("screenie");
arr.add(54);</pre>
      </td>
      <td>
<pre lang="cpp">stack_json(
  node("id", stack_array("screenie", 54))
);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Dynamic Arrays / Ranges</strong><br><em>(vector, array, span, views)</em></td>
      <td>
<pre lang="cpp">std::vector&lt;int&gt; ids = {42, 54};
JsonArray arr = doc.createNestedArray("id");
for (int i : ids) arr.add(i);</pre>
      </td>
      <td>
<pre lang="cpp">std::vector&lt;int&gt; ids = {42, 54};
stack_json(node("id", ids));
// Also works with std::array, std::span,
// C-arrays, and std::views::* pipelines!</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Arrays of Objects</strong></td>
      <td>
<pre lang="cpp">JsonArray arr = doc.createNestedArray("sensors");
JsonObject obj = arr.createNestedObject();
obj["id"] = 1;</pre>
      </td>
      <td>
<pre lang="cpp">stack_json(
  node("sensors", stack_array(
    stack_json(node("id", 1))
  ))
);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Streaming Arrays</strong><br><em>(No array kept in RAM)</em></td>
      <td>
<pre lang="cpp">JsonArray arr = doc.createNestedArray("readings");
while (sensor.has_data()) {
  arr.add(sensor.read()); // Heap allocation
}</pre>
      </td>
      <td>
<pre lang="cpp">stack_json(
  node("readings", [&amp;](ArrayEmitter&amp; out) {
    while (sensor.has_data()) {
      out.emit(sensor.read()); // Zero heap!
    }
  })
);
// Or stream_array([&amp;](auto&amp; out) { ... })</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Conditional Keys</strong><br><em>(Omit if false / null)</em></td>
      <td>
<pre lang="cpp">if (has_color) doc["color_mode"] = "rgb";
if (icon_ptr)  doc["icon"] = icon_ptr;</pre>
      </td>
      <td>
<pre lang="cpp">stack_json(
  node_if(has_color, "color_mode", "rgb"),
  node_if("icon", icon_ptr) // omits if nullptr
);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Safe Null Pointers</strong></td>
      <td>
<pre lang="cpp">const char* str = nullptr;
doc["val"] = str; // Emits null</pre>
      </td>
      <td>
<pre lang="cpp">const char* str = nullptr;
stack_json(node("val", str)); // Emits null</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Formatted Strings</strong><br><em>(Zero intermediate buffer)</em></td>
      <td>
<pre lang="cpp">char topic[64];
snprintf(topic, sizeof(topic), "home/%s/state", id);
doc["topic"] = topic;</pre>
      </td>
      <td>
<pre lang="cpp">stack_json(
  node("topic", [&amp;](auto&amp; print) {
    print("home/%s/state", id);
  })
);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Fixed-Precision Floats</strong></td>
      <td>
<pre lang="cpp">char tmp[16];
snprintf(tmp, sizeof(tmp), "%.2f", temp);
doc["temp"] = serialized(tmp);</pre>
      </td>
      <td>
<pre lang="cpp">stack_json(
  node("temp", fixed(temp, 2))
);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Pre-Serialized / Raw JSON</strong></td>
      <td>
<pre lang="cpp">doc["meta"] = serialized(raw_json_str);</pre>
      </td>
      <td>
<pre lang="cpp">stack_json(
  node("meta", raw_json(raw_json_str))
);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Pretty Printing</strong></td>
      <td>
<pre lang="cpp">serializeJsonPretty(doc, buf);</pre>
      </td>
      <td>
<pre lang="cpp">PrettyBuffer pretty(buf, 2);
doc.emit(pretty);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Dynamic / PSRAM Buffer</strong></td>
      <td>
<pre lang="cpp">JsonDocument doc; // Heap allocated
// ...
String out;
serializeJson(doc, out);</pre>
      </td>
      <td>
<pre lang="cpp">DynamicBuffer&lt;&gt; buf; // PSRAM on ESP32!
doc.emit(buf);
publish(buf.c_str());</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Streaming to HTTP / Socket</strong><br><em>(Chunked output)</em></td>
      <td>
<pre lang="cpp">serializeJson(doc, httpClient);</pre>
      </td>
      <td>
<pre lang="cpp">ChunkedBuffer chunked(send_fn, ctx);
doc.emit(chunked);
chunked.flush();</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Composing Across Functions</strong></td>
      <td>
<pre lang="cpp">void addFields(JsonObject obj) {
  obj["id"] = this-&gt;id;
}</pre>
      </td>
      <td>
<pre lang="cpp">void addFields(Buffer&amp; buf, Builder&amp; b) {
  auto d = stack_json(node("id", this-&gt;id));
  b.add(d).emit(buf);
}</pre>
      </td>
    </tr>
  </tbody>
</table>

#### Parsing JSON

<table>
  <thead>
    <tr>
      <th>Task</th>
      <th>ArduinoJson (DOM)</th>
      <th>StackJson (Stream / SAX)</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td><strong>Basic Parsing &amp; Defaults</strong></td>
      <td>
<pre lang="cpp">deserializeJson(doc, payload);
int b = doc["brightness"] | 100;</pre>
      </td>
      <td>
<pre lang="cpp">int b = 100; // Untouched if absent
json_parser(
  bind("brightness", b)
).parse(payload);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Nested Parsing</strong></td>
      <td>
<pre lang="cpp">deserializeJson(doc, payload);
int r = doc["color"]["r"];</pre>
      </td>
      <td>
<pre lang="cpp">int r = 0;
json_parser(
  bind(path("color", "r"), r)
).parse(payload);</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Sub-Parsing Nested Objects</strong></td>
      <td>
<pre lang="cpp">deserializeJson(doc, payload);
JsonObject info = doc["info"];
const char* name = info["name"];
int tags = info["tags"];</pre>
      </td>
      <td>
<pre lang="cpp">auto info = bind("info");
json_parser(info).parse(payload);
std::string_view name;
int tags = 0;
info.parse(bind("name", name), bind("tags", tags));</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Iterating an Array</strong><br><em>(Explicit Binding)</em></td>
      <td>
<pre lang="cpp">deserializeJson(doc, payload);
for (int v : doc["data"].as&lt;JsonArray&gt;()) {
  Serial.println(v);
}</pre>
      </td>
      <td>
<pre lang="cpp">auto arr_node = bind("data");
json_parser(arr_node).parse(payload);
for (int v : arr_node.elements&lt;int&gt;()) {
  Serial.println(v);
}</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Iterating an Array of Objects</strong></td>
      <td>
<pre lang="cpp">deserializeJson(doc, payload);
for (JsonObject s : doc["sensors"].as&lt;JsonArray&gt;()) {
  int id = s["id"];
}</pre>
      </td>
      <td>
<pre lang="cpp">auto sensors = bind("sensors");
json_parser(sensors).parse(payload);
for (std::string_view obj : sensors.elements()) {
  int id = 0;
  json_parser(bind("id", id)).parse(obj);
}</pre>
      </td>
    </tr>
    <tr>
      <td><strong>Checking Null / Types / Optional</strong></td>
      <td>
<pre lang="cpp">deserializeJson(doc, payload);
if (doc["val"].isNull()) { ... }
if (doc["val"].is&lt;int&gt;()) { ... }
int v = doc["val"] | 0;</pre>
      </td>
      <td>
<pre lang="cpp">auto val = bind("val");
json_parser(val).parse(payload);
if (val.is_null()) { ... }
if (val &amp;&amp; val.is_number()) { ... }
int v = val.try_as&lt;int&gt;().value_or(0);</pre>
      </td>
    </tr>
  </tbody>
</table>

### Advanced: Dynamic Catch-All Parsing

ArduinoJson allows you to arbitrarily loop over documents using `for (JsonPair p : doc.as<JsonObject>())`. 

Because StackJson does not build a DOM tree, you cannot natively ask a document for its keys. However, you can achieve the exact same flexibility by passing a **callback lambda** as the first argument to `json_parser`. This acts as a "catch-all" router for any keys you didn't explicitly bind.

`PathBase` behaves like a standard C++26 collection of `std::string_view` segments, so you can inspect `path.back()` (leaf key), `path.front()`, `path.parent()`, `path.starts_with(path("device"))`, `path == path("a", "b")`, or iterate over all segments with `for (std::string_view seg : path)`.

**Example: Catching Unknown Keys and Arrays**
```cpp
auto parser = json_parser(
    // The Catch-All Callback
    [&](const PathBase& path, DynamicNodeBase& node) {
        std::string_view key = path.back();

        if (node.is_array()) {
            for (int item : node.elements<int>()) {
                printf("Array %.*s item: %d\n", (int)key.size(), key.data(), item);
            }
        } else {
            // Extract the raw JSON substring exactly as captured
            std::string_view raw = node.raw();
            printf("Found unknown key %.*s: %.*s\n",
                   (int)key.size(), key.data(), (int)raw.size(), raw.data());
        }
    },
    // Explicit bindings continue to work alongside the callback
    bind("known_key", known_val)
);

parser.parse(payload);

```

---

### Unsupported (Out of Scope)

Because StackJson operates strictly as a one-way streaming emitter and a SAX-style sequential parser, it lacks an in-memory document model entirely. The following ArduinoJson patterns are fundamentally incompatible with StackJson's zero-copy architecture:

* **In-Memory Mutation:** You cannot do `doc["brightness"] = 100;` to update an existing JSON payload. You must emit a fresh payload using your updated C++ variables.
* **Key Deletion:** There is no `doc.remove("key")`. If you want a key gone, use `node_if()` so it is never emitted into the buffer in the first place.
* **Deep Copying JSON:** You cannot clone a JSON object natively. If you need to manipulate a parsed payload and send it back out, you would use the parser to bind values to native C++ structs, modify the structs, and then serialize them back out using `stack_json()`.
* **Sorting Keys:** StackJson emits keys in the exact order you pass them into the `stack_json()` parameter pack.

#pragma once

/** \file
 * A streaming JSON writer, the one text output path for every command (see
 * docs/output-format.md).
 *
 * - Strict JSON. Strings are UTF-8; invalid UTF-8 bytes become U+FFFD.
 * - Floats use the shortest representation that round-trips (std::to_chars).
 *   NaN and infinities, which JSON cannot express, are written as the strings "NaN",
 *   "Infinity" and "-Infinity".
 * - Pretty (indented) by default. An array begun with `inline_items` keeps its items on
 *   one line, which suits short numeric arrays.
 * - Output goes to a FILE* or a ByteSink (flushed in chunks), or accumulates in memory.
 */

#include "base/byte_sink.h"
#include "base/status.h"

#include "litestl/util/vector.h"

#include <cstdint>
#include <cstdio>
#include <string_view>

namespace bx {

class JsonWriter {
public:
  /** Writes to `out` as it goes. */
  JsonWriter(FILE *out, bool pretty);
  /** Sends output to `sink->text()` in chunks of about 1 MiB. */
  JsonWriter(ByteSink *sink, bool pretty);
  /** Accumulates output; fetch it with text(). */
  explicit JsonWriter(bool pretty);
  ~JsonWriter();

  JsonWriter(const JsonWriter &) = delete;
  JsonWriter &operator=(const JsonWriter &) = delete;

  void begin_object();
  void end_object();
  void begin_array(bool inline_items = false);
  void end_array();

  /** The key of the next object member. */
  void key(std::string_view k);

  void value(std::string_view s);
  void value(const char *s)
  {
    value(std::string_view(s));
  }
  void value(bool b);
  void value(int v)
  {
    value(int64_t(v));
  }
  void value(int64_t v);
  void value(uint64_t v);
  void value(double v);
  /** A float, printed with float (not double) shortest round-trip precision. */
  void value_f32(float v);
  void null();

  /** Shorthands for `key(k); value(v);`. */
  template <typename T> void field(std::string_view k, T v)
  {
    key(k);
    value(v);
  }

  /** Ends the document: writes the final newline and flushes. */
  void finish();

  /** The accumulated text (in-memory writers only). */
  std::string_view text() const
  {
    return std::string_view(buf_.data(), size_t(buf_.size()));
  }

private:
  struct Level {
    bool is_array;
    bool inline_items;
    bool empty;
  };

  void before_value();
  void newline_indent();
  void put(std::string_view s);
  void put(char c);
  void put_string(std::string_view s);
  void flush_if_large();
  void flush();

  FILE *out_ = nullptr;
  ByteSink *sink_ = nullptr;
  bool pretty_ = true;
  bool after_key_ = false;
  util::Vector<Level, 16> stack_;
  util::Vector<char, 256> buf_;
};

/** Writes `st` as the error object every command reports on failure:
 * `{"error": <code name>, "message": ..., "offset": ...}`, where `offset` (a byte
 * position in the file) is present only for format errors. */
void write_error(JsonWriter &w, const Status &st);

} // namespace bx

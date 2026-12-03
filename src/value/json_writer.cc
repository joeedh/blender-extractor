#include "value/json_writer.h"

#include <charconv>
#include <cmath>

namespace bx {

JsonWriter::JsonWriter(FILE *out, bool pretty) : out_(out), pretty_(pretty)
{
}

JsonWriter::JsonWriter(ByteSink *sink, bool pretty) : sink_(sink), pretty_(pretty)
{
}

JsonWriter::JsonWriter(bool pretty) : pretty_(pretty)
{
}

JsonWriter::~JsonWriter()
{
  flush();
}

void JsonWriter::flush()
{
  if (buf_.size() == 0 || (!out_ && !sink_)) {
    return;
  }
  if (out_) {
    fwrite(buf_.data(), 1, size_t(buf_.size()), out_);
  } else {
    sink_->text({reinterpret_cast<const uint8_t *>(buf_.data()), size_t(buf_.size())});
  }
  buf_.clear();
}

void JsonWriter::put(std::string_view s)
{
  for (char c : s) {
    buf_.append(c);
  }
}

void JsonWriter::put(char c)
{
  buf_.append(c);
}

void JsonWriter::flush_if_large()
{
  /* A sink may cross into JavaScript, so it gets fewer, larger chunks. */
  if ((out_ && buf_.size() >= 1 << 16) || (sink_ && buf_.size() >= 1 << 20)) {
    flush();
  }
}

void JsonWriter::newline_indent()
{
  put('\n');
  for (int i = 0; i < int(stack_.size()); i++) {
    put("  ");
  }
}

void JsonWriter::before_value()
{
  if (after_key_) {
    after_key_ = false;
    return;
  }
  if (stack_.size() == 0) {
    return;
  }
  Level &top = stack_.last();
  if (!top.empty) {
    put(',');
    if (top.inline_items && pretty_) {
      put(' ');
    }
  }
  if (pretty_ && !top.inline_items) {
    newline_indent();
  }
  top.empty = false;
}

void JsonWriter::begin_object()
{
  before_value();
  put('{');
  /* Objects inside an inline array stay inline too. */
  const bool inline_items = stack_.size() && stack_.last().inline_items;
  stack_.append({false, inline_items, true});
}

void JsonWriter::end_object()
{
  const Level top = stack_.pop_back();
  if (pretty_ && !top.empty && !top.inline_items) {
    newline_indent();
  }
  put('}');
  flush_if_large();
}

void JsonWriter::begin_array(bool inline_items)
{
  before_value();
  put('[');
  const bool parent_inline = stack_.size() && stack_.last().inline_items;
  stack_.append({true, inline_items || parent_inline, true});
}

void JsonWriter::end_array()
{
  const Level top = stack_.pop_back();
  if (pretty_ && !top.empty && !top.inline_items) {
    newline_indent();
  }
  put(']');
  flush_if_large();
}

void JsonWriter::key(std::string_view k)
{
  before_value();
  put_string(k);
  put(pretty_ ? ": " : ":");
  after_key_ = true;
}

/* Length of the valid UTF-8 sequence at s[i], or 0 if it is invalid. */
static int utf8_sequence_length(std::string_view s, size_t i)
{
  const uint8_t c = uint8_t(s[i]);
  int len;
  uint32_t min;
  if (c < 0x80) {
    return 1;
  } else if ((c & 0xE0) == 0xC0) {
    len = 2;
    min = 0x80;
  } else if ((c & 0xF0) == 0xE0) {
    len = 3;
    min = 0x800;
  } else if ((c & 0xF8) == 0xF0) {
    len = 4;
    min = 0x10000;
  } else {
    return 0;
  }
  if (i + size_t(len) > s.size()) {
    return 0;
  }
  uint32_t cp = c & (0x3F >> (len - 1));
  for (int k = 1; k < len; k++) {
    const uint8_t cc = uint8_t(s[i + size_t(k)]);
    if ((cc & 0xC0) != 0x80) {
      return 0;
    }
    cp = (cp << 6) | (cc & 0x3F);
  }
  if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
    return 0;
  }
  return len;
}

void JsonWriter::put_string(std::string_view s)
{
  static const char hex[] = "0123456789abcdef";
  put('"');
  for (size_t i = 0; i < s.size();) {
    const char c = s[i];
    const uint8_t u = uint8_t(c);
    if (c == '"' || c == '\\') {
      put('\\');
      put(c);
      i++;
    } else if (c == '\n') {
      put("\\n");
      i++;
    } else if (c == '\t') {
      put("\\t");
      i++;
    } else if (c == '\r') {
      put("\\r");
      i++;
    } else if (u < 0x20) {
      put("\\u00");
      put(hex[u >> 4]);
      put(hex[u & 15]);
      i++;
    } else if (u < 0x80) {
      put(c);
      i++;
    } else {
      const int len = utf8_sequence_length(s, i);
      if (len == 0) {
        put("\\ufffd");
        i++;
      } else {
        put(s.substr(i, size_t(len)));
        i += size_t(len);
      }
    }
  }
  put('"');
}

void JsonWriter::value(std::string_view s)
{
  before_value();
  put_string(s);
}

void JsonWriter::value(bool b)
{
  before_value();
  put(b ? "true" : "false");
}

void JsonWriter::value(int64_t v)
{
  before_value();
  char tmp[32];
  const auto r = std::to_chars(tmp, tmp + sizeof(tmp), v);
  put(std::string_view(tmp, size_t(r.ptr - tmp)));
}

void JsonWriter::value(uint64_t v)
{
  before_value();
  char tmp[32];
  const auto r = std::to_chars(tmp, tmp + sizeof(tmp), v);
  put(std::string_view(tmp, size_t(r.ptr - tmp)));
}

template <typename F> static bool put_non_finite(JsonWriter &w, F v)
{
  if (std::isnan(v)) {
    w.value("NaN");
    return true;
  }
  if (std::isinf(v)) {
    w.value(v > 0 ? "Infinity" : "-Infinity");
    return true;
  }
  return false;
}

void JsonWriter::value(double v)
{
  if (put_non_finite(*this, v)) {
    return;
  }
  before_value();
  if (v == 0 && std::signbit(v)) {
    /* "-0" would read back as the integer 0 in most parsers, losing the sign. */
    put("-0.0");
    return;
  }
  char tmp[64];
  const auto r = std::to_chars(tmp, tmp + sizeof(tmp), v);
  put(std::string_view(tmp, size_t(r.ptr - tmp)));
}

void JsonWriter::value_f32(float v)
{
  if (put_non_finite(*this, v)) {
    return;
  }
  before_value();
  if (v == 0 && std::signbit(v)) {
    /* "-0" would read back as the integer 0 in most parsers, losing the sign. */
    put("-0.0");
    return;
  }
  char tmp[64];
  const auto r = std::to_chars(tmp, tmp + sizeof(tmp), v);
  put(std::string_view(tmp, size_t(r.ptr - tmp)));
}

void JsonWriter::null()
{
  before_value();
  put("null");
}

void JsonWriter::finish()
{
  put('\n');
  flush();
  if (out_) {
    fflush(out_);
  }
}

void write_error(JsonWriter &w, const Status &st)
{
  w.begin_object();
  w.field("error", error_code_name(st.code()));
  w.field("message", std::string_view(st.message().c_str(), size_t(st.message().size())));
  if (st.offset() >= 0) {
    w.field("offset", st.offset());
  }
  w.end_object();
}

} // namespace bx

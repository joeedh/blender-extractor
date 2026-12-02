#include "base/status.h"

#include <cstdarg>
#include <cstdio>

namespace bx {

const char *error_code_name(ErrorCode code)
{
  switch (code) {
  case ErrorCode::Ok:
    return "ok";
  case ErrorCode::Usage:
    return "usage";
  case ErrorCode::Io:
    return "io";
  case ErrorCode::Format:
    return "format";
  case ErrorCode::Unsupported:
    return "unsupported";
  case ErrorCode::Query:
    return "query";
  }
  return "unknown";
}

static util::string vformat(const char *fmt, va_list args)
{
  char buf[1024];
  vsnprintf(buf, sizeof(buf), fmt, args);
  return util::string(buf);
}

Status Status::error(ErrorCode code, const char *fmt, ...)
{
  va_list args;
  va_start(args, fmt);
  Status st;
  st.code_ = code;
  st.message_ = vformat(fmt, args);
  va_end(args);
  return st;
}

Status Status::error_at(ErrorCode code, int64_t offset, const char *fmt, ...)
{
  va_list args;
  va_start(args, fmt);
  Status st;
  st.code_ = code;
  st.message_ = vformat(fmt, args);
  st.offset_ = offset;
  va_end(args);
  return st;
}

} // namespace bx

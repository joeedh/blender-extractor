#pragma once

/** \file
 * Error reporting for blendex. The project builds without exceptions, so every
 * fallible operation returns a Status or a Result<T>.
 *
 * litestl's ValueOrErrors carries only compile-time error tags; blendex errors need a
 * message and the byte offset in the file where decoding failed, hence this type.
 */

#include "litestl/util/string.h"

#include <cstdint>
#include <optional>
#include <utility>

namespace bx {

namespace util = litestl::util;

enum class ErrorCode : uint8_t {
  Ok = 0,
  Usage,       ///< bad command-line or API arguments
  Io,          ///< the file could not be read
  Format,      ///< the bytes are not a valid .blend file (or compressed stream)
  Unsupported, ///< valid, but uses a feature blendex does not handle
  Query,       ///< the query could not be parsed or evaluated
};

/** Short lowercase name of an error code, used in JSON error output. */
const char *error_code_name(ErrorCode code);

/** Success, or an error with a message and an optional byte offset into the file. */
class [[nodiscard]] Status {
public:
  Status() = default;

  static Status ok()
  {
    return Status();
  }

  /** Builds an error; `fmt` is a printf-style format. */
  [[gnu::format(printf, 2, 3)]] static Status error(ErrorCode code, const char *fmt, ...);

  /** Like error(), recording the byte offset at which decoding failed. */
  [[gnu::format(printf, 3, 4)]] static Status
  error_at(ErrorCode code, int64_t offset, const char *fmt, ...);

  bool is_ok() const
  {
    return code_ == ErrorCode::Ok;
  }
  ErrorCode code() const
  {
    return code_;
  }
  const util::string &message() const
  {
    return message_;
  }
  /** Byte offset in the (decompressed) file, or -1 if not applicable. */
  int64_t offset() const
  {
    return offset_;
  }

private:
  ErrorCode code_ = ErrorCode::Ok;
  util::string message_;
  int64_t offset_ = -1;
};

/** A value or a failed Status. */
template <typename T> class [[nodiscard]] Result {
public:
  Result(T &&value) : value_(std::move(value))
  {
  }
  Result(Status status) : status_(std::move(status))
  {
  }

  bool is_ok() const
  {
    return value_.has_value();
  }
  const Status &status() const
  {
    return status_;
  }

  T &value()
  {
    return *value_;
  }
  const T &value() const
  {
    return *value_;
  }
  T &operator*()
  {
    return *value_;
  }
  T *operator->()
  {
    return &*value_;
  }

  /** Moves the value out; the Result must hold one. */
  T take()
  {
    return std::move(*value_);
  }

private:
  std::optional<T> value_;
  Status status_;
};

} // namespace bx

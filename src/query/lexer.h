#pragma once

/** \file Tokens of the query language. Columns are 1-based byte offsets. */

#include "base/status.h"
#include "query/ast.h"

#include <string_view>

namespace bx::query {

enum class Tok : uint8_t {
  End,
  Ident, ///< `mesh`, `totvert`, `and`
  Var,   ///< `$file` (text without the `$`)
  Int,
  Float,
  String, ///< decoded into the query's char pool
  Dot,
  LBracket,
  RBracket,
  LParen,
  RParen,
  Colon,
  Comma,
  Pipe,
  Star,
  Op, ///< a comparison operator
};

const char *tok_name(Tok t);

struct Token {
  Tok kind = Tok::End;
  int col = 0;
  std::string_view text; ///< as written (for Ident and Var, the name)
  int64_t i = 0;
  double f = 0;
  StrRef s;
  CmpOp op = CmpOp::Eq;
};

/** Splits `text` into tokens, ending with `End`. Strings are decoded into `q.chars`. */
Status tokenize(std::string_view text, Query &q, util::Vector<Token, 32> &out);

} // namespace bx::query

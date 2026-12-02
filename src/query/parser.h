#pragma once

/** \file Recursive-descent parser for the query language (grammar in docs/query.md). */

#include "base/status.h"
#include "query/ast.h"

#include <string_view>

namespace bx::query {

/** Parses `text`. Errors are `ErrorCode::Query` with a 1-based column. */
Result<Query> parse(std::string_view text);

} // namespace bx::query

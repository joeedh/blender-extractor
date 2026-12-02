#pragma once

/** \file
 * blendex subcommands. Each takes the arguments after the command name, writes JSON to
 * stdout, and returns a Status (errors are reported by main()).
 */

#include "base/status.h"

#include "litestl/util/vector.h"

#include <string_view>

namespace bx::cli {

/** Options shared by every command. */
struct CommonOptions {
  bool pretty = true;
  /** Lists longer than this are cut short and marked as elided. */
  int max_items = 64;
};

/**
 * Splits `args` into positional arguments and the common options (`--compact`,
 * `--max-items N`). Unknown `--` options are an error.
 */
Status parse_common(int argc,
                    char **argv,
                    util::Vector<const char *, 8> &positional,
                    CommonOptions &opts);

Status run_info(int argc, char **argv);
Status run_dna(int argc, char **argv);

} // namespace bx::cli

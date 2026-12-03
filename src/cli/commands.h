#pragma once

/** \file
 * blendex subcommands. Each takes the arguments after the command name, writes JSON to
 * stdout, and returns a Status (errors are reported by main()).
 */

#include "base/status.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <string_view>

namespace bx::cli {

/** Options shared by every command. */
struct CommonOptions {
  bool pretty = true;
  /** Lists longer than this are cut short and marked as elided. */
  int max_items = 64;
  /** True when `--max-items` was given (export elides only then). */
  bool max_items_set = false;
  /** Levels of nested data to write (query). */
  int depth = 2;
  /** Never elide (query). */
  bool full = false;
  /** Read the query from this file instead of the command line ("-" for stdin). */
  const char *query_file = nullptr;
  /** Buffer mode's binary output (export). */
  const char *buffer_path = nullptr;
  /** Corner normals for every mesh, not only those with custom normals (export). */
  bool all_normals = false;
  /** Never open library files (query, export). */
  bool no_libraries = false;
  /** Also export the IDs Blender would load from libraries (export). */
  bool linked = false;
};

/** `path` made absolute, for resolving `//` library paths; `path` itself on failure. */
util::string absolute_path(const char *path);

/**
 * Splits `args` into positional arguments and the common options (`--compact`,
 * `--max-items N`, `--depth N`, `--full`, `--query-file PATH`, `--buffer PATH`,
 * `--normals`, `--no-libraries`, `--linked`). Unknown
 * `--` options are an error.
 */
Status parse_common(int argc,
                    char **argv,
                    util::Vector<const char *, 8> &positional,
                    CommonOptions &opts);

Status run_info(int argc, char **argv);
Status run_dna(int argc, char **argv);
Status run_query(int argc, char **argv);
Status run_export(int argc, char **argv);

} // namespace bx::cli

/* blendex command-line entry point. Subcommands are filled in milestone by milestone
 * (docs/plans/implementation-plan.md); unimplemented ones report a usage error. */

#include "base/status.h"
#include "cli/commands.h"

#include <cstdio>
#include <cstring>

#ifndef BLENDEX_VERSION
#define BLENDEX_VERSION "0.0.0"
#endif

namespace {

/* Exit codes: see the CLI section of the implementation plan. */
enum ExitCode { EXIT_OK = 0, EXIT_USAGE = 1, EXIT_FILE = 2, EXIT_QUERY = 3 };

const char *const USAGE =
    "usage: blendex <command> [args]\n"
    "\n"
    "commands:\n"
    "  info    FILE                 header, version, compression, ID counts\n"
    "  query   FILE EXPR [options]  evaluate a query, print JSON (docs/query.md)\n"
    "          --depth N --max-items N --full --compact --query-file PATH|-\n"
    "  export  mesh FILE [NAME...]  export meshes in the normalized model\n"
    "  dna     FILE [STRUCT]        print the file's SDNA schema\n"
    "\n"
    "  --version                    print the version\n"
    "  --help                       print this message\n";

int print_usage(FILE *out, int code)
{
  fputs(USAGE, out);
  return code;
}

/* Errors go to stderr as one JSON object, so scripts and LLMs can parse them. */
void print_json_string(FILE *out, const char *s)
{
  fputc('"', out);
  for (; *s; s++) {
    const unsigned char c = static_cast<unsigned char>(*s);
    if (c == '"' || c == '\\') {
      fputc('\\', out);
      fputc(c, out);
    } else if (c < 0x20) {
      fprintf(out, "\\u%04x", c);
    } else {
      fputc(c, out);
    }
  }
  fputc('"', out);
}

int report(const bx::Status &st)
{
  fputs("{\"error\":", stderr);
  print_json_string(stderr, bx::error_code_name(st.code()));
  fputs(",\"message\":", stderr);
  print_json_string(stderr, st.message().c_str());
  if (st.offset() >= 0) {
    fprintf(stderr, ",\"offset\":%lld", static_cast<long long>(st.offset()));
  }
  fputs("}\n", stderr);

  switch (st.code()) {
  case bx::ErrorCode::Usage:
    return EXIT_USAGE;
  case bx::ErrorCode::Query:
    return EXIT_QUERY;
  default:
    return EXIT_FILE;
  }
}

int not_implemented(const char *command, const char *milestone)
{
  return report(bx::Status::error(
      bx::ErrorCode::Usage, "'%s' is not implemented yet (%s)", command, milestone));
}

} // namespace

int main(int argc, char **argv)
{
  if (argc < 2) {
    return print_usage(stderr, EXIT_USAGE);
  }
  const char *command = argv[1];

  if (!strcmp(command, "--help") || !strcmp(command, "-h") || !strcmp(command, "help")) {
    return print_usage(stdout, EXIT_OK);
  }
  if (!strcmp(command, "--version")) {
    printf("blendex %s\n", BLENDEX_VERSION);
    return EXIT_OK;
  }
  if (!strcmp(command, "info") || !strcmp(command, "dna")) {
    const bx::Status st = !strcmp(command, "info") ? bx::cli::run_info(argc - 2, argv + 2)
                                                   : bx::cli::run_dna(argc - 2, argv + 2);
    return st.is_ok() ? EXIT_OK : report(st);
  }
  if (!strcmp(command, "query")) {
    const bx::Status st = bx::cli::run_query(argc - 2, argv + 2);
    return st.is_ok() ? EXIT_OK : report(st);
  }
  if (!strcmp(command, "export")) {
    return not_implemented(command, "milestone 5");
  }

  return report(bx::Status::error(bx::ErrorCode::Usage, "unknown command '%s'", command));
}

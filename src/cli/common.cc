#include "cli/commands.h"

#include <cstdlib>
#include <cstring>

namespace bx::cli {

Status parse_common(int argc,
                    char **argv,
                    util::Vector<const char *, 8> &positional,
                    CommonOptions &opts)
{
  for (int i = 0; i < argc; i++) {
    const char *a = argv[i];
    if (!strcmp(a, "--compact")) {
      opts.pretty = false;
    } else if (!strcmp(a, "--max-items")) {
      if (i + 1 >= argc) {
        return Status::error(ErrorCode::Usage, "--max-items needs a number");
      }
      char *end = nullptr;
      const long v = strtol(argv[++i], &end, 10);
      if (!end || *end || v < 0) {
        return Status::error(ErrorCode::Usage, "--max-items needs a non-negative number");
      }
      opts.max_items = int(v);
    } else if (a[0] == '-' && a[1] == '-') {
      return Status::error(ErrorCode::Usage, "unknown option '%s'", a);
    } else {
      positional.append(a);
    }
  }
  return Status::ok();
}

} // namespace bx::cli

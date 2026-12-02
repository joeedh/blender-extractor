/* Decompresses the compressed files of the private test corpus and checks that each one
 * inflates to a .blend header. Skipped (exit code 77) when the corpus is absent.
 * Corpus root: $BLENDEX_CORPUS, default C:/blender/characters. */

#include "fileio/file_bytes.h"

#include "litestl/tests/test_util.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace bx;

test_init;

/* One gzip file (2.82) and both zstd files (5.x, one with the new 17-byte header). */
static const struct {
  const char *path;
  Compression kind;
} k_files[] = {
    {"NormalMapExample.blend", Compression::Gzip},
    {"FanRemoteHolder.blend", Compression::Zstd},
    {"2026/MaleChar1.blend", Compression::Zstd},
};

int main()
{
  const char *root = getenv("BLENDEX_CORPUS");
  if (!root || !*root) {
    root = "C:/blender/characters";
  }

  int found = 0;
  for (const auto &f : k_files) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", root, f.path);

    Result<BlendBytes> r = load_blend_file(path);
    if (!r.is_ok() && r.status().code() == ErrorCode::Io) {
      printf("skip %s: %s\n", f.path, r.status().message().c_str());
      continue;
    }
    found++;
    test_assert(r.is_ok());
    if (!r.is_ok()) {
      fprintf(stderr, "%s: %s\n", f.path, r.status().message().c_str());
      continue;
    }
    test_assert(r->compression == f.kind);
    test_assert(r->bytes.size() > 12);
    test_assert(memcmp(r->bytes.data(), "BLENDER", 7) == 0);
    printf("%s: %s, %llu -> %llu bytes\n",
           f.path,
           compression_name(r->compression),
           (unsigned long long)r->stored_size,
           (unsigned long long)r->bytes.size());
  }

  if (found == 0) {
    printf("corpus not found under %s; skipping\n", root);
    return 77;
  }
  return test_end();
}

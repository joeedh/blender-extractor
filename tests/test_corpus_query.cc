/* Runs a fixed set of queries on every corpus file and checks that each one succeeds
 * and reads nothing out of bounds. Skipped (exit code 77) when the corpus is absent. */

#include "query/eval.h"

#include "litestl/tests/test_util.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem> /* tests only: litestl has no directory listing */

using namespace bx;

test_init;

static const char *const k_queries[] = {
    "$file",
    "mesh | count",
    "object[*].name",
    "object[type == 1].data.totvert",
    "object[*].modifiers[*].name",
    "mesh[*].vdata.layers[*].name",
    "mesh[0]",
    "mesh[*].ldata.layers[*].data | len",
    "library[*].filepath",
    "scene[*].r.xsch",
    "material[*] | keys",
    "$blocks[0:10]",
    "$blocks[code == \"DATA\"] | count",
    "$dna.Mesh",
    "$dna[size > 1000].name",
};

static bool check_file(const char *path)
{
  Result<BlendFile> r = BlendFile::open(path);
  if (!r.is_ok()) {
    fprintf(stderr, "%s: %s\n", path, r.status().message().c_str());
    return false;
  }
  bool ok = true;
  MaterializeOptions opts;
  for (const char *q : k_queries) {
    JsonWriter w(false);
    const Status st = query::run_query(*r, q, opts, w);
    if (!st.is_ok()) {
      fprintf(stderr, "%s: %s: %s\n", path, q, st.message().c_str());
      ok = false;
    }
  }
  if (r->reader().failed()) {
    fprintf(stderr, "%s: a read went out of bounds\n", path);
    ok = false;
  }
  return ok;
}

int main()
{
  const char *root = getenv("BLENDEX_CORPUS");
  if (!root || !*root) {
    root = "C:/blender/characters";
  }
  std::error_code ec;
  if (!std::filesystem::is_directory(root, ec)) {
    printf("corpus not found at %s; skipping\n", root);
    return 77;
  }
  const auto start = std::chrono::steady_clock::now();
  int files = 0;
  int failed = 0;
  for (const auto &entry : std::filesystem::recursive_directory_iterator(root, ec)) {
    if (!entry.is_regular_file() || entry.path().extension() != ".blend") {
      continue;
    }
    const std::u8string u8 = entry.path().generic_u8string();
    files++;
    if (!check_file(reinterpret_cast<const char *>(u8.c_str()))) {
      failed++;
    }
  }
  const double secs =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  printf("%d corpus files queried (%d queries each, %.2f s), %d failed\n",
         files,
         int(sizeof(k_queries) / sizeof(k_queries[0])),
         secs,
         failed);
  test_assert(files > 0);
  test_assert(failed == 0);
  return test_end();
}

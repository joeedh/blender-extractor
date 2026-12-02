/* Opens every .blend file in the private corpus and checks the container layer's
 * invariants on each. Skipped (exit code 77) when the corpus is absent.
 * Corpus root: $BLENDEX_CORPUS, default C:/blender/characters. */

#include "blend/blend_file.h"

#include "litestl/tests/test_util.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem> /* tests only: litestl has no directory listing */

using namespace bx;

test_init;

static bool check_file(const char *path)
{
  Result<BlendFile> r = BlendFile::open(path);
  if (!r.is_ok()) {
    fprintf(stderr, "%s: %s\n", path, r.status().message().c_str());
    return false;
  }
  const BlendFile &f = r.value();
  bool ok = true;
  auto check = [&](bool cond, const char *what) {
    if (!cond) {
      fprintf(stderr, "%s: %s\n", path, what);
      ok = false;
    }
  };

  check(f.sdna().size_mismatch_count() == 0, "SDNA struct sizes differ from member sums");
  check(f.bad_sdna_index_count() == 0, "a block has an out-of-range SDNA index");
  check(f.global().subversion >= 0 && f.global().subversion < 1000, "no subversion");
  check(f.sdna().find_struct("ID") != -1, "no ID struct");
  check(f.sdna().find_struct("Mesh") != -1, "no Mesh struct");

  int unnamed = 0;
  int code_mismatch = 0;
  for (int32_t i : f.id_blocks()) {
    const BlockInfo &b = f.blocks()[i];
    const std::string_view name = f.id_name(b);
    if (name.size() < 2) {
      unnamed++;
      continue;
    }
    /* A local ID's name starts with its own code; placeholders carry the linked type's,
     * and screens are written with the legacy block code SN but named SR. */
    const bool screen = b.code == codes::SN && name.substr(0, 2) == "SR";
    if (b.code != codes::ID && !screen &&
        (name[0] != b.code.c[0] || name[1] != b.code.c[1]))
    {
      code_mismatch++;
      fprintf(stderr,
              "  block code %c%c, name %.*s\n",
              b.code.c[0],
              b.code.c[1],
              int(name.size()),
              name.data());
    }
  }
  check(unnamed == 0, "an ID block has no readable name");
  check(code_mismatch == 0, "an ID name does not start with its block code");

  for (const BlockInfo &b : f.blocks()) {
    if (b.code == codes::LI) {
      check(!f.library_path(b).empty(), "a library has no path");
    }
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

  int files = 0;
  int failed = 0;
  for (const auto &entry : std::filesystem::recursive_directory_iterator(root, ec)) {
    if (!entry.is_regular_file() || entry.path().extension() != ".blend") {
      continue;
    }
    const std::u8string u8 = entry.path().generic_u8string();
    const char *path = reinterpret_cast<const char *>(u8.c_str());
    files++;
    if (!check_file(path)) {
      failed++;
    }
  }
  printf("%d corpus files opened, %d failed\n", files, failed);
  test_assert(files > 0);
  test_assert(failed == 0);
  return test_end();
}

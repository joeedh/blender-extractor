/* Materializes every ID of every corpus file as JSON at depth 2 and checks that no read
 * went out of bounds. With $BLENDEX_DUMP_DIR set, also writes one JSON file per corpus
 * file there for inspection (never into the repo: the corpus is private).
 * Skipped (exit code 77) when the corpus is absent. */

#include "value/materialize.h"

#include "litestl/tests/test_util.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem> /* tests only: litestl has no directory listing */
#include <string>

using namespace bx;

test_init;

static bool check_file(const char *path, const char *dump_dir, size_t &bytes_out)
{
  Result<BlendFile> r = BlendFile::open(path);
  if (!r.is_ok()) {
    fprintf(stderr, "%s: %s\n", path, r.status().message().c_str());
    return false;
  }
  const BlendFile &f = r.value();

  FILE *dump = nullptr;
  if (dump_dir) {
    std::string name = std::filesystem::path(path).stem().string() + ".json";
    dump = fopen((std::filesystem::path(dump_dir) / name).string().c_str(), "wb");
  }

  MaterializeOptions opts;
  auto write_all = [&](JsonWriter &out) {
    Materializer m(f, out, opts);
    out.begin_object();
    for (int32_t b : f.id_blocks()) {
      char key[600];
      const int n = Materializer::ref_text(f, b, key, int(sizeof(key)));
      out.key(std::string_view(key, size_t(n)));
      m.write_struct(id_view(f, b), opts.depth);
    }
    out.end_object();
    out.finish();
  };
  if (dump) {
    JsonWriter out(dump, true);
    write_all(out);
    fclose(dump);
  } else {
    JsonWriter out(false);
    write_all(out);
    bytes_out += out.text().size();
  }

  if (f.reader().failed()) {
    fprintf(stderr, "%s: a read went out of bounds\n", path);
    return false;
  }
  return true;
}

int main()
{
  const char *root = getenv("BLENDEX_CORPUS");
  if (!root || !*root) {
    root = "C:/blender/characters";
  }
  const char *dump_dir = getenv("BLENDEX_DUMP_DIR");
  if (dump_dir && !*dump_dir) {
    dump_dir = nullptr;
  }
  std::error_code ec;
  if (!std::filesystem::is_directory(root, ec)) {
    printf("corpus not found at %s; skipping\n", root);
    return 77;
  }

  const auto start = std::chrono::steady_clock::now();
  int files = 0;
  int failed = 0;
  size_t bytes = 0;
  for (const auto &entry : std::filesystem::recursive_directory_iterator(root, ec)) {
    if (!entry.is_regular_file() || entry.path().extension() != ".blend") {
      continue;
    }
    const std::u8string u8 = entry.path().generic_u8string();
    files++;
    if (!check_file(reinterpret_cast<const char *>(u8.c_str()), dump_dir, bytes)) {
      failed++;
    }
  }
  const double secs =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  printf("%d corpus files materialized (%zu bytes of JSON, %.2f s), %d failed\n",
         files,
         bytes,
         secs,
         failed);
  test_assert(files > 0);
  test_assert(failed == 0);
  return test_end();
}

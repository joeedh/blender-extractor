/* Writes the TypeScript that litestl generates for the blendex bindings:
 *
 *     blendex_gen_ts OUTDIR
 *
 * Runs natively; the descriptors are the same in the wasm build. ts/run.mjs calls it
 * before type-checking the API. */

#include "bind/api.h"

#include "litestl/binding/generators/typescript.h"
#include "litestl/util/alloc.h"

#include <cstdio>
#include <cstring>
#include <filesystem>

/* A UTF-8 path, whatever the platform's narrow encoding is. */
static std::filesystem::path utf8_path(const char *s)
{
  return std::filesystem::path(
      std::u8string_view(reinterpret_cast<const char8_t *>(s), strlen(s)));
}

int main(int argc, char **argv)
{
  if (argc != 2) {
    fprintf(stderr, "usage: blendex_gen_ts OUTDIR\n");
    return 1;
  }
  namespace binding = litestl::binding;
  binding::BindingManager *mgr = blendex::manager();
  litestl::util::Vector<const binding::BindingBase *> types;
  for (auto *type : mgr->getBindings().values()) {
    types.append(type);
  }
  auto *files = binding::generators::generateTypescript(types);

  const std::filesystem::path root = utf8_path(argv[1]);
  int status = 0;
  for (auto &key : files->keys()) {
    const std::filesystem::path p = root / utf8_path(key.c_str());
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    FILE *out = nullptr;
#ifdef _WIN32
    out = _wfopen(p.c_str(), L"wb");
#else
    out = fopen(p.c_str(), "wb");
#endif
    const auto &body = files->lookup(key);
    if (!out || fwrite(body.c_str(), 1, size_t(body.size()), out) != size_t(body.size()))
    {
      fprintf(stderr, "cannot write %s\n", key.c_str());
      status = 1;
    }
    if (out) {
      fclose(out);
    }
  }
  litestl::alloc::Delete(files);
  return status;
}
